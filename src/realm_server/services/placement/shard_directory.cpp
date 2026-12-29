// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "shard_directory.h"

#include <algorithm>
#include <cctype>
#include <random>
#include <ranges>
#include <utility>

namespace mmo
{
	namespace
	{
		/// Counts up or down. Counts that are 0 are left out.
		template<typename Kind>
		void setCounted(std::map<Kind, uint32>& counts, const Kind& kind, const bool isAdded)
		{
			if (isAdded)
			{
				++counts[kind];
				return;
			}

			const auto count = counts.find(kind);
			if (--count->second == 0)
			{
				counts.erase(count);
			}
		}
	}

	InstanceId GenerateInstanceId()
	{
		static std::mt19937 generator = []
		{
			std::random_device device;
			std::seed_seq seed{ device(), device(), device(), device(), device(), device(), device(), device() };
			return std::mt19937(seed);
		}();

		return uuids::uuid_random_generator(generator)();
	}

	ShardDirectory::ShardDirectory(std::function<void(uint64)> characterChanged, std::function<void(NodeId)> placeFreed)
		: m_characterChanged(std::move(characterChanged))
		, m_placeFreed(std::move(placeFreed))
	{
	}

	void ShardDirectory::SetNode(const NodeId node, std::vector<MapId> hostedMaps, const uint32 playerCapacity)
	{
		Node& entry = m_nodes[node];
		entry.hostedMaps = std::move(hostedMaps);
		entry.playerCapacity = playerCapacity;
	}

	void ShardDirectory::SetInstanceCount(const NodeId node, const uint32 instances)
	{
		if (const auto it = m_nodes.find(node); it != m_nodes.end())
		{
			it->second.instances = instances;
		}
	}

	void ShardDirectory::SetRetiring(const NodeId node, const bool isRetiring)
	{
		if (const auto it = m_nodes.find(node); it != m_nodes.end())
		{
			it->second.isRetiring = isRetiring;
		}
	}

	bool ShardDirectory::IsRetiring(const NodeId node) const
	{
		const auto it = m_nodes.find(node);
		return it != m_nodes.end() && it->second.isRetiring;
	}

	ClusterInfo ShardDirectory::Describe() const
	{
		ClusterInfo cluster;
		std::map<NodeId, size_t> nodeIndex;
		std::map<InstanceId, size_t> shardIndex;
		std::map<InstanceId, size_t> dungeonIndex;

		for (const auto& [id, node] : m_nodes)
		{
			nodeIndex[id] = cluster.nodes.size();
			NodeInfo& info = cluster.nodes.emplace_back();
			info.id = id;
			info.isRetiring = node.isRetiring;
			info.playerCapacity = node.playerCapacity;
			info.hostedMaps = node.hostedMaps;
			info.instances = node.instances;
		}
		for (const auto& [id, shard] : m_shards)
		{
			shardIndex[id] = cluster.shards.size();
			cluster.shards.push_back(MakeInfo(id, shard));
			if (const auto node = nodeIndex.find(shard.node); node != nodeIndex.end())
			{
				++cluster.nodes[node->second].shards;
			}
		}
		for (const auto& [id, dungeon] : m_dungeons)
		{
			dungeonIndex[id] = cluster.dungeons.size();
			cluster.dungeons.push_back({ id, dungeon.mapId, dungeon.node, 0 });
		}

		for (const auto& [characterGuid, place] : m_places)
		{
			if (const auto shard = shardIndex.find(place.shard); shard != shardIndex.end())
			{
				ShardInfo& info = cluster.shards[shard->second];
				++info.players;
				++info.languages[place.locale];
			}
			if (const auto dungeon = dungeonIndex.find(place.dungeon); dungeon != dungeonIndex.end())
			{
				++cluster.dungeons[dungeon->second].players;
			}
			if (const auto node = nodeIndex.find(place.node); node != nodeIndex.end())
			{
				NodeInfo& info = cluster.nodes[node->second];
				++info.players;
				if (place.shard.is_nil())
				{
					info.dungeonPlayers.push_back(characterGuid);
				}
			}
		}

		// A character counts once per shard and once per node, even with a place and a reservation there.
		for (const auto& [characterGuid, reserved] : m_reservations)
		{
			const auto shard = shardIndex.find(reserved);
			if (shard == shardIndex.end())
			{
				continue;
			}

			ShardInfo& info = cluster.shards[shard->second];
			const auto place = m_places.find(characterGuid);
			if (place == m_places.end() || place->second.shard != reserved)
			{
				++info.players;
			}
			if (const auto node = nodeIndex.find(info.node); node != nodeIndex.end() && (place == m_places.end() || place->second.node != info.node))
			{
				++cluster.nodes[node->second].players;
			}
		}
		return cluster;
	}

	std::optional<MapId> ShardDirectory::FindMapWithoutOtherHost(const NodeId node) const
	{
		const auto it = m_nodes.find(node);
		if (it == m_nodes.end())
		{
			return std::nullopt;
		}

		for (const MapId mapId : it->second.hostedMaps)
		{
			const bool isHosted = std::any_of(m_nodes.begin(), m_nodes.end(), [node, mapId](const auto& entry)
			{
				const std::vector<MapId>& maps = entry.second.hostedMaps;
				return entry.first != node && !entry.second.isRetiring && std::find(maps.begin(), maps.end(), mapId) != maps.end();
			});
			if (!isHosted)
			{
				return mapId;
			}
		}
		return std::nullopt;
	}

	std::vector<InstanceId> ShardDirectory::RemoveNode(const NodeId node)
	{
		std::vector<InstanceId> removed;
		for (const auto& [id, shard] : m_shards)
		{
			if (shard.node == node)
			{
				removed.push_back(id);
			}
		}

		for (const InstanceId& id : removed)
		{
			RemoveShard(id);
		}

		// What is left are the players in dungeons.
		const std::set<uint64> players = GetListed(m_nodePlayers, node);
		for (const uint64 characterGuid : players)
		{
			if (const auto place = m_places.find(characterGuid); place != m_places.end() && place->second.node == node)
			{
				Change(characterGuid, [this, &place] { m_places.erase(place); });
			}
		}
		std::erase_if(m_dungeons, [node](const auto& entry) { return entry.second.node == node; });
		std::erase_if(m_abandonedDungeons, [node](const auto& entry) { return entry.second.dungeon.node == node; });
		m_nodes.erase(node);
		return removed;
	}

	InstanceId ShardDirectory::AddShard(const MapId mapId, const NodeId node, const GameTime now)
	{
		const InstanceId id = GenerateInstanceId();

		Shard& shard = m_shards[id];
		shard.mapId = mapId;
		shard.node = node;
		shard.emptySince = now;
		SetListed(id, shard, true);
		return id;
	}

	void ShardDirectory::AddReturned(const InstanceId id, const MapId mapId, const NodeId node, const bool isDungeon, const GameTime now)
	{
		if (isDungeon)
		{
			m_dungeons.insert_or_assign(id, Dungeon{ mapId, node, true });
			return;
		}
		const auto [it, isNew] = m_shards.try_emplace(id);
		Shard& shard = it->second;
		if (!isNew)
		{
			SetListed(id, shard, false);
		}

		// Who is in a known one stays counted.
		shard.mapId = mapId;
		shard.node = node;
		shard.state = ShardState::Open;
		shard.emptySince = now;
		SetListed(id, shard, true);
	}

	void ShardDirectory::MarkOpen(const InstanceId id)
	{
		if (const auto it = m_shards.find(id); it != m_shards.end() && it->second.state == ShardState::Creating)
		{
			SetState(id, it->second, ShardState::Open);
		}
		if (const auto it = m_abandonedDungeons.find(id); it != m_abandonedDungeons.end())
		{
			m_dungeons.try_emplace(id, it->second.dungeon);
			m_abandonedDungeons.erase(it);
		}
		if (const auto it = m_dungeons.find(id); it != m_dungeons.end())
		{
			it->second.isReported = true;
		}
	}

	void ShardDirectory::RemoveDungeon(const InstanceId id)
	{
		m_dungeons.erase(id);
		m_abandonedDungeons.erase(id);
	}

	bool ShardDirectory::SetDraining(const InstanceId id)
	{
		const auto it = m_shards.find(id);
		if (it == m_shards.end())
		{
			return false;
		}

		SetState(id, it->second, ShardState::Draining);
		return true;
	}

	bool ShardDirectory::Reopen(const InstanceId id)
	{
		const auto it = m_shards.find(id);
		if (it == m_shards.end() || it->second.state != ShardState::Draining)
		{
			return false;
		}

		SetState(id, it->second, ShardState::Open);
		return true;
	}

	void ShardDirectory::RemoveShard(const InstanceId id)
	{
		const std::set<uint64> occupants = GetOccupants(id);
		for (const uint64 characterGuid : occupants)
		{
			Change(characterGuid, [this, characterGuid, &id]
			{
				if (const auto place = m_places.find(characterGuid); place != m_places.end() && place->second.shard == id)
				{
					m_places.erase(place);
				}
				if (GetReservation(characterGuid) == id)
				{
					m_reservations.erase(characterGuid);
				}
			});
		}
		std::erase_if(m_lastShards, [&id](const auto& entry) { return entry.second == id; });
		if (const auto it = m_shards.find(id); it != m_shards.end())
		{
			SetListed(id, it->second, false);
			m_shards.erase(it);
		}
	}

	void ShardDirectory::Enter(const uint64 characterGuid, const InstanceId shard, const LocaleIndex locale, const GameTime now)
	{
		const auto it = m_shards.find(shard);
		if (it == m_shards.end())
		{
			return;
		}

		FreePlace(characterGuid, now);
		ClearReservation(characterGuid);
		Change(characterGuid, [&] { m_places[characterGuid] = Place{ shard, InstanceId{}, it->second.node, locale }; });
	}

	void ShardDirectory::ConfirmArrival(const uint64 characterGuid, const GameTime now, const bool isCounted)
	{
		const InstanceId shard = GetShardOf(characterGuid);
		const auto it = m_shards.find(shard);
		if (it == m_shards.end())
		{
			return;
		}

		const CharacterMap key{ characterGuid, it->second.mapId };
		const auto [last, isFirst] = m_lastShards.try_emplace(key, shard);
		if (!isFirst && last->second != shard)
		{
			last->second = shard;
			if (isCounted)
			{
				m_changes[key].push_back(now);
			}
		}
	}

	void ShardDirectory::ForgetOldChanges(const GameTime now)
	{
		std::erase_if(m_changes, [now](const auto& entry) { return entry.second.back() + ShardChangeWindow <= now; });
	}

	void ShardDirectory::EnterDungeon(const uint64 characterGuid, const NodeId node, const MapId mapId, const InstanceId instance, const GameTime now)
	{
		FreePlace(characterGuid, now);
		ClearReservation(characterGuid);

		// A group may get its instance on another node after the first one refused it.
		Dungeon& dungeon = m_dungeons.try_emplace(instance, Dungeon{ mapId, node }).first->second;
		if (dungeon.node != node)
		{
			dungeon = Dungeon{ mapId, node };
		}
		Change(characterGuid, [&] { m_places[characterGuid] = Place{ InstanceId{}, instance, node, LocaleIndex{} }; });
	}

	void ShardDirectory::Leave(const uint64 characterGuid, const GameTime now)
	{
		FreePlace(characterGuid, now);
	}

	void ShardDirectory::Reserve(const uint64 characterGuid, const InstanceId shard)
	{
		if (m_shards.contains(shard))
		{
			Change(characterGuid, [&] { m_reservations.insert_or_assign(characterGuid, shard); });
		}
	}

	void ShardDirectory::ClearReservation(const uint64 characterGuid)
	{
		if (m_reservations.contains(characterGuid))
		{
			Change(characterGuid, [&] { m_reservations.erase(characterGuid); });
		}
	}

	InstanceId ShardDirectory::GetReservation(const uint64 characterGuid) const
	{
		const auto it = m_reservations.find(characterGuid);
		return it != m_reservations.end() ? it->second : InstanceId{};
	}

	InstanceId ShardDirectory::GetShardOf(const uint64 characterGuid) const
	{
		const auto it = m_places.find(characterGuid);
		return it != m_places.end() ? it->second.shard : InstanceId{};
	}

	std::optional<ShardDirectory::Location> ShardDirectory::LocateDungeon(const InstanceId& instance) const
	{
		const auto it = m_dungeons.find(instance);
		if (it == m_dungeons.end())
		{
			return std::nullopt;
		}
		return Location{ it->second.mapId, it->second.node, it->second.isReported ? ShardState::Open : ShardState::Creating };
	}

	InstanceId ShardDirectory::GetDungeonOf(const uint64 characterGuid) const
	{
		const auto it = m_places.find(characterGuid);
		return it != m_places.end() ? it->second.dungeon : InstanceId{};
	}

	std::vector<uint64> ShardDirectory::GetPlayersInDungeon(const InstanceId& instance) const
	{
		const std::set<uint64>& players = GetOccupants(instance);
		return { players.begin(), players.end() };
	}

	InstanceId ShardDirectory::GetLastShard(const uint64 characterGuid, const MapId mapId) const
	{
		const auto it = m_lastShards.find(CharacterMap{ characterGuid, mapId });
		return it != m_lastShards.end() ? it->second : InstanceId{};
	}

	bool ShardDirectory::IsGroupRulePaused(const uint64 characterGuid, const MapId mapId, const GameTime now) const
	{
		const auto it = m_changes.find(CharacterMap{ characterGuid, mapId });
		if (it == m_changes.end())
		{
			return false;
		}

		const auto recent = std::count_if(it->second.begin(), it->second.end(), [now](const GameTime time)
		{
			return time + ShardChangeWindow > now;
		});
		return static_cast<size_t>(recent) >= MaxShardChanges;
	}

	LocaleIndex ShardDirectory::GetLocaleOf(const uint64 characterGuid) const
	{
		const auto it = m_places.find(characterGuid);
		return it != m_places.end() ? it->second.locale : LocaleIndex::enUS;
	}

	std::vector<uint64> ShardDirectory::GetPlayersIn(const InstanceId id) const
	{
		std::vector<uint64> players;
		for (const uint64 characterGuid : GetOccupants(id))
		{
			if (const auto place = m_places.find(characterGuid); place != m_places.end() && place->second.shard == id)
			{
				players.push_back(characterGuid);
			}
		}
		return players;
	}

	std::vector<uint64> ShardDirectory::GetReservedIn(const InstanceId id) const
	{
		std::vector<uint64> characters;
		for (const uint64 characterGuid : GetOccupants(id))
		{
			if (const auto reserved = m_reservations.find(characterGuid); reserved != m_reservations.end() && reserved->second == id)
			{
				characters.push_back(characterGuid);
			}
		}
		return characters;
	}

	AssignmentInput ShardDirectory::BuildInput(const uint64 characterGuid, const MapId mapId, const LocaleIndex locale,
		const ShardLimits& limits, const RelationLookup& relation) const
	{
		AssignmentInput input;
		input.limits = limits;
		input.nodes = BuildNodes(mapId, characterGuid);
		input.lastShard = GetLastShard(characterGuid, mapId);

		const auto shards = m_shardsOfMap.find(mapId);
		if (shards == m_shardsOfMap.end())
		{
			return input;
		}

		// This runs for every shard of the map at every login and change of the map, so it searches for nothing in here.
		const auto own = m_places.find(characterGuid);
		const std::vector<std::pair<InstanceId, NodeId>> taken = GetTaken(characterGuid);
		input.shards.reserve(shards->second.size());
		for (const auto& [id, shard] : shards->second)
		{
			// The nodes are sorted by their id, the shards too.
			const auto node = std::ranges::lower_bound(input.nodes, shard->node, {}, &NodeView::id);
			const bool isOwn = std::ranges::any_of(taken, [&id](const auto& place) { return place.first == id; });
			ShardView& view = input.shards.emplace_back();
			view.id = id;
			view.state = shard->state;
			view.players = shard->players - (isOwn ? 1 : 0);
			view.nodeFull = node == input.nodes.end() || node->id != shard->node || node->players >= node->capacity;

			const auto count = shard->languages.find(locale);
			const bool isOwnCounted = own != m_places.end() && own->second.shard == id && own->second.locale == locale;
			view.sameLanguage = (count != shard->languages.end() ? count->second : 0) - (isOwnCounted ? 1 : 0);
		}

		relation(characterGuid, [this, characterGuid, &input](const uint64 other, const SocialRelation kind)
		{
			if (other == characterGuid)
			{
				return;
			}

			const InstanceId place = GetShardOf(other);
			const InstanceId reserved = GetReservation(other);
			const auto count = [&](const InstanceId& id)
			{
				const auto view = std::lower_bound(input.shards.begin(), input.shards.end(), id, [](const ShardView& shard, const InstanceId& wanted) { return shard.id < wanted; });
				if (view != input.shards.end() && view->id == id)
				{
					++(kind == SocialRelation::Friend ? view->friends : view->guildMates);
				}
			};
			count(place);
			if (reserved != place)
			{
				count(reserved);
			}
		});
		return input;
	}

	std::vector<NodeView> ShardDirectory::BuildNodes(const MapId mapId, const uint64 exceptCharacter) const
	{
		std::vector<NodeView> views;
		for (const auto& [id, node] : m_nodes)
		{
			NodeView view;
			view.id = id;
			view.capacity = node.playerCapacity;
			view.players = CountNodePlayers(id, exceptCharacter);
			view.hostsMap = !node.isRetiring && std::find(node.hostedMaps.begin(), node.hostedMaps.end(), mapId) != node.hostedMaps.end();

			uint32 shards = 0;
			if (const auto maps = m_shardsOnNode.find(id); maps != m_shardsOnNode.end())
			{
				view.hasShardOfMap = maps->second.contains(mapId);
				for (const uint32 count : std::views::values(maps->second))
				{
					shards += count;
				}
			}

			// The node does not know shards yet which are only ordered.
			view.instances = std::max(node.instances, shards);
			views.push_back(view);
		}
		return views;
	}

	std::vector<InstanceId> ShardDirectory::CollectClosable(const GameTime now, const ShardLimits& limits) const
	{
		std::map<MapId, uint32> remaining;
		for (const auto& [id, shard] : m_shards)
		{
			++remaining[shard.mapId];
		}

		std::vector<InstanceId> closable;
		const auto collect = [&](const ShardState state, const GameTime timeout)
		{
			for (const auto& [id, shard] : m_shards)
			{
				const bool canClose = remaining[shard.mapId] > 1 || (state == ShardState::Draining && IsRetiring(shard.node));
				if (shard.state == state && canClose && now >= shard.emptySince + timeout && GetOccupants(id).empty())
				{
					closable.push_back(id);
					--remaining[shard.mapId];
				}
			}
		};

		// Draining ones first, so that the shard which stays is one that takes players.
		collect(ShardState::Draining, 0);
		collect(ShardState::Open, limits.emptyShardTimeout);
		return closable;
	}

	InstanceId ShardDirectory::FindByPrefix(const std::string_view prefix) const
	{
		if (prefix.empty())
		{
			return InstanceId{};
		}

		InstanceId found;
		for (const auto& [id, shard] : m_shards)
		{
			const std::string text = id.to_string();
			const bool matches = prefix.size() <= text.size() && std::equal(prefix.begin(), prefix.end(), text.begin(), [](const char a, const char b)
			{
				return std::tolower(static_cast<unsigned char>(a)) == b;
			});
			if (!matches)
			{
				continue;
			}

			if (!found.is_nil())
			{
				return InstanceId{};
			}
			found = id;
		}
		return found;
	}

	std::optional<ShardInfo> ShardDirectory::Find(const InstanceId id) const
	{
		const auto it = m_shards.find(id);
		if (it == m_shards.end())
		{
			return std::nullopt;
		}

		return MakeFullInfo(id, it->second);
	}

	std::vector<ShardInfo> ShardDirectory::List() const
	{
		std::vector<ShardInfo> shards;
		shards.reserve(m_shards.size());
		for (const auto& [id, shard] : m_shards)
		{
			shards.push_back(MakeFullInfo(id, shard));
		}
		return shards;
	}

	std::optional<ShardDirectory::Location> ShardDirectory::Locate(const InstanceId id) const
	{
		const auto it = m_shards.find(id);
		return it != m_shards.end() ? std::optional(Location{ it->second.mapId, it->second.node, it->second.state }) : std::nullopt;
	}

	std::optional<ShardView> ShardDirectory::GetRoom(const InstanceId id, const uint64 characterGuid) const
	{
		const auto shard = m_shards.find(id);
		if (shard == m_shards.end())
		{
			return std::nullopt;
		}

		const auto node = m_nodes.find(shard->second.node);
		ShardView view;
		view.id = id;
		view.state = shard->second.state;
		view.players = shard->second.players - static_cast<uint32>(GetOccupants(id).count(characterGuid));
		view.nodeFull = node == m_nodes.end() || CountNodePlayers(node->first, characterGuid) >= node->second.playerCapacity;
		return view;
	}

	const std::set<uint64>& ShardDirectory::GetOccupants(const InstanceId& shard) const
	{
		return GetListed(m_occupants, shard);
	}

	void ShardDirectory::Change(const uint64 characterGuid, const std::function<void()>& change)
	{
		const std::vector<std::pair<InstanceId, NodeId>> before = GetTaken(characterGuid);
		SetListed(characterGuid, false);
		change();
		SetListed(characterGuid, true);

		if (m_characterChanged)
		{
			m_characterChanged(characterGuid);
		}
		if (m_placeFreed)
		{
			const std::vector<std::pair<InstanceId, NodeId>> after = GetTaken(characterGuid);
			for (const auto& place : before)
			{
				if (std::ranges::find(after, place) == after.end())
				{
					m_placeFreed(place.second);
				}
			}
		}
	}

	std::vector<std::pair<InstanceId, NodeId>> ShardDirectory::GetTaken(const uint64 characterGuid) const
	{
		std::vector<std::pair<InstanceId, NodeId>> taken;
		if (const auto place = m_places.find(characterGuid); place != m_places.end())
		{
			taken.emplace_back(place->second.shard.is_nil() ? place->second.dungeon : place->second.shard, place->second.node);
		}
		if (const auto reserved = m_reservations.find(characterGuid); reserved != m_reservations.end())
		{
			taken.emplace_back(reserved->second, m_shards.at(reserved->second).node);
		}
		return taken;
	}

	void ShardDirectory::SetState(const InstanceId& id, Shard& shard, const ShardState state)
	{
		shard.state = state;
		if (m_characterChanged)
		{
			for (const uint64 characterGuid : GetOccupants(id))
			{
				m_characterChanged(characterGuid);
			}
		}
	}

	void ShardDirectory::SetListed(const uint64 characterGuid, const bool isListed)
	{
		const auto set = [characterGuid, isListed](auto& lists, const auto& key)
		{
			if (isListed)
			{
				lists[key].insert(characterGuid);
			}
			else if (const auto it = lists.find(key); it != lists.end())
			{
				it->second.erase(characterGuid);
				if (it->second.empty())
				{
					lists.erase(it);
				}
			}
		};

		const auto setInShard = [this, &set](const InstanceId& id) -> Shard&
		{
			Shard& shard = m_shards.at(id);
			set(m_occupants, id);
			shard.players = static_cast<uint32>(GetOccupants(id).size());
			return shard;
		};

		if (const auto place = m_places.find(characterGuid); place != m_places.end())
		{
			set(m_nodePlayers, place->second.node);
			if (place->second.shard.is_nil())
			{
				set(m_occupants, place->second.dungeon);
			}
			else
			{
				setCounted(setInShard(place->second.shard).languages, place->second.locale, isListed);
			}
		}
		if (const auto reserved = m_reservations.find(characterGuid); reserved != m_reservations.end())
		{
			set(m_nodePlayers, setInShard(reserved->second).node);
		}
	}

	void ShardDirectory::SetListed(const InstanceId& id, const Shard& shard, const bool isListed)
	{
		std::map<MapId, uint32>& onNode = m_shardsOnNode[shard.node];
		setCounted(onNode, shard.mapId, isListed);
		if (onNode.empty())
		{
			m_shardsOnNode.erase(shard.node);
		}
		if (isListed)
		{
			m_shardsOfMap[shard.mapId].emplace(id, &shard);
			return;
		}

		const auto shards = m_shardsOfMap.find(shard.mapId);
		shards->second.erase(id);
		if (shards->second.empty())
		{
			m_shardsOfMap.erase(shards);
		}
	}

	void ShardDirectory::FreePlace(const uint64 characterGuid, const GameTime now)
	{
		const auto it = m_places.find(characterGuid);
		if (it == m_places.end())
		{
			return;
		}

		const InstanceId shardId = it->second.shard;
		const InstanceId dungeonId = it->second.dungeon;
		Change(characterGuid, [this, &it] { m_places.erase(it); });

		// Nobody would ever take back an instance that the node did not create.
		if (const auto dungeon = m_dungeons.find(dungeonId); dungeon != m_dungeons.end() && !dungeon->second.isReported &&
			GetOccupants(dungeonId).empty())
		{
			std::erase_if(m_abandonedDungeons, [now](const auto& entry) { return now >= entry.second.since + AbandonedDungeonTime; });
			m_abandonedDungeons.insert_or_assign(dungeonId, AbandonedDungeon{ dungeon->second, now });
			m_dungeons.erase(dungeon);
		}

		if (const auto shard = m_shards.find(shardId); shard != m_shards.end() && GetOccupants(shardId).empty())
		{
			shard->second.emptySince = now;
		}
	}

	uint32 ShardDirectory::CountNodePlayers(const NodeId node, const uint64 exceptCharacter) const
	{
		const std::set<uint64>& players = GetListed(m_nodePlayers, node);
		return static_cast<uint32>(players.size() - players.count(exceptCharacter));
	}

	ShardInfo ShardDirectory::MakeFullInfo(const InstanceId& id, const Shard& shard) const
	{
		ShardInfo info = MakeInfo(id, shard);
		info.players = shard.players;
		info.languages = shard.languages;
		return info;
	}

	ShardInfo ShardDirectory::MakeInfo(const InstanceId& id, const Shard& shard)
	{
		ShardInfo info;
		info.id = id;
		info.mapId = shard.mapId;
		info.node = shard.node;
		info.state = shard.state;
		info.emptySince = shard.emptySince;
		return info;
	}
}
