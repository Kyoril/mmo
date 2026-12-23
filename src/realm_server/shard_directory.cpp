// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "shard_directory.h"

#include <algorithm>
#include <cctype>
#include <random>
#include <utility>

namespace mmo
{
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

	std::vector<NodeInfo> ShardDirectory::ListNodes() const
	{
		std::vector<NodeInfo> nodes;
		for (const auto& [id, node] : m_nodes)
		{
			NodeInfo info;
			info.id = id;
			info.isRetiring = node.isRetiring;
			info.playerCapacity = node.playerCapacity;
			info.players = CountNodePlayers(id, 0);
			info.shards = static_cast<uint32>(std::count_if(m_shards.begin(), m_shards.end(), [&id](const auto& entry) { return entry.second.node == id; }));
			info.instances = node.instances;
			for (const uint64 characterGuid : GetListed(m_nodePlayers, id))
			{
				const auto place = m_places.find(characterGuid);
				if (place != m_places.end() && place->second.node == id && place->second.shard.is_nil())
				{
					info.dungeonPlayers.push_back(characterGuid);
				}
			}
			nodes.push_back(std::move(info));
		}
		return nodes;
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
		return id;
	}

	void ShardDirectory::MarkOpen(const InstanceId id)
	{
		if (const auto it = m_shards.find(id); it != m_shards.end() && it->second.state == ShardState::Creating)
		{
			it->second.state = ShardState::Open;
		}
	}

	bool ShardDirectory::SetDraining(const InstanceId id)
	{
		const auto it = m_shards.find(id);
		if (it == m_shards.end())
		{
			return false;
		}

		it->second.state = ShardState::Draining;
		return true;
	}

	bool ShardDirectory::Reopen(const InstanceId id)
	{
		const auto it = m_shards.find(id);
		if (it == m_shards.end() || it->second.state != ShardState::Draining)
		{
			return false;
		}

		it->second.state = ShardState::Open;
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
		m_shards.erase(id);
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
		Change(characterGuid, [&] { m_places[characterGuid] = Place{ shard, it->second.node, locale }; });
	}

	void ShardDirectory::ConfirmArrival(const uint64 characterGuid, const GameTime now, const bool isCounted)
	{
		std::erase_if(m_changes, [now](const auto& entry) { return entry.second.back() + ShardChangeWindow <= now; });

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

	void ShardDirectory::EnterDungeon(const uint64 characterGuid, const NodeId node, const GameTime now)
	{
		FreePlace(characterGuid, now);
		ClearReservation(characterGuid);
		Change(characterGuid, [&] { m_places[characterGuid] = Place{ InstanceId{}, node, LocaleIndex{} }; });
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

		std::map<InstanceId, ShardView> views;
		for (const auto& [id, shard] : m_shards)
		{
			if (shard.mapId != mapId)
			{
				continue;
			}

			ShardView& view = views[id];
			view.id = id;
			view.state = shard.state;

			const auto node = std::find_if(input.nodes.begin(), input.nodes.end(), [&shard](const NodeView& candidate)
			{
				return candidate.id == shard.node;
			});
			view.nodeFull = node == input.nodes.end() || node->players >= node->capacity;

			const std::set<uint64>& occupants = GetOccupants(id);
			view.players = static_cast<uint32>(occupants.size() - occupants.count(characterGuid));
			if (!relation)
			{
				continue;
			}

			for (const uint64 occupant : occupants)
			{
				if (occupant == characterGuid)
				{
					continue;
				}

				if (const auto place = m_places.find(occupant); place != m_places.end() && place->second.shard == id && place->second.locale == locale)
				{
					++view.sameLanguage;
				}

				switch (relation(characterGuid, occupant))
				{
				case SocialRelation::Friend:
					++view.friends;
					break;
				case SocialRelation::GuildMate:
					++view.guildMates;
					break;
				case SocialRelation::None:
					break;
				}
			}
		}

		for (const auto& [id, view] : views)
		{
			input.shards.push_back(view);
		}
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
			for (const auto& [shardId, shard] : m_shards)
			{
				if (shard.node == id)
				{
					++shards;
					view.hasShardOfMap = view.hasShardOfMap || shard.mapId == mapId;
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

	std::vector<ShardInfo> ShardDirectory::List() const
	{
		std::vector<ShardInfo> shards;
		for (const auto& [id, shard] : m_shards)
		{
			shards.push_back(Describe(id, shard));
		}
		return shards;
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

		return Describe(id, it->second);
	}

	std::optional<ShardDirectory::Location> ShardDirectory::Locate(const InstanceId id) const
	{
		const auto it = m_shards.find(id);
		return it != m_shards.end() ? std::optional(Location{ it->second.mapId, it->second.node, it->second.state }) : std::nullopt;
	}

	bool ShardDirectory::HasParallelShards() const
	{
		std::set<MapId> maps;
		return std::any_of(m_shards.begin(), m_shards.end(), [&maps](const auto& entry) { return !maps.insert(entry.second.mapId).second; });
	}

	const std::set<uint64>& ShardDirectory::GetOccupants(const InstanceId& shard) const
	{
		return GetListed(m_occupants, shard);
	}

	void ShardDirectory::Change(const uint64 characterGuid, const std::function<void()>& change)
	{
		SetListed(characterGuid, false);
		change();
		SetListed(characterGuid, true);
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

		if (const auto place = m_places.find(characterGuid); place != m_places.end())
		{
			set(m_occupants, place->second.shard);
			set(m_nodePlayers, place->second.node);
		}
		if (const auto reserved = m_reservations.find(characterGuid); reserved != m_reservations.end())
		{
			set(m_occupants, reserved->second);
			set(m_nodePlayers, m_shards.at(reserved->second).node);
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
		Change(characterGuid, [this, &it] { m_places.erase(it); });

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

	ShardInfo ShardDirectory::Describe(const InstanceId& id, const Shard& shard) const
	{
		ShardInfo info;
		info.id = id;
		info.mapId = shard.mapId;
		info.node = shard.node;
		info.state = shard.state;
		info.emptySince = shard.emptySince;
		info.players = static_cast<uint32>(GetOccupants(id).size());
		for (const uint64 characterGuid : GetPlayersIn(id))
		{
			++info.languages[GetLocaleOf(characterGuid)];
		}
		return info;
	}
}
