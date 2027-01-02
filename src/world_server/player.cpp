// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "player.h"
#include "game_protocol/ping.h"
#include "game_protocol/client_opcodes.h"
#include "math/math_utils.h"

#include "player_manager.h"
#include "lua_script_mgr.h"
#include "base/crash_context.h"
#include "base/utilities.h"
#include "game_server/world/each_tile_in_region.h"
#include "game_server/world/each_tile_in_sight.h"
#include "game_server/objects/game_creature_s.h"
#include "game_server/objects/game_world_object_s.h"
#include "game_server/world/visibility_tile.h"
#include "game_server/objects/game_object_s.h"
#include "game_server/objects/game_player_s.h"
#include "game/spell_target_map.h"
#include "game/update_compressor.h"
#include "game_server/objects/game_bag_s.h"
#include "proto_data/project.h"
#include "game/emote_defs.h"
#include "game_server/emote_utils.h"
#include "game/loot.h"
#include "game/vendor.h"
#include "game_server/world/universe.h"
#include "game_server/pets/pet_manager.h"
#include "game_server/condition_mgr.h"
#include "game_server/world/tile_subscriber.h"
#include "game_server/world/remote_view.h"
#include "binary_io/vector_sink.h"
#include "binary_io/writer.h"
#include "group_manager.h"
#include "save_schedule.h"
#include "shard_arrival_check.h"
#include "game_server/item_notify.h"
#include "game_server/spells/aura_container.h"
#include "game_server/shard_move_rules.h"
#include "game_server/trainer_purchase.h"

#include <algorithm>
#include <zlib.h>

namespace mmo
{
	Player::Player(PlayerManager& playerManager, RealmConnector& realmConnector, std::shared_ptr<GamePlayerS> characterObject, CharacterData characterData, const proto::Project& project, WorldInstance& instance, ConditionMgr& conditionMgr)
		: m_manager(playerManager)
		, m_connector(realmConnector)
		, m_character(std::move(characterObject))
		, m_characterData(std::move(characterData))
		, m_project(project)
		, m_groupUpdate(instance.GetUniverse().GetTimers())
		, m_conditionMgr(conditionMgr)
		, m_timeSyncTimer(instance.GetUniverse().GetTimers())
		, m_saveTimer(instance.GetUniverse().GetTimers())
		, m_tradeDistanceCheckTimer(instance.GetUniverse().GetTimers())
		, m_shardMoveTimer(instance.GetUniverse().GetTimers())
		, m_pendingReviveTimeout(instance.GetUniverse().GetTimers())
		, m_cutsceneTick(instance.GetUniverse().GetTimers())
	{
		m_cutsceneTick.ended.connect(*this, &Player::OnCutsceneTick);

		m_character->SetNetUnitWatcher(this);
		m_character->SetPlayerWatcher(this);

		// Inventory change signals
		auto& inventory = m_character->GetInventory();

		m_characterConnections += {
			// Spawn signals
			m_character->spawned.connect(*this, &Player::OnSpawned),
			m_character->despawned.connect(*this, &Player::OnDespawned),

			// Death signal - closes any open loot dialog so a death mid-loot never leaves
			// the character kneeling in the loot pose after reviving.
			m_character->killed.connect(*this, &Player::OnKilled),

			// Movement signals
			m_character->tileChangePending.connect(*this, &Player::OnTileChangePending),

			// Spell signals
			m_character->spellLearned.connect(*this, &Player::OnSpellLearned),
			m_character->spellUnlearned.connect(*this, &Player::OnSpellUnlearned),
			m_character->spellCooldownStarted.connect(*this, &Player::OnSpellCooldownStarted),
			m_character->spellCooldownsReset.connect(*this, &Player::OnSpellCooldownsReset),

			// Profession skill signals
			m_character->tradeSkillLearned.connect([this](uint32)
			{
				if (m_spawned)
				{
					SendTradeSkills();
					SaveCharacterData();
				}
			}),
			m_character->tradeSkillChanged.connect([this](const uint32 skillId)
			{
				if (m_spawned)
				{
					SendTradeSkillUpdate(skillId);
				}
			}),

			// World object script hook
			m_character->worldObjectUsed.connect([this](GameWorldObjectS& object)
			{
				if (LuaScriptMgr* scripts = GetScriptMgr())
				{
					scripts->OnUse(object, *m_character);
				}
			}),

			// Emote unlock signal
			m_character->emoteLearned.connect(*this, &Player::OnEmoteLearned),

			// Talent / attribute reset signals
			m_character->talentsReset.connect(*this, &Player::OnTalentsReset),
			m_character->attributePointsReset.connect(*this, &Player::OnAttributePointsReset),

			// Class switch signal
			m_character->classChanged.connect(*this, &Player::OnClassChanged),

			// Known-class set changed (e.g. a class-change spell was learned)
			m_character->knownClassesChanged.connect(*this, &Player::OnKnownClassesChanged),

			// Persistent pets: every change is saved, and new pets are created by the realm
			m_character->storedPetsChanged.connect([this]()
			{
				SaveStoredPets();
			}),
			m_character->petCreationRequested.connect([this](const PersistentPetData& request)
			{
				m_connector.SendCreatePet(m_character->GetGuid(), request);
			}),

			// Inventory signals
			inventory.itemInstanceCreated.connect(this, &Player::OnItemCreated),
			inventory.itemInstanceUpdated.connect(this, &Player::OnItemUpdated),
			inventory.itemInstanceDestroyed.connect(this, &Player::OnItemDestroyed),

			// Running out of Vigor and taking damage close the glider.
			m_character->GetVigor().exhausted.connect([this]()
			{
				if (m_character->GetVigor().IsGliding())
				{
					ForceStopGlide("out of vigor");
				}
			}),
			m_character->damageTakenAmount.connect([this](GameUnitS*, const uint32 amount, uint32)
			{
				if (amount > 0 && m_character->GetVigor().IsGliding())
				{
					ForceStopGlide("damage taken");
				}
			}),
			// Taking the glider off (or losing it) mid-air closes the glider; not a violation.
			m_character->gliderUnequipped.connect([this]()
			{
				if (m_character->GetVigor().IsGliding())
				{
					ForceStopGlide("glider unequipped");
				}
			}),

			// Combat history for bug reports
			m_character->damageTakenAmount.connect([this](GameUnitS* attacker, const uint32 amount, const uint32 school)
			{
				RecordCombatEvent(combat_event_type::DamageTaken, attacker ? attacker->GetGuid() : 0, 0, amount, school);
			}),
			m_character->healedAmount.connect([this](GameUnitS* healer, const uint32 amount)
			{
				RecordCombatEvent(combat_event_type::HealTaken, healer ? healer->GetGuid() : 0, 0, amount, 0);
			}),
			m_character->auraApplyChanged.connect([this](const AuraContainer& aura, const bool applied)
			{
				RecordCombatEvent(applied ? combat_event_type::AuraApplied : combat_event_type::AuraRemoved, aura.GetCasterId(), aura.GetSpellId(), 0, 0);
			}),
			m_character->startedCasting.connect([this](const proto::SpellEntry& spell)
			{
				m_lastCastSpellId = spell.id();
				RecordCombatEvent(combat_event_type::CastStarted, m_character->Get<uint64>(object_fields::TargetUnit), spell.id(), 0, 0);
			}),
			m_character->finishedCasting.connect([this](const bool succeeded)
			{
				RecordCombatEvent(combat_event_type::CastFinished, 0, m_lastCastSpellId, succeeded ? 1 : 0, 0);
			}),
		};

		// Group update signal
		m_groupUpdate.ended.connect([&]()
			{
				const Vector3 location(m_character->GetPosition());

				// Get group id
				auto groupId = m_character->GetGroupId();
				std::vector<uint64> nearbyMembers;

				// Determine nearby party members (they see the character itself and need no report)
				if (groupId != 0)
				{
					instance.GetUnitFinder().FindUnits(Circle(location.x, location.z, 40.0f), [this, groupId, &nearbyMembers](GameUnitS& unit) -> bool
						{
							// Only characters
							if (!unit.IsPlayer())
							{
								return true;
							}

							// Check characters group
							GamePlayerS* character = static_cast<GamePlayerS*>(&unit);
							if (character->GetGroupId() == groupId &&
								character->GetGuid() != GetCharacterGuid())
							{
								nearbyMembers.push_back(character->GetGuid());
							}

							return true;
						});
				}

				// Send packet to the realm
				m_connector.SendCharacterGroupUpdate(*m_character, nearbyMembers);
				RefreshMemberReports();
			});

		// Load the full known-spell set (across all classes). Only spells usable by the active class are
		// activated; the rest are preserved so switching back to their class restores them.
		// Profession skills come first: passive unlock spells re-cast at spawn look them up.
		m_character->SetTradeSkills(m_characterData.tradeSkills);
		m_character->SetKnownSpells(m_characterData.spellIds);

		// Load the unlocked emote set, then materialize any always-granted (default-known)
		// emotes the character does not know yet - existing characters pick up emotes that
		// were flagged as always-granted after their creation as if they had always known them.
		m_character->SetKnownEmotes(m_characterData.emoteIds);
		m_character->GrantDefaultEmotes();

		// Setup time sync timer
		m_timeSyncTimer.ended.connect([this]()
			{
				SendTimeSyncRequest();
				// Reschedule next time sync request (every 2 minutes)
				m_timeSyncTimer.SetEnd(GetAsyncTimeMs() + constants::OneMinute * 2);
			});

		// Periodic trade distance check — fires every 2 s while a trade session is active.
		m_shardMoveTimer.ended.connect([this]()
			{
				// The move destroys this object together with the timer, so not from inside it.
				if (m_worldInstance)
				{
					m_worldInstance->GetUniverse().Post([weakThis = weak_from_this()]()
						{
							if (const auto strongThis = weakThis.lock())
							{
								strongThis->TryShardMove();
							}
						});
				}
			});

		m_tradeDistanceCheckTimer.ended.connect([this]()
			{
				if (!m_tradeSession || !m_character)
				{
					return;
				}

				const int myIndex = m_tradeSession->GetPlayerIndex(*this);
				if (myIndex < 0)
				{
					return;
				}

				const int otherIndex = m_tradeSession->GetOtherIndex(myIndex);
				const Player& other = m_tradeSession->GetPlayer(otherIndex);

				const float distanceSq = m_character->GetSquaredDistanceTo(
					other.GetCharacter().GetPosition(), true);

				if (distanceSq > LootDistance * LootDistance)
				{
					CancelTradeSession(static_cast<uint8>(game::trade_close_reason::TooFarAway));
					return;
				}

				// Reschedule for next check
				m_tradeDistanceCheckTimer.SetEnd(GetAsyncTimeMs() + constants::OneSecond * 2);
			});

		// A pending revive offer expires automatically if the player neither accepts nor declines.
		m_pendingReviveTimeout.ended.connect([this]()
			{
				ClearPendingRevive();
			});

		m_saveTimer.ended.connect([this]()
			{
				SaveIfChanged();
				m_saveTimer.SetEnd(GetAsyncTimeMs() + m_saveInterval);
			});
	}

	void Player::UpdateTradeDistanceCheck()
	{
		if (m_tradeSession)
		{
			m_tradeDistanceCheckTimer.SetEnd(GetAsyncTimeMs() + constants::OneSecond * 2);
		}
		else
		{
			m_tradeDistanceCheckTimer.Cancel();
		}
	}

	Player::~Player()
	{
		// Save inventory on logout if dirty
		if (m_character && m_inventoryRepo)
		{
			auto& inventory = m_character->GetInventory();
			if (inventory.IsDirty())
			{
				inventory.SaveToRepository();
			}
		}

		if (m_character)
		{
			m_character->SetNetUnitWatcher(nullptr);
		}

		ResetCutsceneState(false);

		if (m_worldInstance && m_character)
		{
			VisibilityTile &tile = m_worldInstance->GetGrid().RequireTile(GetTileIndex());
			tile.GetWatchers().optionalRemove(this);
			m_worldInstance->RemoveGameObject(*m_character);
		}
	}

	void Player::SetInventoryRepository(std::shared_ptr<IInventoryRepository> repo)
	{
		m_inventoryRepo = std::move(repo);
		if (m_inventoryRepo && m_character)
		{
			DLOG("Setting inventory repository for character " << log_hex_digit(m_character->GetGuid()));
			m_character->GetInventory().SetRepository(m_inventoryRepo.get());

			if (m_saveInterval > 0)
			{
				m_saveTimer.SetEnd(GetFirstSaveTime(m_character->GetGuid(), GetAsyncTimeMs(), m_saveInterval));
			}
		}
		else
		{
			WLOG("Failed to set inventory repository - repo or character is null");
		}
	}

	void Player::OnItemCreated(std::shared_ptr<GameItemS> item, uint16 slot)
	{
		const std::vector<GameObjectS*> objects{ item.get() };
		NotifyObjectsSpawned(objects);
	}

	void Player::OnItemUpdated(std::shared_ptr<GameItemS> item, uint16 slot)
	{
		const std::vector<GameObjectS*> objects{ item.get() };
		NotifyObjectsUpdated(objects);
	}

	void Player::OnItemDestroyed(std::shared_ptr<GameItemS> item, uint16 slot)
	{
		const std::vector<GameObjectS*> objects{ item.get() };
		NotifyObjectsDespawned(objects, game::despawn_reason::Destroyed);
	}

	void Player::UpdateCharacterGroup(uint64 groupId, const std::optional<std::pair<LootMethod, uint8>> lootRules)
	{
		if (m_character)
		{
			uint64 oldGroup = m_character->GetGroupId();
			m_character->SetGroupId(groupId);
			if (lootRules)
			{
				m_character->SetLootMethod(lootRules->first);
				m_character->SetLootThreshold(lootRules->second);
			}

			GroupManager& groupManager = m_connector.GetGroupManager();
			if (oldGroup != 0)
			{
				if (const auto oldGroupObject = groupManager.GetGroup(oldGroup))
				{
					oldGroupObject->RemoveMember(m_character->GetGuid());
				}
				m_character->SetGroup(nullptr);
			}

			if (groupId != 0)
			{
				auto groupObject = groupManager.GetGroup(groupId);
				if (!groupObject)
				{
					groupObject = groupManager.AddGroup(groupId);
				}

				if (groupObject)
				{
					groupObject->AddMember(m_character->GetGuid());
					if (lootRules)
					{
						groupObject->SetLootMethod(lootRules->first, lootRules->second);
					}
					m_character->SetGroup(groupObject.get());
				}
			}

			m_character->Invalidate(object_fields::Health);
			m_character->Invalidate(object_fields::MaxHealth);

			// For every group member in range, also update health fields
			TileIndex2D tileIndex;
			m_character->GetTileIndex(tileIndex);
			ForEachSubscriberInSight(
				m_character->GetWorldInstance()->GetGrid(),
				tileIndex,
				[this, oldGroup, groupId](TileSubscriber& subscriber)
				{
					if (auto* player = dynamic_cast<GamePlayerS*>(&subscriber.GetGameUnit()))
					{
						if ((oldGroup != 0 && player->GetGroupId() == oldGroup) ||
							(groupId != 0 && player->GetGroupId() == groupId))
						{
							player->Invalidate(object_fields::Health);
							player->Invalidate(object_fields::MaxHealth);

							if (auto* member = dynamic_cast<Player*>(&subscriber); member && member != this)
							{
								member->RefreshFieldAudiences();
							}
						}
					}
				});

			RefreshFieldAudiences();
		}

		RefreshMemberReports();
	}

	void Player::RefreshFieldAudiences()
	{
		constexpr uint8 relations = field_audience::Group | field_audience::Friendly | field_audience::Hostile;
		if constexpr ((UsedFieldAudiences & relations) != 0)
		{
			if (!m_worldInstance)
			{
				return;
			}

			std::vector<GameObjectS*> affected;
			for (const auto& [guid, audience] : m_spawnedGuids)
			{
				// A hidden unit receives no updates. It keeps its old audience, so the first update
				// after it has become visible again catches up.
				GameObjectS* object = m_worldInstance->FindObjectByGuid(guid);
				if (object && object->IsUnit() && !IsObjectHiddenForClient(guid) &&
					object->GetFieldAudience(*m_character) != audience)
				{
					affected.push_back(object);
				}
			}

			if (!affected.empty())
			{
				NotifyObjectsUpdated(affected);
			}
		}
	}

	void Player::UpdateCharacterGuild(uint64 guildId)
	{
		if (!m_character)
		{
			return;
		}

		m_character->Set<uint64>(object_fields::Guild, guildId);
		RefreshMemberReports();
	}

	void Player::RefreshMemberReports()
	{
		if (!m_character || (m_character->GetGroupId() == 0 && m_character->Get<uint64>(object_fields::Guild) == 0))
		{
			m_groupUpdate.Cancel();
			return;
		}

		if (!m_groupUpdate.IsRunning())
		{
			m_groupUpdate.SetEnd(GetAsyncTimeMs() + constants::OneSecond * 3);
		}
	}

	void Player::UpdateCharacterGroupLootMethod(const LootMethod lootMethod, const uint64 lootMasterGuid, const uint8 lootThreshold)
	{
		if (m_character)
		{
			m_character->SetLootMethod(lootMethod);
			m_character->SetLootThreshold(lootThreshold);
			m_character->SetLootMasterGuid(lootMasterGuid);

			if (PlayerGroup* group = m_character->GetGroup())
			{
				group->SetLootMethod(lootMethod, lootThreshold);
				group->SetLootMasterGuid(lootMasterGuid);
			}
		}
	}

	void Player::SetGodmode(const bool enable)
	{
		if (m_character->IsGodmode() == enable)
		{
			return;
		}

		m_character->SetGodmode(enable);

		// Godmode decides which objects can be used, so the client needs new flags for all of them
		RefreshObjectInteractability([](const GameWorldObjectS&) { return true; });
	}

	void Player::RefreshQuestObjectInteractability(const uint32 questId)
	{
		RefreshObjectInteractability([questId](const GameWorldObjectS& object)
		{
			return object.GetRequiredQuestId() == questId;
		});
	}

	void Player::RefreshObjectInteractability(const std::function<bool(const GameWorldObjectS&)>& filter)
	{
		if (!m_worldInstance)
		{
			return;
		}

		// Only send updates for objects the client already knows about (i.e. objects in currently
		// visible tiles). Sending an UpdateObject packet for an object the client has never been
		// told about causes the client to crash with an unknown-object error.
		std::vector<GameObjectS*> affected;
		ForEachTileInSight(
			m_worldInstance->GetGrid(),
			GetTileIndex(),
			[&](VisibilityTile& tile)
			{
				for (auto* obj : tile.GetGameObjects())
				{
					if (!obj || obj->GetTypeId() != ObjectTypeId::Object)
					{
						continue;
					}

					GameWorldObjectS* worldObj = dynamic_cast<GameWorldObjectS*>(obj);
					if (worldObj && IsObjectKnown(worldObj->GetGuid()) && filter(*worldObj))
					{
						// The field holds no flags between updates, so a player who loses all flags would
						// not count as a change and the client would keep the old ones.
						worldObj->Invalidate(object_fields::DynamicObjectFlags);
						affected.push_back(worldObj);
					}
				}
			});

		if (!affected.empty())
		{
			NotifyObjectsUpdated(affected);
		}
	}

	void Player::NotifyObjectsUpdated(const std::vector<GameObjectS*>& objects)
	{
		// Prepare dynamic fields for world objects and creatures
		for (const auto& object : objects)
		{
			if (object->GetTypeId() == ObjectTypeId::Object)
			{
				GameWorldObjectS* worldObject = dynamic_cast<GameWorldObjectS*>(object);
				if (worldObject)
				{
					worldObject->PrepareDynamicFieldsFor(*m_character);
				}
			}
			else if (object->GetTypeId() == ObjectTypeId::Unit)
			{
				GameCreatureS* creature = dynamic_cast<GameCreatureS*>(object);
				if (creature)
				{
					creature->PrepareDynamicFieldsFor(*m_character);
				}
			}
		}

		// Handle object field updates if any
		{
			// Build the update body (object count + update blocks) without a packet header so that
			// SendObjectUpdate can decide whether to send it compressed or uncompressed.
			std::vector<char> body;
			io::VectorSink sink(body);
			io::Writer writer(sink);

			const size_t countPosition = sink.Position();
			writer << io::write<uint16>(objects.size());

			uint16 objectUpdateCount = objects.size();
			for (const auto& object : objects)
			{
				// A field this player could not see before counts as an update as well. The own
				// character may not be on the list yet, but was sent in full.
				const uint8 audience = object->GetFieldAudience(*m_character);
				uint8 previousAudience = audience;
				if (const auto known = m_spawnedGuids.find(object->GetGuid()); known != m_spawnedGuids.end())
				{
					previousAudience = std::exchange(known->second, audience);
				}

				const FieldFilter filter = object->GetFieldFilter(audience, previousAudience);
				if (!object->HasFieldUpdateFor(filter))
				{
					objectUpdateCount--;
					continue;
				}

				object->WriteObjectUpdateBlock(writer, filter, false);
			}

			sink.Overwrite(countPosition, reinterpret_cast<const char*>(&objectUpdateCount), sizeof(uint16));

			if (objectUpdateCount > 0)
			{
				SendObjectUpdate(body, false);
			}
		}
		
		// Clear dynamic fields for world objects and creatures
		for (const auto& object : objects)
		{
			if (object->GetTypeId() == ObjectTypeId::Object)
			{
				GameWorldObjectS* worldObject = dynamic_cast<GameWorldObjectS*>(object);
				if (worldObject)
				{
					worldObject->ClearDynamicFields();
				}
			}
			else if (object->GetTypeId() == ObjectTypeId::Unit)
			{
				GameCreatureS* creature = dynamic_cast<GameCreatureS*>(object);
				if (creature)
				{
					creature->ClearDynamicFields();
				}
			}
		}
		
		// Handle aura updates
		for (auto& object : objects)
		{
			// Only units have auras
			if (!object->IsUnit())
			{
				continue;
			}

			GameUnitS* unit = dynamic_cast<GameUnitS*>(object);
			ASSERT(unit);

			// TODO: Check if an aura update is needed and only update auras if necessary

			SendPacket([unit](game::OutgoingPacket& outPacket)
				{
					outPacket.Start(game::realm_client_packet::AuraUpdate);
					unit->BuildAuraPacket(outPacket);
					outPacket.Finish();
				}, false);
		}

		m_connector.Flush(m_character->GetGuid());

		// Being friend or foe to others depends on the own faction, too.
		if (m_character->IsFieldChanged(object_fields::FactionTemplate) &&
			std::find(objects.begin(), objects.end(), m_character.get()) != objects.end())
		{
			RefreshFieldAudiences();
		}
	}

	void Player::NotifyObjectsSpawned(const std::vector<GameObjectS*>& requested, const game::spawn_reason::Type reason)
	{
		// None of these GUIDs may already be known to the client — receiving a second creation
		// packet for the same GUID crashes the client (duplicate entity name in
		// Scene::CreateEntity). A known one means the server's view bookkeeping went wrong
		// somewhere (a spawn without a prior despawn): log it, and leave that object out rather
		// than crash the client, or - through an assert - the whole world node.
		std::vector<GameObjectS*> objects;
		objects.reserve(requested.size());
		for (auto* object : requested)
		{
			const uint64 guid = object->GetGuid();
			if (!m_spawnedGuids.try_emplace(guid, object->GetFieldAudience(*m_character)).second)
			{
				ELOG("Double-spawn detected: GUID " << log_hex_digit(guid)
					<< " (type=" << static_cast<int>(object->GetTypeId()) << ", at " << object->GetPosition() << ")"
					<< " is already known to client " << log_hex_digit(m_character->GetGuid())
					<< " (at " << m_character->GetPosition() << ") — creation skipped");
				continue;
			}

			objects.push_back(object);
		}

		if (objects.empty())
		{
			return;
		}

		// Prepare dynamic fields for world objects and creatures
		for (const auto& object : objects)
		{
			if (object->GetTypeId() == ObjectTypeId::Object)
			{
				GameWorldObjectS* worldObject = dynamic_cast<GameWorldObjectS*>(object);
				if (worldObject)
				{
					worldObject->PrepareDynamicFieldsFor(*m_character);
				}
			}
			else if (object->GetTypeId() == ObjectTypeId::Unit)
			{
				GameCreatureS* creature = dynamic_cast<GameCreatureS*>(object);
				if (creature)
				{
					creature->PrepareDynamicFieldsFor(*m_character);
				}
			}
		}

		// Build the spawn body (object count + creation blocks) without a packet header so that
		// SendObjectUpdate can decide whether to send it compressed or uncompressed.
		{
			std::vector<char> body;
			io::VectorSink sink(body);
			io::Writer writer(sink);

			writer << io::write<uint16>(objects.size());
			for (const auto& object : objects)
			{
				const uint8 audience = object->GetFieldAudience(*m_character);
				object->WriteObjectUpdateBlock(writer, object->GetFieldFilter(audience, audience), true, reason == game::spawn_reason::Spawned);
			}

			SendObjectUpdate(body, true);
		}

		// Clear dynamic fields for world objects and creatures
		for (const auto& object : objects)
		{
			if (object->GetTypeId() == ObjectTypeId::Object)
			{
				GameWorldObjectS* worldObject = dynamic_cast<GameWorldObjectS*>(object);
				if (worldObject)
				{
					worldObject->ClearDynamicFields();
				}
			}
			else if (object->GetTypeId() == ObjectTypeId::Unit)
			{
				GameCreatureS* creature = dynamic_cast<GameCreatureS*>(object);
				if (creature)
				{
					creature->ClearDynamicFields();
				}
			}
		}

		// Send aura update packets for spawned units
		for (const auto& object : objects)
		{
			if (!object->IsUnit())
			{
				continue;
			}

			const GameUnitS* unit = dynamic_cast<GameUnitS*>(object);
			if (!unit)
			{
				continue;
			}

			// Send initial aura update for spawned unit
			SendPacket([unit](game::OutgoingPacket& outPacket)
			{
				outPacket.Start(game::realm_client_packet::AuraUpdate);
				unit->BuildAuraPacket(outPacket);
				outPacket.Finish();
			}, false);

			// Send movement packets
			if (object->IsUnit())
			{
				object->AsUnit().GetMover().SendMovementPackets(*this);
			}
		}

		// Flush packets
		m_connector.Flush(m_character->GetGuid());
	}

	void Player::NotifyObjectsDespawned(const std::vector<GameObjectS*>& requested, const game::despawn_reason::Type reason)
	{
		// An object that walks out of sight of the character stays with the client while the camera
		// of a cutscene still sees it. And whatever happens, the client keeps its own character.
		std::vector<GameObjectS*> objects;
		objects.reserve(requested.size());
		for (auto* object : requested)
		{
			if (object->GetGuid() == m_character->GetGuid())
			{
				continue;
			}

			if (reason == game::despawn_reason::OutOfSight && m_cutsceneView)
			{
				TileIndex2D objectTile;
				if (object->GetTileIndex(objectTile) && m_cutsceneView->Sees(objectTile))
				{
					continue;
				}
			}

			objects.push_back(object);
		}

		DespawnForClient(objects, reason);
	}

	void Player::DespawnForClient(const std::vector<GameObjectS*>& objects, const game::despawn_reason::Type reason)
	{
		if (objects.empty())
		{
			return;
		}

		for (const auto* object : objects)
		{
			m_spawnedGuids.erase(object->GetGuid());
			m_hiddenGuids.erase(object->GetGuid());
		}

		const uint64 currentTarget = m_character->Get<uint64>(object_fields::TargetUnit);
		if (currentTarget != 0)
		{
			for (const auto *gameObject : objects)
			{
				if (gameObject->GetGuid() == currentTarget)
				{
					m_character->Set<uint64>(object_fields::TargetUnit, 0);
					break;
				}
			}
		}

		VisibilityTile &tile = m_worldInstance->GetGrid().RequireTile(GetTileIndex());
		SendPacket([&objects, reason](game::OutgoingPacket& outPacket)
		{
			outPacket.Start(game::realm_client_packet::DestroyObjects);
			outPacket << io::write<uint16>(objects.size());
			outPacket << io::write<uint8>(reason);
			for (const auto *gameObject : objects)
			{
				outPacket << io::write_packed_guid(gameObject->GetGuid());
			}
			outPacket.Finish();
		});
	}

	void Player::NotifyUnitVisibilityChanged(GameUnitS& unit, const bool visible)
	{
		const uint64 guid = unit.GetGuid();

		if (!IsObjectKnown(guid))
		{
			// The client doesn't know this unit yet: a unit that just became visible is
			// spawned normally, an unknown invisible unit stays unknown.
			if (visible)
			{
				const std::vector<GameObjectS*> objects{ &unit };
				NotifyObjectsSpawned(objects);
			}
			return;
		}

		if (visible)
		{
			if (m_hiddenGuids.erase(guid) > 0)
			{
				SendPacket([guid](game::OutgoingPacket& outPacket)
				{
					outPacket.Start(game::realm_client_packet::UnitVisibilityList);
					outPacket
						<< io::write<uint16>(1)
						<< io::write_packed_guid(guid)
						<< io::write<uint16>(0);
					outPacket.Finish();
				});

				// Resync the unit's position, since the client received no movement packets
				// while the unit was hidden. Player-controlled units get a heartbeat-style
				// movement packet with the current movement info ...
				if (HasReceivedTimeSyncResponse())
				{
					MovementInfo info = unit.GetMovementInfo();
					info.timestamp = ServerToClientTime(info.timestamp);

					std::vector<char> buffer;
					io::VectorSink sink{ buffer };
					game::OutgoingPacket movementPacket{ sink };
					movementPacket.Start(game::realm_client_packet::MoveHeartBeat);
					movementPacket << io::write<uint64>(guid) << info;
					movementPacket.Finish();
					SendPacket(movementPacket, buffer);
				}

				// ... while server-controlled units (creatures) resend their active spline.
				unit.GetMover().SendMovementPackets(*this);
			}
			return;
		}

		// Unit became invisible for this client
		if (unit.GetVisibility() == unit_visibility::GroupStealth)
		{
			// Stealth: keep the unit in client memory, just hide it.
			if (m_hiddenGuids.insert(guid).second)
			{
				SendPacket([guid](game::OutgoingPacket& outPacket)
				{
					outPacket.Start(game::realm_client_packet::UnitVisibilityList);
					outPacket
						<< io::write<uint16>(0)
						<< io::write<uint16>(1)
						<< io::write_packed_guid(guid);
					outPacket.Finish();
				});
			}
		}
		else
		{
			// True invisibility keeps its original despawn semantics. Not through
			// NotifyObjectsDespawned: that keeps what the camera of a cutscene still sees, and this
			// unit is gone for both points of view.
			if (unit.GetGuid() != m_character->GetGuid())
			{
				const std::vector<GameObjectS*> objects{ &unit };
				DespawnForClient(objects, game::despawn_reason::OutOfSight);
			}
		}
	}

	void Player::SendPacket(game::Protocol::OutgoingPacket& packet, const std::vector<char>& buffer, bool flush)
	{
		DeliverPacket(packet.GetId(), packet.GetSize(), buffer, flush);
	}

	void Player::DeliverPacket(const uint16 packetId, const uint32 packetSize, const std::vector<char>& buffer, const bool flush) const
	{
		if (m_heldPackets)
		{
			m_heldPackets->push_back({ packetId, packetSize, buffer });
			return;
		}

		m_connector.SendProxyPacket(m_character->GetGuid(), packetId, packetSize, buffer, flush);
	}

	void Player::SendObjectUpdate(const std::vector<char>& updateBody, const bool flush)
	{
		// Update bodies larger than this threshold (in bytes) are zlib-compressed and sent as
		// CompressedUpdateObject instead of UpdateObject to reduce bandwidth usage.
		constexpr size_t compressionThreshold = 100;

		std::vector<char> buffer;
		io::VectorSink sink(buffer);
		game::Protocol::OutgoingPacket packet(sink);

		if (updateBody.size() > compressionThreshold)
		{
			// One for all players: updates are only sent from the world thread.
			static game::UpdateCompressor compressor;
			static std::vector<char> compressed;

			const int result = compressor.Compress(updateBody, compressed);
			if (result == Z_OK)
			{
				// CompressedUpdateObject body: uint32 uncompressed size followed by the zlib stream.
				packet.Start(game::realm_client_packet::CompressedUpdateObject);
				packet << io::write<uint32>(static_cast<uint32>(updateBody.size()));
				packet.Sink().Write(compressed.data(), compressed.size());
				packet.Finish();

				DeliverPacket(packet.GetId(), packet.GetSize(), buffer, flush);
				return;
			}

			// Compression failed for some reason - fall back to sending the data uncompressed.
			WLOG("Failed to compress object update (zlib error " << result << "), sending uncompressed");
		}

		packet.Start(game::realm_client_packet::UpdateObject);
		packet.Sink().Write(updateBody.data(), updateBody.size());
		packet.Finish();

		DeliverPacket(packet.GetId(), packet.GetSize(), buffer, flush);
	}

	void Player::HandleProxyPacket(game::client_realm_packet::Type opCode, std::vector<uint8>& buffer)
	{
		// Names the player and packet in a crash report, which the stack alone cannot.
		const CrashContextScope crashContext("client packet 0x%04x (%zu bytes) from character 0x%016llx '%s' on map %u, instance %s",
			static_cast<uint32>(opCode), buffer.size(), static_cast<unsigned long long>(m_character->GetGuid()),
			m_character->GetName().c_str(), m_character->GetMapId(),
			m_worldInstance ? m_worldInstance->GetId().to_string().c_str() : "none");

		// For packets the realm forwards, too: this node does not rely on anybody else's check.
		if (!game::IsAllowedOnNode(opCode, m_gmLevel))
		{
			WLOG("Player " << m_character->GetName() << " may not send packet " << log_hex_digit(static_cast<uint16>(opCode)));
			return;
		}

		io::MemorySource source(reinterpret_cast<char*>(buffer.data()), reinterpret_cast<char*>(buffer.data() + buffer.size()));
		io::Reader reader(source);

		switch(opCode)
		{
		case game::client_realm_packet::SetSelection:
			OnSetSelection(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::RandomRoll:
			OnRandomRoll(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::Emote:
			OnEmote(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::CyclePose:
			OnCyclePose(opCode, buffer.size(), reader);
			break;

#if MMO_WITH_DEV_COMMANDS
		case game::client_realm_packet::CheatCreateMonster:
			OnCheatCreateMonster(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::CheatCreateObject:
			OnCheatCreateObject(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::CheatDestroyMonster:
			OnCheatDestroyMonster(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::CheatFaceMe:
			OnCheatFaceMe(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::CheatFollowMe:
			OnCheatFollowMe(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::CheatPetAdd:
			OnCheatPetAdd(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::CheatPetRemove:
			OnCheatPetRemove(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::CheatPetTame:
			OnCheatPetTame(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::CheatPetMake:
			OnCheatPetMake(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::CheatPlayCutscene:
			OnCheatPlayCutscene(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::CheatLearnSpell:
			OnCheatLearnSpell(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::CheatLearnEmote:
			OnCheatLearnEmote(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::CheatLevelUp:
			OnCheatLevelUp(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::CheatGiveMoney:
			OnCheatGiveMoney(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::CheatAddItem:
			OnCheatAddItem(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::CheatWorldPort:
			OnCheatWorldPort(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::CheatSpeed:
			OnCheatSpeed(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::CheatSwimSpeed:
			OnCheatSwimSpeed(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::CheatCheckLineOfSight:
			OnCheatCheckLineOfSight(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::CheatMorph:
			OnCheatMorph(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::CheatKill:
			OnCheatKill(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::CheatRevive:
			OnCheatRevive(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::CheatSetInstanceVariable:
			OnCheatSetInstanceVariable(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::CheatDamage:
			OnCheatDamage(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::CheatResetCooldowns:
			OnCheatResetCooldowns(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::CheatHeal:
			OnCheatHeal(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::CheatRestorePower:
			OnCheatRestorePower(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::CheatAcceptQuest:
			OnCheatAcceptQuest(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::CheatTurnInQuest:
			OnCheatTurnInQuest(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::CheatClearInventory:
			OnCheatClearInventory(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::CheatClassLevelUp:
			OnCheatClassLevelUp(opCode, buffer.size(), reader);
			break;
#endif

		case game::client_realm_packet::CastSpell:
			OnSpellCast(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::CancelCast:
			OnCancelCast(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::CancelAura:
			OnCancelAura(opCode, buffer.size(), reader);
			break;

		case game::client_realm_packet::AttackSwing:
			OnAttackSwing(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::AttackStop:
			OnAttackStop(opCode, buffer.size(), reader);
			break;

		case game::client_realm_packet::ReviveRequest:
			OnReviveRequest(opCode, buffer.size(), reader);
			break;

		case game::client_realm_packet::ReviveResponse:
			OnReviveResponse(opCode, buffer.size(), reader);
			break;

		case game::client_realm_packet::AutoEquipItem:
			OnAutoEquipItem(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::SwapItem:
			OnSwapItem(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::SwapInvItem:
			OnSwapInvItem(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::SplitItem:
			OnSplitItem(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::SortInventory:
			OnSortInventory(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::DestroyItem:
			OnDestroyItem(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::GossipHello:
			OnGossipHello(opCode, buffer.size(), reader);
			break;

		case game::client_realm_packet::UseObject:
			OnUseObject(opCode, buffer.size(), reader);
			break;

		case game::client_realm_packet::Loot:
			OnLoot(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::AutoStoreLootItem:
			OnAutoStoreLootItem(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::LootMoney:
			OnLootMoney(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::LootRelease:
			OnLootRelease(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::LootRoll:
			OnLootRoll(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::MasterLootItem:
			OnMasterLootItem(opCode, buffer.size(), reader);
			break;

		case game::client_realm_packet::SellItem:
			OnSellItem(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::BuyBackItem:
			OnBuyBackItem(opCode, buffer.size(), reader);
			break;

		case game::client_realm_packet::PetCommand:
			OnPetCommand(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::PetCastSpell:
			OnPetCastSpell(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::PetRename:
			OnPetRename(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::PetNameQuery:
			OnPetNameQuery(opCode, buffer.size(), reader);
			break;

		case game::client_realm_packet::BuyItem:
			OnBuyItem(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::UseItem:
			OnUseItem(opCode, buffer.size(), reader);
			break;

		case game::client_realm_packet::AttributePoint:
			OnAttributePoint(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::TrainerBuySpell:
			OnTrainerBuySpell(opCode, buffer.size(), reader);
			break;

		case game::client_realm_packet::QuestGiverStatusQuery:
			OnQuestGiverStatusQuery(opCode, buffer.size(), reader);
			break;

		case game::client_realm_packet::TrainerMenu:
			OnTrainerMenu(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::ListInventory:
			OnListInventory(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::BankerActivate:
			OnBankerActivate(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::BuyBankBagSlot:
			OnBuyBankBagSlot(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::BuyBagSlot:
			OnBuyBagSlot(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::SetLootToRealmBags:
			OnSetLootToRealmBags(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::PingNode:
			OnPingNode(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::SendMail:
			OnSendMail(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::MailTakeMoney:
			OnMailTakeMoney(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::MailTakeItem:
			OnMailTakeItem(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::QuestGiverHello:
			OnQuestGiverHello(opCode, buffer.size(), reader);
			break;

		case game::client_realm_packet::AcceptQuest:
			OnAcceptQuest(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::AbandonQuest:
			OnAbandonQuest(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::QuestGiverQueryQuest:
			OnQuestGiverQueryQuest(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::QuestGiverCompleteQuest:
			OnQuestGiverCompleteQuest(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::QuestGiverChooseQuestReward:
			QuestGiverChooseQuestReward(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::GossipAction:
			OnGossipAction(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::LearnTalent:
			OnLearnTalent(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::TimePlayedRequest:
			OnTimePlayedRequest(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::CutsceneBegin:
			OnCutsceneBegin(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::CutsceneEnd:
			OnCutsceneEnd(opCode, buffer.size(), reader);
			break;

		case game::client_realm_packet::TimeSyncResponse:
			OnTimeSyncResponse(opCode, buffer.size(), reader);
			break;

		case game::client_realm_packet::AreaTriggerTriggered:
			OnAreaTriggerTriggered(opCode, buffer.size(), reader);
			break;

		case game::client_realm_packet::AreaTriggerLeft:
			OnAreaTriggerLeft(opCode, buffer.size(), reader);
			break;

		case game::client_realm_packet::MoveStartForward:
		case game::client_realm_packet::MoveStartBackward:
		case game::client_realm_packet::MoveStop:
		case game::client_realm_packet::MoveStartStrafeLeft:
		case game::client_realm_packet::MoveStartStrafeRight:
		case game::client_realm_packet::MoveStopStrafe:
		case game::client_realm_packet::MoveStartTurnLeft:
		case game::client_realm_packet::MoveStartTurnRight:
		case game::client_realm_packet::MoveStopTurn:
		case game::client_realm_packet::MoveHeartBeat:
		case game::client_realm_packet::MoveSetFacing:
		case game::client_realm_packet::MoveJump:
		case game::client_realm_packet::MoveFallLand:
		case game::client_realm_packet::MoveStartSwim:
		case game::client_realm_packet::MoveStopSwim:
		case game::client_realm_packet::MoveStartGlide:
		case game::client_realm_packet::MoveStopGlide:
		case game::client_realm_packet::MoveStartWalk:
		case game::client_realm_packet::MoveStopWalk:
		case game::client_realm_packet::MoveEnded:
		case game::client_realm_packet::MoveSplineDone:
			OnMovement(opCode, buffer.size(), reader);
			break;

		case game::client_realm_packet::ShardArrival:
			OnShardArrival(opCode, buffer.size(), reader);
			break;

		case game::client_realm_packet::ForceMoveSetWalkSpeedAck:
		case game::client_realm_packet::ForceMoveSetRunSpeedAck:
		case game::client_realm_packet::ForceMoveSetRunBackSpeedAck:
		case game::client_realm_packet::ForceMoveSetSwimSpeedAck:
		case game::client_realm_packet::ForceMoveSetSwimBackSpeedAck:
		case game::client_realm_packet::ForceMoveSetTurnRateAck:
		case game::client_realm_packet::ForceSetFlightSpeedAck:
		case game::client_realm_packet::ForceSetFlightBackSpeedAck:
		case game::client_realm_packet::MoveTeleportAck:
		case game::client_realm_packet::MoveRootAck:
		case game::client_realm_packet::MoveStunAck:
		case game::client_realm_packet::MoveSleepAck:
		case game::client_realm_packet::MoveFearAck:
		case game::client_realm_packet::MoveDisorientAck:
		case game::client_realm_packet::MoveChargeAck:
			OnClientAck(opCode, buffer.size(), reader);
			break;

		case game::client_realm_packet::TradeInitiate:
			OnTradeInitiate(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::TradeCancelRequest:
			OnTradeCancelRequest(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::TradeAddItem:
			OnTradeAddItem(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::TradeRemoveItem:
			OnTradeRemoveItem(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::TradeSetMoney:
			OnTradeSetMoney(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::TradeAccept:
			OnTradeAccept(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::TradeInviteAccept:
			OnTradeInviteAccept(opCode, buffer.size(), reader);
			break;
		case game::client_realm_packet::TradeInviteDecline:
			OnTradeInviteDecline(opCode, buffer.size(), reader);
			break;
		}
	}

	void Player::OnEmote(uint16 opCode, uint32 size, io::Reader& contentReader)
	{
		uint32 emoteId;
		uint64 targetGuid;
		if (!(contentReader >> io::read<uint32>(emoteId) >> io::read<uint64>(targetGuid)))
		{
			ELOG("Failed to read emote packet");
			return;
		}

		if (!m_broadcastBudget.Spend(GetAsyncTimeMs()))
		{
			return;
		}

		const proto::EmoteEntry* emote = m_project.emotes.getById(emoteId);
		if (!emote)
		{
			WLOG("Player tried to perform unknown emote " << emoteId);
			return;
		}

		if (!m_character->KnowsEmote(emoteId))
		{
			WLOG("Player tried to perform emote " << emoteId << " without knowing it");
			return;
		}

		if (!m_character->IsAlive())
		{
			return;
		}

		// Resolve the optional emote target.
		GameUnitS* target = nullptr;
		if (targetGuid == m_character->GetGuid())
		{
			target = m_character.get();
		}
		else if (targetGuid != 0)
		{
			GameObjectS* targetObject = m_worldInstance->FindObjectByGuid(targetGuid);
			if (targetObject != nullptr &&
				(targetObject->GetTypeId() == ObjectTypeId::Unit || targetObject->GetTypeId() == ObjectTypeId::Player))
			{
				target = static_cast<GameUnitS*>(targetObject);
			}
		}

		// Shows the chat line and lets the target react. The target guid comes from the client, so a
		// unit too far away to notice the emote does not react.
		const auto performTextEmote = [this, emote, emoteId, target]()
		{
			constexpr float reactionDistance = 50.0f;

			m_character->TextEmote(*emote, target);

			if (target != nullptr && target != m_character.get() &&
				target->GetSquaredDistanceTo(m_character->GetPosition(), true) <= reactionDistance * reactionDistance)
			{
				target->RaiseTrigger(trigger_event::OnEmote, { emoteId }, m_character.get());
			}
		};

		switch (emote->emotetype())
		{
		case emote_type::OneShot:
			m_character->NotifyEmote(emoteId);
			performTextEmote();
			break;

		case emote_type::Pose:
		{
			const auto standState = static_cast<unit_stand_state::Type>(emote->standstate());
			if (standState == unit_stand_state::Stand || standState == unit_stand_state::Dead ||
				standState >= unit_stand_state::Count_)
			{
				WLOG("Pose emote " << emoteId << " has invalid stand state " << emote->standstate());
				return;
			}

			// Performing the same pose emote again stands the character back up (toggle).
			if (m_character->GetStandState() == standState)
			{
				m_character->SetStandState(unit_stand_state::Stand);
			}
			else
			{
				m_character->SetStandState(standState);
				performTextEmote();
			}
			break;
		}

		case emote_type::Mood:
			// Performing the active mood again clears it (toggle back to neutral).
			if (m_character->Get<uint32>(object_fields::MoodEmote) == emoteId)
			{
				m_character->Set<uint32>(object_fields::MoodEmote, 0);
			}
			else
			{
				m_character->Set<uint32>(object_fields::MoodEmote, emoteId);
				performTextEmote();
			}
			break;

		case emote_type::CyclePose:
			// Exposes the /pose command as a catalog entry: cycle the current stand state's
			// pose variant instead of playing a one-shot animation. Silent, like /pose.
			CycleCurrentPose();
			break;

		default:
			// Pose variants are only selectable through CyclePose.
			WLOG("Player tried to directly perform non-performable emote " << emoteId);
			break;
		}
	}

	void Player::OnCyclePose(uint16 opCode, uint32 size, io::Reader& contentReader)
	{
		if (!m_character->IsAlive())
		{
			return;
		}

		CycleCurrentPose();
	}

	void Player::CycleCurrentPose()
	{
		// Map the current stand state to its pose-selection context field.
		uint32 contextField;
		switch (m_character->GetStandState())
		{
		case unit_stand_state::Stand:
			contextField = object_fields::IdlePoseEmote;
			break;
		case unit_stand_state::Sit:
			contextField = object_fields::SitPoseEmote;
			break;
		case unit_stand_state::Sleep:
			contextField = object_fields::SleepPoseEmote;
			break;
		default:
			// No pose variants for this stand state.
			return;
		}

		const uint32 contextStandState =
			(contextField == object_fields::IdlePoseEmote) ? unit_stand_state::Stand :
			(contextField == object_fields::SitPoseEmote) ? unit_stand_state::Sit : unit_stand_state::Sleep;

		// Collect the known pose variants for this context, ordered by variant order (then id
		// for a stable order). Variant id 0 always exists implicitly: the default pose.
		std::vector<std::pair<uint32, uint32>> variants;	// (variantorder, emoteId)
		for (const auto& entry : m_project.emotes.getTemplates().entry())
		{
			if (entry.emotetype() != emote_type::PoseVariant)
			{
				continue;
			}

			if (entry.standstate() != contextStandState)
			{
				continue;
			}

			if (!m_character->KnowsEmote(entry.id()))
			{
				continue;
			}

			variants.emplace_back(entry.variantorder(), entry.id());
		}

		if (variants.empty())
		{
			// Nothing to cycle through besides the default pose.
			return;
		}

		std::sort(variants.begin(), variants.end());

		const uint32 current = m_character->Get<uint32>(contextField);
		m_character->Set<uint32>(contextField, SelectNextPoseVariant(variants, current));
	}

	void Player::OnEmoteLearned(const uint32 emoteId)
	{
		if (!m_spawned)
		{
			return;
		}

		SendPacket([emoteId](game::OutgoingPacket& packet)
		{
			packet.Start(game::realm_client_packet::EmoteLearned);
			packet << io::write<uint32>(emoteId);
			packet.Finish();
		});
	}

	void Player::SendInitialEmotes()
	{
		// Sends all unlocked emote ids to the client (default-known emotes are materialized
		// into the set at login, so they are included here).
		SendPacket([&](game::OutgoingPacket& packet)
		{
			packet.Start(game::realm_client_packet::InitialEmotes);

			const auto& emotes = m_character->GetKnownEmoteIds();
			packet << io::write<uint16>(static_cast<uint16>(emotes.size()));
			for (const uint32 emoteId : emotes)
			{
				packet << io::write<uint32>(emoteId);
			}
			packet.Finish();
		}, false);
	}

	void Player::LocalChatMessage(ChatType type, const std::string& message)
	{
		switch (type)
		{
		case ChatType::Say:
			m_character->ChatSay(message);
			break;
		case ChatType::Yell:
			m_character->ChatYell(message);
			break;
		case ChatType::Emote:
			m_character->ChatEmote(message);
			break;
		default:
			WLOG("Chat type " << static_cast<int32>(type) << " is not spoken by a character, message ignored");
			break;
		}
	}

	void Player::SendSystemMessage(const std::string& message) const
	{
		SendPacket([&message](game::OutgoingPacket& packet)
		{
			packet.Start(game::realm_client_packet::ChatMessage);
			packet
				<< io::write_packed_guid(0)
				<< io::write<uint8>(ChatType::System)
				<< io::write_range(message)
				<< io::write<uint8>(0)
				<< io::write<uint8>(0);
			packet.Finish();
		});
	}

	bool Player::IsLooting() const
	{
		return m_loot != nullptr;
	}

	TileIndex2D Player::GetTileIndex() const
	{
		ASSERT(m_worldInstance);

		// The movement snapshot, as the grid files the character and moves this watcher between
		// tiles - not GetPosition, which is the mover's interpolated location during a
		// server-controlled move (charge, fear) and can lie in the next tile already.
		TileIndex2D position;
		m_worldInstance->GetGrid().GetTilePosition(
			m_character->GetMovementInfo().position, position[0], position[1]);

		return position;
	}

	/// Tests if a point is inside a sphere trigger.
	static bool IsPointInSphere(const Vector3& center, const float radius, const Vector3& point)
	{
		const Vector3 delta = point - center;
		const float distanceSquared = delta.GetSquaredLength();
		const float radiusSquared = radius * radius;
		return distanceSquared <= radiusSquared;
	}

	/// Tests if a point is inside an oriented box trigger.
	static bool IsPointInBox(const Vector3& center, const Vector3& halfExtents, const float orientation, const Vector3& point)
	{
		// Transform point to box local space
		Vector3 localPoint = point - center;

		// Project onto the box axes if the box is oriented. The orientation is a facing, so the
		// box local axes are FacingToDirection(orientation) and its perpendicular. Deriving them
		// from the shared helper keeps this in step with the engine wide facing convention.
		//
		// NOTE: an identical copy of this lives in mmo_client/area_trigger_manager.cpp. Both must
		// agree or the client would predict trigger entry the server never confirms.
		if (std::abs(orientation) > 1e-6f)
		{
			const Vector3 axisX = FacingToDirection(Radian(orientation));
			const Vector3 axisZ(-axisX.z, 0.0f, axisX.x);

			const float rotatedX = localPoint.x * axisX.x + localPoint.z * axisX.z;
			const float rotatedZ = localPoint.x * axisZ.x + localPoint.z * axisZ.z;

			localPoint.x = rotatedX;
			localPoint.z = rotatedZ;
		}

		// Check if point is within box bounds
		return std::abs(localPoint.x) <= halfExtents.x &&
			std::abs(localPoint.y) <= halfExtents.y &&
			std::abs(localPoint.z) <= halfExtents.z;
	}

	/// Tests if a point is inside a specific area trigger.
	static bool IsPointInTrigger(const proto::AreaTriggerEntry& trigger, const Vector3& position)
	{
		const Vector3 triggerCenter(trigger.x(), trigger.y(), trigger.z());

		// Check if it's a sphere trigger
		if (trigger.has_radius())
		{
			return IsPointInSphere(triggerCenter, trigger.radius(), position);
		}

		// Check if it's a box trigger
		if (trigger.has_box_x() && trigger.has_box_y() && trigger.has_box_z())
		{
			const Vector3 halfExtents(trigger.box_x() * 0.5f, trigger.box_y() * 0.5f, trigger.box_z() * 0.5f);
			const float orientation = trigger.has_box_o() ? trigger.box_o() : 0.0f;
			return IsPointInBox(triggerCenter, halfExtents, orientation, position);
		}

		// Invalid trigger definition
		WLOG("Area trigger " << trigger.id() << " has neither radius nor box dimensions defined");
		return false;
	}

	void Player::OnAreaTriggerTriggered(uint16 opCode, uint32 size, io::Reader& contentReader)
	{
		uint32 triggerId = 0;
		if (!(contentReader >> io::read<uint32>(triggerId)))
		{
			ELOG("Failed to read AreaTriggerTriggered packet!");
			return;
		}

		// An invisible GM is an observer and must never start scripted events or take portals;
		// they move with port / worldport instead.
		if (m_character && m_character->IsGmInvisible())
		{
			DLOG("Ignoring area trigger " << triggerId << " for invisible game master " << log_hex_digit(m_character->GetGuid()));
			return;
		}

		DLOG("Player triggered area trigger " << triggerId);

		// Get the area trigger from the project
		const proto::AreaTriggerEntry* trigger = m_project.areaTriggers.getById(triggerId);
		if (!trigger)
		{
			ELOG("Client sent area trigger id " << triggerId << " which does not exist in the project!");
			return;
		}

		// Validate that the trigger belongs to the map the player is currently on
		if (!m_worldInstance)
		{
			ELOG("Client sent area trigger id " << triggerId << " but is not in a world instance!");
			return;
		}
		if (trigger->map() != m_worldInstance->GetMapId())
		{
			ELOG("Client sent area trigger id " << triggerId << " which is not on the player's current map!");
			return;
		}

		// Validate that the player is actually in the trigger area
		const Vector3 playerPosition = m_character->GetPosition();
		if (!IsPointInTrigger(*trigger, playerPosition))
		{
			ELOG("Client sent area trigger id " << triggerId << " but player is not in the trigger area!");
			return;
		}

		// A trigger fires when it is entered, not for as long as somebody stands in it
		if (!m_areaTriggers.Enter(triggerId))
		{
			DLOG("Player is in area trigger " << triggerId << " already");
			return;
		}

		// Not every area trigger fires something on entry (updrafts only carry a lift strength). The
		// client reports every trigger it enters, like every trigger it leaves (see OnAreaTriggerLeft).
		if (!trigger->has_on_enter_trigger() || trigger->on_enter_trigger() == 0)
		{
			return;
		}

		// All validation passed
		const proto::TriggerEntry* triggerEntry = m_project.triggers.getById(trigger->on_enter_trigger());
		if (!triggerEntry)
		{
			ELOG("Unable to trigger area trigger " << trigger->id() << ": Unable to find linked trigger entry " << trigger->on_enter_trigger());
			return;
		}

		ASSERT(m_character);

		DLOG("Triggering trigger [" << triggerEntry->id() << "] " << triggerEntry->name() << " due to area trigger " << trigger->id() << " due to overlap of player " << log_hex_digit(m_character->GetGuid()));
		m_character->unitTrigger(*triggerEntry, *m_character, m_character.get());
	}

	void Player::OnAreaTriggerLeft(uint16 opCode, uint32 size, io::Reader& contentReader)
	{
		uint32 triggerId = 0;
		if (!(contentReader >> io::read<uint32>(triggerId)))
		{
			ELOG("Failed to read AreaTriggerLeft packet!");
			return;
		}

		// Invisible GMs never fire area triggers (see OnAreaTriggerTriggered), so leaving one is ignored too.
		if (m_character && m_character->IsGmInvisible())
		{
			return;
		}

		const proto::AreaTriggerEntry* trigger = m_project.areaTriggers.getById(triggerId);
		if (!trigger)
		{
			ELOG("Client sent area trigger left id " << triggerId << " which does not exist!");
			return;
		}

		// Validate that the trigger belongs to the map the player is currently on
		if (!m_worldInstance)
		{
			ELOG("Client sent area trigger left id " << triggerId << " but is not in a world instance!");
			return;
		}
		if (trigger->map() != m_worldInstance->GetMapId())
		{
			ELOG("Client sent area trigger left id " << triggerId << " which is not on the player's current map!");
			return;
		}

		// Whoever entered it may leave it from anywhere (a teleport takes them out). Without an entry, the
		// player has to be close at least.
		if (!m_areaTriggers.Leave(triggerId))
		{
			const float extent = trigger->has_radius() ? trigger->radius() :
				Vector3(trigger->box_x() * 0.5f, trigger->box_y() * 0.5f, trigger->box_z() * 0.5f).GetLength();
			const Vector3 center(trigger->x(), trigger->y(), trigger->z());
			if ((m_character->GetPosition() - center).GetLength() > extent + AreaTriggerPresence::MaxLeaveDistance)
			{
				WLOG("Client sent area trigger left id " << triggerId << " but player was never in there");
				return;
			}
		}

		if (!trigger->has_on_exit_trigger() || trigger->on_exit_trigger() == 0)
		{
			return;
		}

		const proto::TriggerEntry* triggerEntry = m_project.triggers.getById(trigger->on_exit_trigger());
		if (!triggerEntry)
		{
			ELOG("Area trigger " << triggerId << ": exit trigger " << trigger->on_exit_trigger() << " not found");
			return;
		}

		ASSERT(m_character);

		DLOG("Triggering exit trigger [" << triggerEntry->id() << "] " << triggerEntry->name() << " due to area trigger " << trigger->id());
		m_character->unitTrigger(*triggerEntry, *m_character, m_character.get());
	}

	void Player::OnSpawned(WorldInstance& instance)
	{
		DLOG("Player spawned on map " << instance.GetMapId() << ", instance " << instance.GetId() << "...");

		// Reset speed-check baseline so the first position packet after zone entry
		// does not produce a false-positive speed violation.
		m_lastPositionPacketTimestamp = 0;
		m_travelBudget.Refill(GetAsyncTimeMs());
		m_pendingTeleports = 0;
		m_areaTriggers.Clear();
		m_lastPositionPacketPos = {};
		m_lastPositionPacketFlags = 0;

		m_worldInstance = &instance;

		const bool isShardChange = m_transit.has_value();
		m_arrivalTime = GetAsyncTimeMs();

		// Restore persisted auras and cooldowns before the spawn packet is built so the auras are
		// included in the initial object creation packet sent below.
		m_character->RestorePersistentAuras(m_characterData.auras);
		m_character->RestorePersistentCooldowns(m_characterData.cooldowns);

		// A character that enters the world for the very first time is shown the intro of its race.
		// Nothing has been played yet exactly then: the played time is saved whenever the character
		// leaves a world, so every later entry (relog, teleport to another map) finds it above zero.
		//
		// The cutscene is announced before the character itself is sent. The client loads the world
		// when it receives its character, and it has to know by then that a cutscene follows: its
		// loading screen stays up until the world at the first picture of the cutscene is loaded
		// too, instead of going away and coming back.
		if (m_characterData.timePlayed == 0 && !isShardChange)
		{
			const proto::RaceEntry* race = m_character->GetRaceEntry();
			if (race && race->cinematic() != 0)
			{
				StartCutscene(race->cinematic());
			}
		}

		// Ensure the inventory is initialized
		std::vector<GameObjectS*> objects;
		objects.push_back(m_character.get());

		// Notify player about spawned objects
		if (isShardChange)
		{
			m_heldPackets.emplace();
		}
		else
		{
			NotifyObjectsSpawned(objects);
		}

		VisibilityTile &tile = m_worldInstance->GetGrid().RequireTile(GetTileIndex());
		tile.GetWatchers().add(this);

		if (isShardChange)
		{
			// The character goes on moving at once, which needs the time. What is around it follows
			// when the character is complete.
			SendTimeSyncRequest();
		}
		else
		{
			// Spawn tile objects
			ForEachTileInSight(
				m_worldInstance->GetGrid(),
				tile.GetPosition(),
				[this](VisibilityTile &tile)
			{
				SpawnTileObjects(tile);
			});
		}

		if (const CharacterClassData* activeClass = m_characterData.GetActiveClass())
		{
			m_character->InitializeTalents(activeClass->talentRanks);
		}

		// Send initial spells
		SendInitialSpells();

		// Send the unlocked emote set
		SendInitialEmotes();

		// Send the set of known classes (with their per-class levels) for the multi-class UI.
		SendKnownClasses();

		// Inform the client about any active spell cooldowns (restored above) so the action bar
		// shows the remaining cooldown right after spawning.
		const std::vector<PersistentCooldownData> activeCooldowns = m_character->GetPersistentCooldowns();
		if (!activeCooldowns.empty())
		{
			SendPacket([&activeCooldowns](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::SpellCooldown);
				packet << io::write<uint16>(static_cast<uint16>(activeCooldowns.size()));
				for (const auto& cooldown : activeCooldowns)
				{
					packet
						<< io::write<uint32>(cooldown.spellId)
						<< io::write<uint32>(static_cast<uint32>(cooldown.remainingMs));
				}
				packet.Finish();
			}, false);
		}

		// Cast passive spells after spawn, so that SpellMods are sent AFTER the spawn packet
		// and BEFORE health is set below, because they may raise its maximum
		m_character->ActivatePassiveSpells();

		// Sent after the passives so the list is final
		SendTradeSkills();

		// Ensure the inventory is initialized
		objects.clear();
		m_character->GetInventory().ConstructFromRealmData(objects);
		if (!objects.empty())
		{
			NotifyObjectsSpawned(objects);
		}

		// Passive spells (and thus weapon/armor proficiencies) were cast above and the inventory now
		// exists, so we can finally tell whether each equipped item is usable by the active class. An
		// item equipped under a different class and kept across a logout may no longer be usable; flag
		// and hide it so it renders as disabled. Its stat contribution was already filtered out by the
		// proficiency guard in ApplyItemStats during construction.
		m_character->GetInventory().RevalidateEquippedItems();

		// Another character of the account may have changed the realm bags since the quests were saved. The client
		// already knows this character and its items, so it gets every change like one during the game.
		m_character->RevalidateItemQuests();
		
		// Once again update health and power values after constructing inventory
		m_character->Set<uint32>(object_fields::Health, Clamp(m_characterData.hp, 0u, m_character->Get<uint32>(object_fields::MaxHealth)));
		m_character->Set<uint32>(object_fields::Mana, Clamp(m_characterData.mana, 0u, m_character->Get<uint32>(object_fields::MaxMana)));
		m_character->Set<uint32>(object_fields::Rage, m_characterData.rage);
		m_character->Set<uint32>(object_fields::Energy, m_characterData.energy);

		// Start regeneration immediately
		m_character->StartRegeneration();

		// Trigger group change to start synchronizing group data
		if (m_characterData.groupId != 0)
		{
			UpdateCharacterGroup(m_characterData.groupId);
		}

		// Guild mates see the character on their maps even without a group
		RefreshMemberReports();

		// Send current game time to player
		SendGameTimeInfo();

		if (!isShardChange)
		{
			// Send initial time sync request
			SendTimeSyncRequest();
		}

		// Lets track the session start time		
    	m_sessionStartTime = std::chrono::steady_clock::now();
		m_spawned = true;

		if (m_notifyAttributeRefundOnSpawn)
		{
			m_notifyAttributeRefundOnSpawn = false;
			OnAttributePointsReset();
		}

		// Allow the client to transition into falling state without a jump packet.
		// This handles the case where the player spawns in the air (e.g., cross-map teleport).
		m_pendingFallStart = true;

		if (isShardChange)
		{
			// Only now do its items and passive spells count. Nobody else has been sent the character
			// yet, so nobody misses the changes.
			const std::vector<HeldPacket> held = std::move(*m_heldPackets);
			m_heldPackets.reset();
			NotifyObjectsSpawned({ m_character.get() });
			m_character->ClearFieldChanges();
			for (const HeldPacket& packet : held)
			{
				DeliverPacket(packet.id, packet.size, packet.buffer, false);
			}

			SpawnSurroundings();
			SendPacket([](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::ShardArrived);
				packet.Finish();
			});
		}
	}

	void Player::OnDespawned(GameObjectS& object)
	{
		m_spawned = false;

		// Cancel any active trade session so the other player is notified
		if (m_tradeSession)
		{
			const int myIndex = m_tradeSession->GetPlayerIndex(*this);
			if (myIndex >= 0)
			{
				const int otherIndex = m_tradeSession->GetOtherIndex(myIndex);
				Player& other = m_tradeSession->GetPlayer(otherIndex);
				const uint8 disconnectedReason = static_cast<uint8>(game::trade_close_reason::Disconnected);
				other.SendPacket([disconnectedReason](game::OutgoingPacket& packet)
				{
					packet.Start(game::realm_client_packet::TradeSessionClosed);
					packet << io::write<uint8>(disconnectedReason);
					packet.Finish();
				});
				other.SetTradeSession(nullptr);
			}
			m_tradeSession = nullptr;
		}

		// Leaving the world (logout, map change) ends a glide.
		m_character->EndGlide();
		m_glideValidator.End();
		m_glideForceStopTime = 0;

		// The camera of a running cutscene no longer watches either. The client forgets the world
		// on its own, so it is told nothing.
		ResetCutsceneState(false);

		// No longer watch for network events
		m_character->SetNetUnitWatcher(nullptr);

		SaveCharacterData();

		// Find our tile
		TileIndex2D tileIndex = GetTileIndex();
		VisibilityTile& tile = m_worldInstance->GetGrid().RequireTile(tileIndex);
		tile.GetWatchers().remove(this);
	}

	void Player::OnKilled(GameUnitS* killer)
	{
		// Whoever dies in front of a portal does not go through it.
		m_departure.Cancel();

		EndCutscene(cutscene_end_reason::Cancelled);

		// Fires exactly once per death (GameUnitS::Damage only reaches OnKilled on the health
		// transition to 0, and further damage on an already-dead unit returns early). Close the
		// loot dialog right here rather than in OnReviveRequest: CloseLootDialog also sends
		// LootReleaseResponse, so it clears both the Looting unit flag and the client's loot
		// frame, and doing it at death (not at release) avoids the window between death and
		// release where the character would otherwise still show as looting.
		CloseLootDialog();

		// Dying ends a glide. A death through damage already closed it (damageTakenAmount), but a
		// death without damage (GM kill, falling below the death height) would otherwise keep the
		// Vigor drain running until the corpse lands.
		if (m_character->GetVigor().IsGliding())
		{
			ForceStopGlide("died");
		}
	}

	void Player::OnTileChangePending(VisibilityTile& oldTile, VisibilityTile& newTile)
	{
		ASSERT(m_worldInstance);
		
		oldTile.GetWatchers().remove(this);
		newTile.GetWatchers().add(this);
		
		ForEachTileInSightWithout(
			m_worldInstance->GetGrid(),
			oldTile.GetPosition(),
			newTile.GetPosition(),
			[this](VisibilityTile &tile)
			{
				// The camera of a cutscene may still see what the character leaves behind
				if (m_cutsceneView && m_cutsceneView->Sees(tile.GetPosition()))
				{
					return;
				}

				// Only despawn objects the client actually knows about.  Invisible units
				// (e.g. those with a ModVisibility aura) are never sent as creation packets,
				// so sending a destroy for them would cause a client disconnect.
				std::vector<uint64> toDestroy;
				toDestroy.reserve(tile.GetGameObjects().size());
				for (const auto *object : tile.GetGameObjects())
				{
					if (object->GetGuid() != m_character->GetGuid() && m_spawnedGuids.contains(object->GetGuid()))
					{
						toDestroy.push_back(object->GetGuid());
					}
				}

				if (toDestroy.empty())
				{
					return;
				}

				this->SendPacket([&toDestroy](game::OutgoingPacket& outPacket)
				{
					outPacket.Start(game::realm_client_packet::DestroyObjects);
					outPacket << io::write<uint16>(static_cast<uint16>(toDestroy.size()));
					outPacket << io::write<uint8>(game::despawn_reason::OutOfSight);
					for (const uint64 guid : toDestroy)
					{
						outPacket << io::write_packed_guid(guid);
					}
					outPacket.Finish();
				});

				// Update our tracking — these objects are leaving the client's view
				for (const uint64 guid : toDestroy)
				{
					m_spawnedGuids.erase(guid);
					m_hiddenGuids.erase(guid);
				}
			});

		ForEachTileInSightWithout(
			m_worldInstance->GetGrid(),
			newTile.GetPosition(),
			oldTile.GetPosition(),
			[this](VisibilityTile &tile)
		{
			SpawnTileObjects(tile);
		});
	}

	void Player::SpawnSurroundings()
	{
		std::vector<GameObjectS*> objects;
		ForEachTileInSight(m_worldInstance->GetGrid(), GetTileIndex(), [this, &objects](VisibilityTile& tile)
		{
			CollectTileObjects(tile, objects);
		});

		const Vector3 center = m_character->GetPosition();
		std::sort(objects.begin(), objects.end(), [&center](const GameObjectS* left, const GameObjectS* right)
		{
			return (left->GetPosition() - center).GetSquaredLength() < (right->GetPosition() - center).GetSquaredLength();
		});

		constexpr size_t objectsPerPacket = 4;
		for (size_t i = 0; i < objects.size(); i += objectsPerPacket)
		{
			NotifyObjectsSpawned(std::vector<GameObjectS*>(objects.begin() + i, objects.begin() + std::min(i + objectsPerPacket, objects.size())));
		}
	}

	void Player::SpawnTileObjects(VisibilityTile& tile)
	{
		std::vector<GameObjectS*> objects;
		objects.reserve(tile.GetGameObjects().size());
		CollectTileObjects(tile, objects);
		if (objects.empty())
		{
			return;
		}

		NotifyObjectsSpawned(objects);
	}

	void Player::CollectTileObjects(VisibilityTile& tile, std::vector<GameObjectS*>& objects) const
	{
		for (auto *obj : tile.GetGameObjects())
		{
			ASSERT(obj);
			if (obj->GetGuid() == GetCharacterGuid())
			{
				continue;
			}

			// Already sent through the camera of a cutscene
			if (m_cutsceneView && m_spawnedGuids.contains(obj->GetGuid()))
			{
				continue;
			}

			// Mirror the visibility check that AddGameObject already applies — don't send
			// a creation packet for a unit the player cannot currently see (e.g. invisible
			// due to a ModVisibility aura).  If that unit later becomes visible,
			// UpdateVisibilityAndView will send the creation packet at that point.
			if (obj->IsUnit() && !obj->AsUnit().CanBeSeenBy(*m_character))
			{
				continue;
			}

			objects.push_back(obj);
		}
	}

	void Player::SaveCharacterData() const
	{
		if (!m_character)
		{
			return;
		}

		DLOG("Time played: " << GetTimePlayed() << " seconds");
		m_connector.SendCharacterData(m_worldInstance->GetMapId(), m_worldInstance->GetId(), GetTimePlayed(), *m_character);
		SaveStoredPets();
	}

	void Player::SaveIfChanged()
	{
		if (!m_character || !m_spawned)
		{
			return;
		}

		// The inventory first: a crash in between must not leave the character without the money for an item it
		// does not have either.
		SaveInventoryIfDirty();

		std::vector<char> state;
		io::VectorSink sink(state);
		io::Writer writer(sink);
		writer << *m_character;
		if (m_saveFilter.IsChanged(std::string_view(state.data(), state.size())))
		{
			SaveCharacterData();
		}
	}

	void Player::SaveStoredPets() const
	{
		if (!m_character || !m_storedPetsReceived)
		{
			return;
		}

		m_connector.SendPetData(m_character->GetGuid(), m_character->GetStoredPets());
	}

	void Player::ApplyStoredPets(std::vector<PersistentPetData> pets)
	{
		// Set first: applying them can summon a pet, which is a change to save.
		m_storedPetsReceived = true;
		m_character->SetStoredPets(std::move(pets));
	}

	bool Player::ArePetsAvailable() const
	{
		return m_connector.IsSubsystemAvailable(game::subsystem::Pets);
	}

	bool Player::AreStoredPetsLoaded() const
	{
		return m_storedPetsReceived;
	}

	void Player::OpenLootDialog(std::shared_ptr<LootInstance> lootInstance, std::shared_ptr<GameObjectS> source)
	{
		// First, close a potential previous loot dialog
		CloseLootDialog();

		if (!source)
		{
			WLOG("No loot source given!");
			return;
		}

		// Check if the distance is okay
		if (source->HasMovementInfo() &&
			m_character->GetSquaredDistanceTo(source->GetPosition(), true) >= LootDistance * LootDistance)
		{
			// Distance is too big
			WLOG("Player tried to open loot of target which is too far away!");
			return;
		}

		m_loot = lootInstance;
		m_lootSource = source;

		m_character->AddFlag<uint32>(object_fields::Flags, unit_flags::Looting);

		// Watch loot source
		m_onLootSourceDespawned = source->despawned.connect([this](GameObjectS& object)
		{
			CloseLootDialog();
		});

		// Watch for loot signals
		m_lootSignals += {
			m_loot->cleared.connect([this]()
			{
				CloseLootDialog();
			}),
			m_loot->itemRemoved.connect([this](uint8 slot)
			{
				SendPacket([&slot](game::OutgoingPacket& packet)
				{
					packet.Start(game::realm_client_packet::LootRemoved);
					packet << io::write<uint8>(slot);
					packet.Finish();
				});
			}),
		};

		if (m_loot->HasActiveRolls() && !m_loot->AreRollsStarted())
		{
			m_loot->MarkRollsStarted();

			for (const auto& [slot, rollData] : m_loot->GetRollDataMap())
			{
				const LootItem* lootItem = m_loot->GetLootDefinition(slot);
				if (!lootItem)
				{
					continue;
				}

				constexpr uint32 rollTime = static_cast<uint32>(LootInstance::RollDuration);
				std::vector<char> buffer;
				io::VectorSink sink(buffer);
				game::OutgoingPacket rollPacket(sink);
				rollPacket.Start(game::realm_client_packet::StartLootRoll);
				rollPacket
					<< io::write<uint64>(source->GetGuid())
					<< io::write<uint8>(slot)
					<< io::write<uint32>(lootItem->definition.item())
					<< io::write<uint32>(rollTime);
				rollPacket.Finish();

				source->ForEachSubscriberInSight([&rollData, &rollPacket, &buffer](TileSubscriber& subscriber)
				{
					if (!subscriber.GetGameUnit().IsPlayer())
					{
						return;
					}

					if (!rollData.eligiblePlayers.contains(subscriber.GetGameUnit().GetGuid()))
					{
						return;
					}

					subscriber.SendPacket(rollPacket, buffer);
				});
			}
		}

		// Send the actual loot data
		SendPacket([&](game::OutgoingPacket& packet)
		{
			packet.Start(game::realm_client_packet::LootResponse);
			packet
				<< io::write<uint64>(m_loot->GetLootGuid())
				<< io::write<uint8>(loot_type::Corpse);
			lootInstance->Serialize(packet, m_character->GetGuid());
			packet.Finish();
		});
	}

	void Player::CloseLootDialog()
	{
		m_lootSignals.disconnect();
		m_onLootSourceDespawned.disconnect();

		if (!m_loot)
		{
			return;
		}

		m_loot->closed(m_character->GetGuid());

		// If the loot instance is empty (no items, no gold) and we have a source creature,
		// clear the loot from it now so it stops being flagged as lootable. This handles
		// the case where a creature intentionally has an empty loot instance (to motivate
		// the player to check) — once the player closes the window, the flag should drop.
		if (m_loot->IsEmpty() && m_lootSource)
		{
			if (const auto creature = std::dynamic_pointer_cast<GameCreatureS>(m_lootSource))
			{
				creature->SetUnitLoot(nullptr);
			}
		}

		// Notify player
		SendPacket([&](game::OutgoingPacket& packet)
		{
			packet.Start(game::realm_client_packet::LootReleaseResponse);
			packet << io::write<uint64>(m_loot->GetLootGuid());
			packet.Finish();
		});

		m_character->RemoveFlag<uint32>(object_fields::Flags, unit_flags::Looting);

		m_loot = nullptr;
		m_lootSource = nullptr;
	}

	void Player::OnSetSelection(uint16 opCode, uint32 size, io::Reader& contentReader)
	{
		uint64 selectedObject;
		if (!(contentReader >> io::read<uint64>(selectedObject)))
		{
			return;
		}

		// Update field (update will be sent to all clients around)
		m_character->SetTarget(selectedObject);
	}

	void Player::Kick()
	{
		m_connector.QueueKick(m_character->GetGuid());
	}

	bool Player::ValidateClientPosition(const Vector3& position, const uint16 opCode)
	{
		if (m_worldInstance && m_worldInstance->IsValidPosition(position))
		{
			return true;
		}

		// No legitimate client sends a position the world cannot hold, and applying one indexes
		// the world grids out of range. Kick rather than correct.
		ELOG("[AntiCheat] Kicking player " << m_character->GetName() << " (GUID " << log_hex_digit(m_character->GetGuid())
			<< "): invalid position (" << position.x << ", " << position.y << ", " << position.z << ") in packet " << log_hex_digit(opCode));
		Kick();
		return false;
	}

	void Player::SendTrainerBuyError(uint64 trainerGuid, trainer_result::Type result) const
	{
		SendPacket([trainerGuid, result](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::TrainerBuyError);
				packet << io::write<uint64>(trainerGuid) << io::write<uint8>(result);
				packet.Finish();
			});
	}

	void Player::SendTrainerBuySucceeded(uint64 trainerGuid, uint32 spellId) const
	{
		SendPacket([trainerGuid, spellId](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::TrainerBuySucceeded);
				packet << io::write<uint64>(trainerGuid) << io::write<uint32>(spellId);
				packet.Finish();
			});
	}

	void Player::SendQuestDetails(uint64 questgiverGuid, const proto::QuestEntry& quest)
	{
		SendPacket([questgiverGuid, quest, this](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::QuestGiverQuestDetails);
				packet
					<< io::write<uint64>(questgiverGuid)
					<< io::write<uint32>(quest.id())
					<< io::write_dynamic_range<uint8>(GetLocalizedString(quest.name(), quest.name_loc(), GetLocale()))
					<< io::write_dynamic_range<uint16>(GetLocalizedString(quest.detailstext(), quest.detailstext_loc(), GetLocale()))
					<< io::write_dynamic_range<uint16>(GetLocalizedString(quest.objectivestext(), quest.objectivestext_loc(), GetLocale()))
					<< io::write<uint32>(quest.suggestedplayers());

				if (quest.flags() & quest_flags::HiddenRewards)
				{
					packet
						<< io::write<uint32>(0) << io::write<uint32>(0) << io::write<uint32>(0);
				}
				else
				{
					packet
						<< io::write<uint32>(quest.rewarditemschoice_size());
					for (const auto& reward : quest.rewarditemschoice())
					{
						packet
							<< io::write<uint32>(reward.itemid())
							<< io::write<uint32>(reward.count());
						const auto* item = m_project.items.getById(reward.itemid());
						packet
							<< io::write<uint32>(item ? item->displayid() : 0);
					}

					packet
						<< io::write<uint32>(quest.rewarditems_size());
					for (const auto& reward : quest.rewarditems())
					{
						packet
							<< io::write<uint32>(reward.itemid())
							<< io::write<uint32>(reward.count());
						const auto* item = m_project.items.getById(reward.itemid());
						packet
							<< io::write<uint32>(item ? item->displayid() : 0);
					}

					packet
						<< io::write<uint32>(quest.rewardmoney());
				}

				packet << io::write<uint32>(quest.rewardxp());
				packet << io::write<uint32>(quest.rewardspell());
				packet << io::write<uint32>(quest.rewardclassxp());
				packet << io::write<uint32>(quest.rewardemote());
				packet.Finish();
			});
	}

	void Player::SendQuestReward(uint64 questgiverGuid, const proto::QuestEntry& quest)
	{
		// Quest is completed, offer the rewards to the player
		SendPacket([questgiverGuid, quest, this](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::QuestGiverOfferReward);
				packet
					<< io::write<uint64>(questgiverGuid)
					<< io::write<uint32>(quest.id())
					<< io::write_dynamic_range<uint8>(GetLocalizedString(quest.name(), quest.name_loc(), GetLocale()))
					<< io::write_dynamic_range<uint16>(GetLocalizedString(quest.offerrewardtext(), quest.offerrewardtext_loc(), GetLocale()));

				packet
					<< io::write<uint32>(quest.rewarditemschoice_size());
				for (const auto& reward : quest.rewarditemschoice())
				{
					packet
						<< io::write<uint32>(reward.itemid())
						<< io::write<uint32>(reward.count());
					const auto* item = m_project.items.getById(reward.itemid());
					packet
						<< io::write<uint32>(item ? item->displayid() : 0);
				}

				packet
					<< io::write<uint32>(quest.rewarditems_size());
				for (const auto& reward : quest.rewarditems())
				{
					packet
						<< io::write<uint32>(reward.itemid())
						<< io::write<uint32>(reward.count());
					const auto* item = m_project.items.getById(reward.itemid());
					packet
						<< io::write<uint32>(item ? item->displayid() : 0);
				}

				packet
					<< io::write<uint32>(quest.rewardmoney());

				packet
					<< io::write<uint32>(quest.rewardxp())
					<< io::write<uint32>(quest.rewardspell())
					<< io::write<uint32>(quest.rewardclassxp())
					<< io::write<uint32>(quest.rewardemote());
				packet.Finish();
			});
	}

	void Player::SendGossipMenu(const GameCreatureS& npc, const proto::GossipMenuEntry& menu)
	{
		// Quest is completed, offer the rewards to the player
		SendPacket([&npc, &menu, this](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::GossipMenu);
				packet
					<< io::write<uint64>(npc.GetGuid())
					<< io::write<uint32>(menu.id())
					<< io::write_dynamic_range<uint16>(GetLocalizedString(menu.text(), menu.text_loc(), GetLocale()))
					<< io::write<uint8>(menu.show_quests());

				if (menu.show_quests())
				{
					SerializeQuestList(npc, packet);
				}

				uint16 actionCount = 0;
				const size_t actionCountPosition = packet.Sink().Position();
				packet << io::write<uint16>(actionCount);

				// Send actions along with the menu
				for (const auto& action : menu.options())
				{
					if (action.conditionid() != 0)
					{
						if (!m_conditionMgr.PlayerMeetsCondition(*m_character, action.conditionid()))
						{
							continue;
						}
					}

					actionCount++;
					packet
						<< io::write<uint32>(action.id())
						<< io::write<uint8>(action.action_type())
						<< io::write_dynamic_range<uint8>(GetLocalizedString(action.text(), action.text_loc(), GetLocale()));
				}

				packet.Sink().Overwrite(actionCountPosition, reinterpret_cast<const char*>(&actionCount), sizeof(uint16));
				packet.Finish();
			});
	}

	void WriteQuestMenuEntry(const proto::QuestEntry& quest, QuestgiverStatus status, const LocaleIndex locale, io::Writer& writer)
	{
		writer
			<< io::write<uint32>(quest.id())
			<< io::write<uint32>(status)
			<< io::write<int32>(quest.questlevel())
			<< io::write_dynamic_range<uint8>(GetLocalizedString(quest.name(), quest.name_loc(), locale));
	}

	void Player::SerializeQuestList(const GameCreatureS& unit, io::Writer& writer)
	{
		const size_t questCountPos = writer.Sink().Position();
		uint8 questCount = 0;
		writer << io::write<uint8>(0); // Placeholder for real quest count

		for (const auto& questId : unit.GetEntry().end_quests())
		{
			auto questStatus = m_character->GetQuestStatus(questId);
			if (questStatus == quest_status::Incomplete || questStatus == quest_status::Complete)
			{
				if (const auto* quest = m_project.quests.getById(questId))
				{
					// Class-gated quests are frozen while a non-matching class is active: don't
					// offer their progress/turn-in menu entries.
					if (!m_character->IsQuestClassAllowed(*quest))
					{
						continue;
					}

					WriteQuestMenuEntry(*quest, questStatus == quest_status::Incomplete ? questgiver_status::Incomplete : questgiver_status::Reward, GetLocale(), writer);
					questCount++;
				}
			}
		}
		for (const auto& questId : unit.GetEntry().quests())
		{
			auto questStatus = m_character->GetQuestStatus(questId);
			if (questStatus == quest_status::Available)
			{
				if (const auto* quest = m_project.quests.getById(questId))
				{
					WriteQuestMenuEntry(*quest, questgiver_status::Available, GetLocale(), writer);
					questCount++;
				}
			}
		}

		// Overwrite real quest count in menu before finish
		writer.Sink().Overwrite(questCountPos, reinterpret_cast<const char*>(&questCount), sizeof(questCount));
	}

	void Player::OnMovement(uint16 opCode, uint32 size, io::Reader& contentReader)
	{
		if (m_transit)
		{
			// Nobody knows yet where the character got to while it changed the shard.
			return;
		}

		if (!HasReceivedTimeSyncResponse())
		{
			ELOG("Failed to process movement packet: No time sync response received yet");
			return;
		}

		uint64 characterGuid;
		MovementInfo info;
		if (!(contentReader >> io::read<uint64>(characterGuid) >> info))
		{
			ELOG("Failed to read movement packet")
			return;
		}

		if (!ValidateClientPosition(info.position, opCode))
		{
			return;
		}

		SanitizeClientMovement(info, m_character->GetMovementInfo());

		const GameTime serverTimestamp = ClientToServerTime(info.timestamp);
		info.timestamp = serverTimestamp;

		// TODO: Change false to true if you want movement packets to be logged in debug builds
#if defined(_DEBUG) && false
		String movementPacketName = "UNKNOWN";
		switch (opCode)
		{
        case game::client_realm_packet::MoveStartForward: movementPacketName = "MOVE_START_FORWARD"; break;
        case game::client_realm_packet::MoveStartBackward: movementPacketName = "MOVE_START_BACKWARD"; break;
        case game::client_realm_packet::MoveStop: movementPacketName = "MOVE_STOP"; break;
        case game::client_realm_packet::MoveStartStrafeLeft: movementPacketName = "MOVE_START_STRAFE_LEFT"; break;
        case game::client_realm_packet::MoveStartStrafeRight: movementPacketName = "MOVE_START_STRAFE_RIGHT"; break;
        case game::client_realm_packet::MoveStopStrafe: movementPacketName = "MOVE_STOP_STRAFE"; break;
        case game::client_realm_packet::MoveStartTurnLeft: movementPacketName = "MOVE_START_TURN_LEFT"; break;
        case game::client_realm_packet::MoveStartTurnRight: movementPacketName = "MOVE_START_TURN_RIGHT"; break;
        case game::client_realm_packet::MoveStopTurn: movementPacketName = "MOVE_STOP_TURN"; break;
        case game::client_realm_packet::MoveHeartBeat: movementPacketName = "MOVE_HEART_BEAT"; break;
        case game::client_realm_packet::MoveSetFacing: movementPacketName = "MOVE_SET_FACING"; break;
        case game::client_realm_packet::MoveJump: movementPacketName = "MOVE_JUMP"; break;
        case game::client_realm_packet::MoveFallLand: movementPacketName = "MOVE_FALL_LAND"; break;
        case game::client_realm_packet::MoveEnded: movementPacketName = "MOVE_ENDED"; break;
        case game::client_realm_packet::MoveSplineDone: movementPacketName = "MOVE_SPLINE_DONE"; break;
		default: break;
		}

		DLOG("[MOVE] " << movementPacketName << ": Pos " << info.position << "; Rot: " << info.facing.GetValueDegrees() << "; t: " << info.timestamp << "; Flags: " << log_hex_digit(info.movementFlags));
#endif

		const MovementInfo prevMovementInfo = m_character->GetMovementInfo();
		if (characterGuid != m_character->GetGuid())
		{
			ELOG("User is trying to move a different character than himself")
			return;
		}

		// No client sends this: a server-controlled move ends with MoveEnded. It must not become a way
		// around the checks below.
		if (opCode == game::client_realm_packet::MoveSplineDone)
		{
			WLOG("Player " << m_character->GetName() << " sent an unexpected MoveSplineDone, ignoring it");
			return;
		}

		if ((prevMovementInfo.movementFlags & movement_flags::Rooted) != 0 &&
			(info.movementFlags & movement_flags::Rooted) == 0)
		{
			ELOG("Player tried to remove roots!");
			//Kick();
			return;
		}

		if ((prevMovementInfo.movementFlags & movement_flags::Rooted) != 0 &&
			!prevMovementInfo.position.IsNearlyEqual(info.position))
		{
			ELOG("Player tried to move while being rooted!");
			//Kick();
			return;
		}

		if ((info.IsStrafing() || info.IsMoving() || info.IsTurning() || info.IsPitching()) && !m_character->IsAlive())
		{
			ELOG("Player tried to move or rotate while not being alive anymore");
			return;
		}

		// Make sure that there is no timed out pending movement change (lag tolerance)
		if (m_character->HasTimedOutPendingMovementChange())
		{
			ELOG("Player probably tried to skip or delay an ack packet");
			Kick();
			return;
		}

		// Walking away ends a cutscene: its protection is for a character that stands still
		if (IsCutsceneMovementViolation(info))
		{
			EndCutscene(cutscene_end_reason::Cancelled);
		}

		// Should the character currently be moved automatically?
		if (m_character->GetMover().IsMoving())
		{
			// MoveEnded is the exception: the client reports that it finished the
			// server-controlled movement path (it may finish slightly before the server's
			// own movement timer). It is validated against the mover target below.
			if (opCode != game::client_realm_packet::MoveEnded)
			{
				// Just ignore this movement op code for now
				WLOG("Player is currently moving, ignoring move packet");
				return;
			}
		}

		// Gliding (rules in glide_rules.h): only MoveStartGlide adds the GLIDING flag and only
		// MoveStopGlide removes it, apart from landing, entering water and the end of a
		// server-controlled move, which end a glide implicitly. The flag is never valid without
		// FALLING. Decisions are made here, the glide state is applied once all checks passed.
		const GameTime glideNow = GetAsyncTimeMs();
		const GlideFlagChange glideChange = ClassifyGlideFlagChange(opCode, prevMovementInfo, info);
		if (glideChange == GlideFlagChange::Invalid)
		{
			// Within the grace period after a forced stop (refused start, teleport) honest clients
			// still send the flag until they process the ForceStopGlide: no error for those.
			if (m_glideForceStopTime != 0 && IsWithinEmptyGrace(glideNow, m_glideForceStopTime))
			{
				DLOG("Dropping a movement packet that still changes the GLIDING flag after a forced glide stop (opcode "
					<< log_hex_digit(opCode) << ", flags " << log_hex_digit(info.movementFlags) << ")");
			}
			else
			{
				ELOG("Client tried to change the GLIDING flag in a packet that may not (opcode " << log_hex_digit(opCode)
					<< ", flags " << log_hex_digit(info.movementFlags) << ", previous flags " << log_hex_digit(prevMovementInfo.movementFlags) << ")");
			}

			// A client that glides while the server does not (a refused start or a teleport it has
			// not caught up with) is told to close its glider, at most once per grace period.
			if (info.IsGliding() && !prevMovementInfo.IsGliding() &&
				(m_glideForceStopTime == 0 || !IsWithinEmptyGrace(glideNow, m_glideForceStopTime)))
			{
				ForceStopGlide("gliding flag without a glide");
			}
			return;
		}

		if (glideChange == GlideFlagChange::Start)
		{
			const bool incapacitated = !m_character->IsAlive() || m_character->IsStunned() || m_character->IsRooted();
			const GlideStartDecision decision = CanStartGlide(prevMovementInfo,
				m_character->CanUseTraversal(traversal_spells::Glider),
				m_character->GetVigor().GetCurrent(glideNow),
				incapacitated);
			if (decision != GlideStartDecision::Allowed)
			{
				// Temporary states (Vigor, stun, landing in flight) only close the glider; refusals
				// no honest client sends are violations as well.
				const bool violation = IsGlideStartRefusalViolation(decision);
				if (violation)
				{
					WLOG("[AntiCheat] Player " << m_character->GetName() << " may not start gliding (reason "
						<< static_cast<uint32>(decision) << ") at " << info.position);
				}
				else
				{
					DLOG("Refusing glide start of player " << m_character->GetName() << " (reason " << static_cast<uint32>(decision) << ")");
				}

				ForceStopGlide("glide start refused");
				if (violation)
				{
					RecordMovementViolation("refused glide start");
				}
				return;
			}
		}
		else if (info.IsGliding())
		{
			// The server ended this glide (ForceStopGlide, out of Vigor) and the client keeps
			// gliding beyond the grace period, or it glides without the server knowing of it.
			if (m_glideForceStopTime != 0 && !IsWithinEmptyGrace(glideNow, m_glideForceStopTime))
			{
				WLOG("[AntiCheat] Player " << m_character->GetName() << " keeps gliding "
					<< (glideNow - m_glideForceStopTime) << " ms after the glide was stopped");
				ForceStopGlide("still gliding after the stop");
				if (RecordMovementViolation("gliding after the glide was stopped"))
				{
					return;
				}
			}
			else if (m_glideForceStopTime == 0 && !m_character->GetVigor().IsGliding())
			{
				ForceStopGlide("gliding flag without a server-side glide");
			}
		}

		// Did the client try to sneak in a FALLING flag without sending a jump packet?
		// MoveStopSwim is allowed to add the FALLING flag: leaving water into the air (e.g. swimming
		// off the top of a waterfall) transitions directly from swimming into falling.
		if (info.IsFalling() && !prevMovementInfo.IsFalling() &&
			opCode != game::client_realm_packet::MoveJump &&
			opCode != game::client_realm_packet::MoveStopSwim)
		{
			// Allow falling to start without a jump if the player was recently spawned or
			// teleported cross-map (they may have spawned in the air)
			if (m_pendingFallStart)
			{
				m_pendingFallStart = false;
				m_fallStartHeight = info.position.y;
				m_trackingFall = true;
			}
			else
			{
				ELOG("Client tried to apply FALLING flag in non-jump packet!");
				//Kick();
				return;
			}
		}
		// Did the client try to remove a FALLING flag without sending a landing packet?
		// MoveStartSwim is allowed to remove the FALLING flag: falling into water transitions
		// directly from falling into swimming (the water breaks the fall).
		if (!info.IsFalling() && prevMovementInfo.IsFalling() &&
			opCode != game::client_realm_packet::MoveFallLand &&
			opCode != game::client_realm_packet::MoveEnded &&
			opCode != game::client_realm_packet::MoveStartSwim)
		{
			ELOG("Client tried to remove FALLING flag in non-jump packet!");
			//Kick();
			return;
		}

		if (opCode == game::client_realm_packet::MoveJump)
		{
			if (prevMovementInfo.IsFalling() || !info.IsFalling())
			{
				ELOG("Jump packet did not add FALLING movement flag or was executed while already falling");
				//Kick();
				return;
			}

			// Record the Y position at the start of the jump/fall for fall damage calculation
			m_fallStartHeight = info.position.y;
			m_trackingFall = true;
			m_pendingFallStart = false;
		}
		else if (opCode == game::client_realm_packet::MoveFallLand)
		{
			if (!prevMovementInfo.IsFalling() || info.IsFalling())
			{
				ELOG("Landing packet did not remove FALLING movement flag or was executed while not falling")
				//Kick();
				return;
			}

			// Landing with the glider open hits the ground at the glider's vertical speed: the fall
			// is measured from the height a free fall needs for that speed, so a glider opened just
			// before the ground still takes the fall damage. A glide the server already ended
			// (ForceStopGlide) falls from where the glider closed: m_glideForceStopTime is only
			// cleared by ApplyGlideState, which runs after this block.
			// The model runs on the server clock: a client cannot shorten its fall by claiming a
			// longer glide in its packet timestamps.
			if (prevMovementInfo.IsGliding() && m_glideForceStopTime == 0)
			{
				m_glideFallModel.Advance(GetAsyncTimeMs(), GetUpdraftStrength(m_worldInstance->GetUpdrafts(), info.position), m_character->GetVigor().GetSettings());
				m_fallStartHeight = m_glideFallModel.GetVirtualFallStartY(info.position.y);
				m_trackingFall = true;

				// The glide ends with this landing: the fall damage below must not count as damage
				// taken while gliding (which would send a ForceStopGlide to a client on the ground).
				if (m_character->GetVigor().IsGliding())
				{
					m_character->SetVigorGliding(false, false);
				}
			}

			// Calculate and apply fall damage on landing
			if (m_trackingFall && m_character->IsAlive() && !m_landsSafely)
			{
				// Percentage of max HP, scaling linearly from 0% at minHeight to 100% at lethalHeight
				const float damagePct = ComputeFallDamagePercent(m_fallStartHeight, info.position.y, m_fallDamageMinHeight, m_fallDamageLethalHeight);

				const uint32 maxHealth = m_character->GetMaxHealth();
				const uint32 fallDamage = static_cast<uint32>(static_cast<float>(maxHealth) * damagePct);
				if (fallDamage > 0)
				{
					// Apply fall damage as physical damage with no instigator
					const uint32 actualDamage = m_character->Damage(fallDamage, static_cast<uint32>(DamageSchool::Physical), nullptr, damage_type::Environmental);

					// Send environmental damage log to the client
					m_character->EnvironmentalDamageLog(m_character->GetGuid(), actualDamage, environmental_damage_type::Fall);
				}
			}

			m_trackingFall = false;
			m_landsSafely = false;

			// Airborne heartbeats (falls, glides at glideForwardSpeed) move the speed-check baseline
			// without being checked: reset it so the first grounded packet after the landing is not
			// measured against the last airborne position at the run speed limit.
			m_lastPositionPacketTimestamp = 0;
		}

		// Clear the pending fall start flag if the player is on the ground
		// (they landed normally or were never in the air after spawn/teleport)
		if (!info.IsFalling() && m_pendingFallStart)
		{
			m_pendingFallStart = false;
		}

		// Swimming flag tamper checks (mirrors the FALLING-flag checks above): the Swimming flag may
		// only be added by a MoveStartSwim packet and only removed by a MoveStopSwim packet.
		if (info.IsSwimming() && !prevMovementInfo.IsSwimming() && opCode != game::client_realm_packet::MoveStartSwim)
		{
			ELOG("Client tried to apply SWIMMING flag in a non-startswim packet!");
			return;
		}
		if (!info.IsSwimming() && prevMovementInfo.IsSwimming() &&
			opCode != game::client_realm_packet::MoveStopSwim && opCode != game::client_realm_packet::MoveEnded)
		{
			ELOG("Client tried to remove SWIMMING flag in a non-stopswim packet!");
			return;
		}

		if (opCode == game::client_realm_packet::MoveStartSwim)
		{
			if (prevMovementInfo.IsSwimming() || !info.IsSwimming())
			{
				ELOG("Start swim packet did not add the SWIMMING flag or player was already swimming");
				return;
			}

			// Entering the water breaks any ongoing fall (no fall damage from landing in water).
			m_trackingFall = false;
			m_pendingFallStart = false;

			// Authoritative water check: the player must be in water deep enough to swim. The depth
			// threshold mirrors the client's SWIM_START_DEPTH, with tolerance for surface jitter.
			// Only enforced when the server actually has water data for this map; otherwise we trust
			// the client (graceful degradation instead of rejecting all swimming).
			constexpr float swimStartDepth = 1.2f;
			constexpr float depthTolerance = 0.5f;

			MapData* mapData = m_worldInstance->GetMapData();
			if (mapData && mapData->IsWaterDataAvailable())
			{
				float surfaceY = 0.0f;
				const bool hasWater = mapData->GetWaterSurface(info.position, surfaceY);
				if (!hasWater || (surfaceY - info.position.y) < (swimStartDepth - depthTolerance))
				{
					ELOG("[AntiCheat] Player " << m_character->GetName()
						<< " tried to start swimming outside of deep water at " << info.position);
					m_antiCheatTracker.RecordViolation(GetAsyncTimeMs());
					if (m_antiCheatTracker.ShouldKick(GetAsyncTimeMs()))
					{
						Kick();
					}
					return;
				}
			}
		}
		else if (opCode == game::client_realm_packet::MoveStopSwim)
		{
			if (!prevMovementInfo.IsSwimming() || info.IsSwimming())
			{
				ELOG("Stop swim packet did not remove the SWIMMING flag or player was not swimming");
				return;
			}

			// Leaving the water directly into the air (waterfall): begin fall tracking so that the
			// eventual landing applies fall damage from this point.
			if (info.IsFalling())
			{
				m_fallStartHeight = info.position.y;
				m_trackingFall = true;
				m_pendingFallStart = false;
			}
		}
		else if (info.IsSwimming())
		{
			// Reinforcement check on regular movement packets: a swimming player must stay over
			// water (leaving the water sends MoveStopSwim first). A hard miss is treated as a
			// violation; the anti-cheat tracker only kicks once a threshold is exceeded so a single
			// shoreline-edge race cannot cause a false kick. Only enforced when water data exists.
			float surfaceY = 0.0f;
			MapData* mapData = m_worldInstance->GetMapData();
			if (mapData && mapData->IsWaterDataAvailable() && !mapData->GetWaterSurface(info.position, surfaceY))
			{
				WLOG("[AntiCheat] Player " << m_character->GetName()
					<< " is flagged swimming but is not over water at " << info.position);
				m_antiCheatTracker.RecordViolation(GetAsyncTimeMs());
				if (m_antiCheatTracker.ShouldKick(GetAsyncTimeMs()))
				{
					Kick();
				}
				return;
			}
		}

		// WalkMode flag tamper checks: the WalkMode flag may only be added by MoveStartWalk and
		// only removed by MoveStopWalk.
		const bool prevWalking = (prevMovementInfo.movementFlags & movement_flags::WalkMode) != 0;
		const bool nowWalking  = (info.movementFlags & movement_flags::WalkMode) != 0;
		if (nowWalking && !prevWalking && opCode != game::client_realm_packet::MoveStartWalk)
		{
			ELOG("Client tried to apply WALKMODE flag in a non-startwalk packet!");
			return;
		}
		if (!nowWalking && prevWalking && opCode != game::client_realm_packet::MoveStopWalk)
		{
			ELOG("Client tried to remove WALKMODE flag in a non-stopwalk packet!");
			return;
		}
		if (opCode == game::client_realm_packet::MoveStartWalk && (!nowWalking || prevWalking))
		{
			ELOG("MoveStartWalk did not add the WALKMODE flag or player was already walking");
			return;
		}
		if (opCode == game::client_realm_packet::MoveStopWalk && (nowWalking || !prevWalking))
		{
			ELOG("MoveStopWalk did not remove the WALKMODE flag or player was already running");
			return;
		}

		// Starting to move, jumping or entering water while seated/sleeping stands the character
		// up (movement is client-authoritative, so the movement packet is the authoritative signal).
		if (m_character->IsAlive() && m_character->GetStandState() != unit_stand_state::Stand)
		{
			switch (opCode)
			{
			case game::client_realm_packet::MoveStartForward:
			case game::client_realm_packet::MoveStartBackward:
			case game::client_realm_packet::MoveStartStrafeLeft:
			case game::client_realm_packet::MoveStartStrafeRight:
			case game::client_realm_packet::MoveJump:
			case game::client_realm_packet::MoveStartSwim:
				m_character->SetStandState(unit_stand_state::Stand);
				break;
			default:
				break;
			}
		}

		VisibilityTile &tile = m_worldInstance->GetGrid().RequireTile(GetTileIndex());
		const bool endsServerMove = m_character->GetMover().IsMoving();

		// Translate client-side movement op codes into server side movement op codes for the receiving clients
		switch(opCode)
		{
		case game::client_realm_packet::MoveStartForward: opCode = game::realm_client_packet::MoveStartForward; break;
		case game::client_realm_packet::MoveStartBackward: opCode = game::realm_client_packet::MoveStartBackward; break;
		case game::client_realm_packet::MoveStop: opCode = game::realm_client_packet::MoveStop; break;
		case game::client_realm_packet::MoveStartStrafeLeft: opCode = game::realm_client_packet::MoveStartStrafeLeft; break;
		case game::client_realm_packet::MoveStartStrafeRight: opCode = game::realm_client_packet::MoveStartStrafeRight; break;
		case game::client_realm_packet::MoveStopStrafe: opCode = game::realm_client_packet::MoveStopStrafe; break;
		case game::client_realm_packet::MoveStartTurnLeft: opCode = game::realm_client_packet::MoveStartTurnLeft; break;
		case game::client_realm_packet::MoveStartTurnRight: opCode = game::realm_client_packet::MoveStartTurnRight; break;
		case game::client_realm_packet::MoveStopTurn: opCode = game::realm_client_packet::MoveStopTurn; break;
		case game::client_realm_packet::MoveHeartBeat: opCode = game::realm_client_packet::MoveHeartBeat; break;
		case game::client_realm_packet::MoveSetFacing: opCode = game::realm_client_packet::MoveSetFacing; break;
		case game::client_realm_packet::MoveJump: opCode = game::realm_client_packet::MoveJump; break;
		case game::client_realm_packet::MoveFallLand: opCode = game::realm_client_packet::MoveFallLand; break;
		case game::client_realm_packet::MoveStartSwim: opCode = game::realm_client_packet::MoveStartSwim; break;
		case game::client_realm_packet::MoveStopSwim: opCode = game::realm_client_packet::MoveStopSwim; break;
		case game::client_realm_packet::MoveStartGlide: opCode = game::realm_client_packet::MoveStartGlide; break;
		case game::client_realm_packet::MoveStopGlide: opCode = game::realm_client_packet::MoveStopGlide; break;
		case game::client_realm_packet::MoveStartWalk: opCode = game::realm_client_packet::MoveStartWalk; break;
		case game::client_realm_packet::MoveStopWalk: opCode = game::realm_client_packet::MoveStopWalk; break;
		case game::client_realm_packet::MoveEnded: opCode = game::realm_client_packet::MoveEnded; break;
		case game::client_realm_packet::MoveSplineDone: opCode = game::realm_client_packet::MoveSplineDone; break;
		default:
			WLOG("Received unknown movement packet " << log_hex_digit(opCode) << ", ensure that it is handled");
		}

		if (opCode == game::realm_client_packet::MoveEnded)
		{
			// Height diff of 3.1 is to be expected as difference between nav mesh and real ground due to nav mesh simplification so we will tolerate it here
			const Vector3 target = m_character->GetMover().GetTarget();
			if (std::abs(target.x - info.position.x) > FLT_EPSILON || std::abs(target.z - info.position.z) > FLT_EPSILON || std::abs(target.y - info.position.y) > 3.1f)
			{
				ELOG("Player ended movement but target position was different from expected location: Received " << info.position << ", expected " << m_character->GetMover().GetTarget());
				return;
			}

			// The client reached the movement destination, potentially slightly before the
			// server's own movement timer: hand movement control back to the client now.
			if (m_character->GetMover().IsMoving())
			{
				m_character->GetMover().StopMovement();
			}

			// The automated movement possibly ran at a custom (higher) speed: reset the
			// speed-check baseline so the first regular packet after it isn't compared
			// against a stale pre-movement position.
			m_lastPositionPacketTimestamp = 0;
		}
		else if (!prevMovementInfo.IsChangingPosition() && opCode != game::realm_client_packet::MoveSplineDone)
		{
			// Position coherence check: when movement starts (player was stationary),
			// the client must send the position from its last stop/lock — which should
			// match the server's known position exactly (modulo floating-point physics).
			//
			// Tolerance rationale:
			//   0.5f covers legitimate client-side physics jitter (gravity settling,
			//   collision resolution rounding). Previously 1.0f was required because
			//   SetFacing was suppressing heartbeats, so the server's last-known position
			//   could be a full heartbeat interval (500ms) stale. That bug is now fixed.
			//
			// If this log fires frequently for legitimate movement, widen the tolerance
			// slightly. Do NOT widen past ~0.75f without investigating the root cause.
			const float positionTolerance = 0.5f;
			const float drift = (info.position - m_character->GetPosition()).GetLength();
            if (!info.position.IsNearlyEqual(m_character->GetPosition(), positionTolerance))
            {
                WLOG("[AntiCheat] Position drift on movement start: server=" << m_character->GetPosition()
                    << " client=" << info.position << " dist=" << drift
                    << " opcode=" << log_hex_digit(opCode));
				if (!m_character->HasPendingMovementChange()) {
                    m_antiCheatTracker.RecordViolation(GetAsyncTimeMs());
                    if (m_antiCheatTracker.ShouldKick(GetAsyncTimeMs())) {
                        ELOG("[AntiCheat] Kicking player " << m_character->GetName()
                            << " (GUID " << m_character->GetGuid() << "): excessive position drift");
                        Kick();
                    }
                }
            }
		}

		if (opCode == game::realm_client_packet::MoveStartForward)
		{
			if (prevMovementInfo.movementFlags & movement_flags::Forward)
			{
				ELOG("User starts moving forward but was already moving forward")
				return;
			}
		}
		else if (opCode == game::realm_client_packet::MoveStartBackward)
		{
			if (prevMovementInfo.movementFlags & movement_flags::Backward)
			{
				ELOG("User starts moving backward but was already moving backward")
				return;
			}
		}
		else if (opCode == game::realm_client_packet::MoveStop)
		{
			if ((prevMovementInfo.movementFlags & movement_flags::Moving) == 0)
			{
				ELOG("User stops movement but was not moving")
				return;
			}
		}

		// Speed hack check: validate that the distance covered since the last known
		// position is consistent with the player's allowed speed.
		// Uses m_lastPositionPacketTimestamp / m_lastPositionPacketPos rather than
		// prevMovementInfo.timestamp so that facing-only packets (MoveSetFacing,
		// MoveStopTurn) don't reset the elapsed-time baseline to near-zero, which
		// was causing false positive violations with implied speeds of 3000+ m/s.
		const bool isPositionPacket =
		    opCode == game::realm_client_packet::MoveHeartBeat ||
		    opCode == game::realm_client_packet::MoveStop ||
		    opCode == game::realm_client_packet::MoveStopStrafe ||
		    opCode == game::realm_client_packet::MoveStartForward ||
		    opCode == game::realm_client_packet::MoveStartBackward ||
		    opCode == game::realm_client_packet::MoveStartStrafeLeft ||
		    opCode == game::realm_client_packet::MoveStartStrafeRight;

		if (isPositionPacket && !info.IsFalling() && m_lastPositionPacketTimestamp > 0)
		{
			const float dist = (info.position - m_lastPositionPacketPos).GetLength();
			if (dist > 0.0f && info.timestamp > m_lastPositionPacketTimestamp)
			{
				const float elapsed = static_cast<float>(info.timestamp - m_lastPositionPacketTimestamp) / 1000.0f;
				// 35% tolerance for latency jitter, frame-rate variation, physics rounding.
				MoveSpeeds speeds;
				speeds.run = m_character->GetSpeed(movement_type::Run);
				speeds.backwards = m_character->GetSpeed(movement_type::Backwards);
				speeds.swim = m_character->GetSpeed(movement_type::Swim);
				speeds.swimBackwards = m_character->GetSpeed(movement_type::SwimBackwards);
				const float baseSpeed = GetFastestMoveSpeed(m_lastPositionPacketFlags, info.movementFlags, speeds);
				const float maxSpeed = baseSpeed * 1.35f;
				const float impliedSpeed = dist / elapsed;

				if (impliedSpeed > maxSpeed)
				{
					WLOG("[AntiCheat] Speed violation: implied=" << impliedSpeed
					    << " max=" << maxSpeed
					    << " dist=" << dist
					    << " elapsed=" << elapsed
					    << "s opcode=" << log_hex_digit(opCode)
					    << " flags=" << log_hex_digit(info.movementFlags)
					    << " prevFlags=" << log_hex_digit(m_lastPositionPacketFlags)
					    << " pos=(" << info.position.x << "," << info.position.y << "," << info.position.z << ")"
					    << " prevPos=(" << m_lastPositionPacketPos.x << "," << m_lastPositionPacketPos.y << "," << m_lastPositionPacketPos.z << ")");
					if (!m_character->HasPendingMovementChange()) {
                        m_antiCheatTracker.RecordViolation(GetAsyncTimeMs());
                        if (m_antiCheatTracker.ShouldKick(GetAsyncTimeMs())) {
                            ELOG("[AntiCheat] Kicking player " << m_character->GetName()
                                << " (GUID " << m_character->GetGuid() << "): excessive speed hack");
                            Kick();
                        }
                    }
				}
			}
		}

		// Update position baseline for the next speed check
		if (isPositionPacket)
		{
			m_lastPositionPacketTimestamp = info.timestamp;
			m_lastPositionPacketPos = info.position;
			m_lastPositionPacketFlags = info.movementFlags;
		}

		// Moving out of the loot pose closes the window: the client kneels for as long as the
		// Looting flag is set, so a character that walks away while it is still set would slide
		// across the floor mid-kneel. Tested on the movement flags rather than the op code so a
		// heartbeat or a fall cancels it too; turning in place deliberately does not, since the
		// character stays planted and a mouse-look must not cost anyone their loot.
		if (m_loot && info.IsChangingPosition())
		{
			CloseLootDialog();
		}

		if (!ApplyGlideState(glideChange, prevMovementInfo, info))
		{
			return;
		}

		// The end of a server-controlled move was compared with its target above. The character may be a
		// little behind its client there, at the speed of the move.
		if (!endsServerMove)
		{
			CheckTravelledDistance(prevMovementInfo, info);
		}

		m_character->ApplyMovementInfo(info);
		BroadcastMovement(opCode, info, tile.GetPosition());
	}

	void Player::BroadcastMovement(const uint16 opCode, const MovementInfo& info, const TileIndex2D& moverTile)
	{
		const uint64 characterGuid = m_character->GetGuid();
		ForEachTileInSight(
			m_worldInstance->GetGrid(),
			moverTile,
			[characterGuid, opCode, info, moverTile](VisibilityTile &tile)
		{
			MovementInfo copy = info;

			for (const auto& watcher : tile.GetWatchers())
			{
				if (watcher->GetGameUnit().GetGuid() == characterGuid)
				{
					continue;
				}

				// A client with a second point of view is subscribed twice: tell it once
				if (!watcher->AcceptsBroadcastFrom(moverTile))
				{
					continue;
				}

				// Watcher not synched yet, skip it
				if (!watcher->HasReceivedTimeSyncResponse())
				{
					continue;
				}

				// Never leak movement of units the watcher's client currently can't see (stealth)
				if (watcher->IsObjectHiddenForClient(characterGuid))
				{
					continue;
				}

				// The tiles in sight are those of the position before this move. A move that changed
				// tiles has just despawned the unit for watchers it left behind, and an invisible unit
				// was never spawned to anyone: their clients do not know it and only warn about the
				// packet. Watchers that newly see it got its current position in the spawn instead.
				if (!watcher->IsObjectKnown(characterGuid))
				{
					continue;
				}

				// Info is a copy here so we can modify it per watcher without any issues
				copy.timestamp = watcher->ServerToClientTime(info.timestamp);

				std::vector<char> buffer;
				io::VectorSink sink{ buffer };
				game::OutgoingPacket movementPacket{ sink };
				movementPacket.Start(opCode);
				movementPacket << io::write<uint64>(characterGuid) << copy;
				movementPacket.Finish();

				watcher->SendPacket(movementPacket, buffer);
			}
		});
	}

	void Player::OnShardArrival(uint16 opCode, uint32 size, io::Reader& contentReader)
	{
		if (!m_transit)
		{
			WLOG("Player " << m_character->GetName() << " reports an arrival, but did not change the shard");
			return;
		}

		MovementInfo info;
		if (!(contentReader >> info))
		{
			ELOG("Failed to read ShardArrival packet");
			return;
		}

		if (!ValidateClientPosition(info.position, opCode))
		{
			return;
		}

		const MovementInfo handedOver = m_transit->movement;
		m_transit.reset();

		const MovementInfo current = m_character->GetMovementInfo();
		if (!m_character->IsAlive() || m_character->GetMover().IsMoving() || !current.position.IsNearlyEqual(handedOver.position))
		{
			// It died or was moved here before the client could know. The client learns that next.
			return;
		}

		// Only this node decides on these. A glider closes with the change.
		constexpr uint32 serverFlags = movement_flags::Rooted | movement_flags::PendingRoot | movement_flags::Gliding |
			movement_flags::CanFly | movement_flags::Flying | movement_flags::Levitating | movement_flags::WaterWalking | movement_flags::SlowFall;
		info.movementFlags = (info.movementFlags & ~serverFlags) | (current.movementFlags & serverFlags);
		info.timestamp = GetAsyncTimeMs();

		const float speed = std::max(m_character->GetSpeed(movement_type::Run), m_character->GetSpeed(movement_type::Swim));
		bool isPlausible = IsArrivalPlausible(handedOver.position, info.position, speed, info.timestamp - m_arrivalTime, info.IsFalling());
		if ((current.movementFlags & movement_flags::Rooted) != 0 && !info.position.IsNearlyEqual(handedOver.position))
		{
			isPlausible = false;
		}
		if (MapData* mapData = m_worldInstance->GetMapData(); info.IsSwimming() && mapData && mapData->IsWaterDataAvailable())
		{
			float surfaceY = 0.0f;
			isPlausible = isPlausible && mapData->GetWaterSurface(info.position, surfaceY);
		}

		if (!isPlausible)
		{
			WLOG("Player " << m_character->GetName() << " cannot have got from " << handedOver.position << " to " << info.position
				<< " while changing the shard, setting it back");
			m_pendingFallStart = true;
			m_character->TeleportOnMap(handedOver.position, handedOver.facing);
			return;
		}

		if (info.IsFalling())
		{
			// It stepped off an edge or jumped on the way, no higher than this as far as anybody knows.
			m_fallStartHeight = std::max(handedOver.position.y, info.position.y);
			m_trackingFall = true;
			m_pendingFallStart = false;
		}

		if (info.IsChangingPosition() && m_character->GetStandState() != unit_stand_state::Stand)
		{
			m_character->SetStandState(unit_stand_state::Stand);
		}

		const TileIndex2D tileIndex = GetTileIndex();
		m_character->ApplyMovementInfo(info);
		BroadcastMovement(game::realm_client_packet::MoveHeartBeat, info, tileIndex);
	}

	void Player::StandUpForCast(const proto::SpellEntry& spell)
	{
		if (!m_character->IsAlive())
		{
			return;
		}

		// attributes(1) is optional in the data, unlike attributes(0).
		const uint32 attributesB = spell.attributes_size() >= 2 ? spell.attributes(1) : 0;

		// A spell that seats the caster is handled by SeatCasterForCast once the cast actually
		// succeeds - it must never stand the caster up here.
		if ((attributesB & spell_attributes_b::SitsCaster) != 0)
		{
			return;
		}

		// A spell explicitly castable while seated leaves the caster where they are. Without
		// this check every cast stood the caster up, which made the attribute a no-op.
		if ((spell.attributes(0) & spell_attributes::CastableWhileSitting) != 0)
		{
			return;
		}

		if (m_character->GetStandState() != unit_stand_state::Stand)
		{
			m_character->SetStandState(unit_stand_state::Stand);
		}
	}

	void Player::SeatCasterForCast(const proto::SpellEntry& spell)
	{
		if (!m_character->IsAlive())
		{
			return;
		}

		// attributes(1) is optional in the data, unlike attributes(0).
		const uint32 attributesB = spell.attributes_size() >= 2 ? spell.attributes(1) : 0;

		if ((attributesB & spell_attributes_b::SitsCaster) == 0)
		{
			return;
		}

		if (!m_character->IsSitting())
		{
			m_character->SetStandState(unit_stand_state::Sit);
		}
	}

	void Player::OnSpellCast(uint16 opCode, uint32 size, io::Reader& contentReader)
	{
		// Read spell cast packet
		uint32 spellId;
		SpellTargetMap targetMap;

		if (!(contentReader >> io::read<uint32>(spellId) >> targetMap))
		{
			WLOG("Could not read packet data");
			return;
		}

		// Look for the spell
		const auto* spell = m_project.spells.getById(spellId);
		if (!spell)
		{
			ELOG("Tried to cast unknown spell " << spellId);
			return;
		}

		if (spell->attributes(0) & spell_attributes::Passive)
		{
			ELOG("Tried to cast passive spell " << spellId);
			return;
		}

		// The client hides its action bar during a cutscene; a cast that arrives anyway is dropped
		if (IsInCutscene())
		{
			return;
		}

		if (!CheckClientSpellTargets(targetMap))
		{
			SendPacket([spellId, casterId = m_character->GetGuid()](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::SpellFailure);
				packet
					<< io::write_packed_guid(casterId)
					<< io::write<uint32>(spellId)
					<< io::write<GameTime>(GetAsyncTimeMs())
					<< io::write<uint8>(spell_cast_result::FailedBadTargets);
				packet.Finish();
			});
			return;
		}

		// Get the cast time of this spell
		int64 castTime = spell->casttime();
		const uint64 casterId = m_character->GetGuid();

		// Casting a spell normally stands the character up - unless the spell seats them, or
		// may be cast while seated. This must happen before the cast regardless of outcome.
		StandUpForCast(*spell);

		// Spell cast logic
		auto result = m_character->CastSpell(targetMap, *spell, castTime);
		if (result != spell_cast_result::CastOkay)
		{
			SendPacket([&result, spellId, casterId](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::SpellFailure);
				packet
					<< io::write_packed_guid(casterId)
					<< io::write<uint32>(spellId)
					<< io::write<GameTime>(GetAsyncTimeMs())
					<< io::write<uint8>(result);
				packet.Finish();
			});
		}
		else
		{
			// Only a spell that actually cast may seat the caster. A rejected cast (out of
			// range, silenced, in combat, on cooldown, ...) must not leave the character seated
			// for no reason - e.g. Drink is NotInCombat, and a caster left seated by a refused
			// cast would carry +100% crit-taken into the very fight that refused it.
			SeatCasterForCast(*spell);
		}
	}

	bool Player::CheckClientSpellTargets(SpellTargetMap& targets) const
	{
		targets.KeepObjectTargetsOnly();

		// The guids come from the client. It can only aim at what it was sent and still sees: otherwise a
		// spell reaches units out of its range or hits somebody in stealth.
		if (const uint64 unitGuid = targets.GetUnitTarget(); unitGuid != 0 && unitGuid != m_character->GetGuid())
		{
			if (!m_worldInstance || !IsObjectKnown(unitGuid) || IsObjectHiddenForClient(unitGuid) || !m_worldInstance->FindByGuid<GameUnitS>(unitGuid))
			{
				return false;
			}
		}

		const uint64 objectGuid = targets.GetGOTarget();
		return objectGuid == 0 || IsObjectKnown(objectGuid);
	}

	void Player::OnCancelCast(uint16 opCode, uint32 size, io::Reader& contentReader)
	{
		m_character->CancelCast(spell_interrupt_flags::Any, 0);
	}

	void Player::OnCancelAura(uint16 opCode, uint32 size, io::Reader& contentReader)
	{
		uint32 spellId;
		if (!(contentReader >> io::read<uint32>(spellId)))
		{
			ELOG("Failed to read spell ID for cancel aura");
			return;
		}

		// Check if known spell
		const auto* spell = m_project.spells.getById(spellId);
		if (!spell)
		{
			ELOG("Unknown spell " << spellId << " - can not cancel aura!");
			Kick();
			return;
		}

		if (spell->attributes(0) & spell_attributes::Negative)
		{
			WLOG("Tried to cancel negative aura " << spellId);
			return;
		}
		if (spell->attributes(0) & spell_attributes::Passive)
		{
			WLOG("Tried to cancel passive aura " << spellId);
			return;
		}

		// Try to remove the aura - this will check if it exists, is self-cast, and is positive
		m_character->RemoveAuraBySpellId(spellId, m_character->GetGuid());
	}

	void Player::OnAttackSwing(uint16 opCode, uint32 size, io::Reader& contentReader)
	{
		uint64 victimGuid;
		GameTime clientTimestamp;
		if (!(contentReader >> io::read_packed_guid(victimGuid) >> io::read<GameTime>(clientTimestamp)))
		{
			ELOG("Failed to read victim guid and client timestamp for attack swing");
			return;
		}

		// Cant attack ourself, and nobody while watching a cutscene
		if (victimGuid == m_character->GetGuid() || IsInCutscene())
		{
			return;
		}

		if (!m_broadcastBudget.Spend(GetAsyncTimeMs()))
		{
			return;
		}

		GameObjectS* targetObject = m_worldInstance->FindObjectByGuid(victimGuid);
		if (!targetObject)
		{
			ELOG("Failed to find target object with guid " << log_hex_digit(victimGuid));
			return;
		}

		if (targetObject->GetTypeId() != ObjectTypeId::Unit && targetObject->GetTypeId() != ObjectTypeId::Player)
		{
			ELOG("Target object with guid " << log_hex_digit(victimGuid) << " is not a unit and thus not attackable");
			return;
		}

		m_character->StartAttack(std::static_pointer_cast<GameUnitS>(targetObject->shared_from_this()));
	}

	void Player::OnAttackStop(uint16 opCode, uint32 size, io::Reader& contentReader)
	{
		GameTime clientTimestamp;
		if (!(contentReader >> io::read<GameTime>(clientTimestamp)))
		{
			ELOG("Failed to read client timestamp for attack stop");
			return;
		}

		// StopAttack broadcasts to every subscriber in sight, so only run it when there is
		// something to stop, the way StartAttack drops a repeated request before broadcasting.
		// This is not a rate limit -- a client alternating swing and stop still gets two
		// broadcasts per round trip -- it just keeps a repeated stop from being one.
		//
		// This drops a request the server has nothing to do with, and that is not hypothetical:
		// a swing at a corpse makes the server report TargetDead and stop by itself, and the
		// client answers that error by sending a stop of its own. Without this the redundant
		// request would put a second AttackStop in front of everyone in sight, every time.
		//
		// Both halves of the state are checked, not just the victim: the Attacking flag is the
		// replicated half, the one the client mirrors as IsWeaponDrawn(), so "is the server
		// attacking" is only answered by looking at both. They are kept in step -- every path
		// that clears the victim goes through StopAttack, pinned by the [attack_state] cases in
		// src/tests/game_server_tests/auto_attack_swing_timer_test.cpp -- so the flag half is
		// belt and braces. The victim half is not.
		//
		// The check belongs here rather than inside GameUnitS::StopAttack: StartAttack calls
		// StopAttack to reject a friendly target, with neither victim nor flag set, and needs
		// the broadcast to go out as the NACK for the client's optimistically set victim.
		if (!m_character->IsAttacking() &&
			(m_character->Get<uint32>(object_fields::Flags) & unit_flags::Attacking) == 0)
		{
			return;
		}

		m_character->StopAttack();
	}

	void Player::OnReviveRequest(uint16 opCode, uint32 size, io::Reader& contentReader)
	{
		// Check if player is actually dead
		if (m_character->IsAlive())
		{
			ELOG("Player tried to revive while being alive");
			return;
		}

		// Releasing the body discards any pending revive offer from another player.
		ClearPendingRevive();

		ReviveAt(m_character->GetBindMap(), m_character->GetBindPosition(), m_character->GetBindFacing(), [this]()
			{
				m_character->Set<uint32>(object_fields::Health, m_character->Get<uint32>(object_fields::MaxHealth) / 2);
				if (m_character->Get<uint32>(object_fields::MaxMana) > 1)
				{
					m_character->Set<uint32>(object_fields::Mana, m_character->Get<uint32>(object_fields::MaxMana) / 2);
				}
			});
	}

	void Player::ReviveAt(const uint32 mapId, const Vector3& position, const Radian& facing, std::function<void()> setHealth)
	{
		const auto revive = [this, setHealth = std::move(setHealth)]()
			{
				if (!m_character->IsAlive())
				{
					setHealth();
					m_character->StartRegeneration();
					m_character->OnResurrected();
				}
			};

		if (mapId != m_worldInstance->GetMapId())
		{
			// Alive in the middle of whatever killed it, it would only die again if there is no place for it.
			BeginMapTransfer(mapId, position, facing, false, revive);
			return;
		}

		revive();
		m_character->Teleport(mapId, position, facing);
	}

	void Player::OnReviveOffer(uint64 casterGuid, uint32 spellId, uint32 reviveHealth, uint32 mapId, const Vector3& position, const Radian& facing)
	{
		// Should never happen (the caster's spell validation rejects living targets), but never trust input.
		if (!m_character || m_character->IsAlive())
		{
			return;
		}

		// A new offer simply overrides any previous pending one.
		m_pendingReviveCaster = casterGuid;
		m_pendingReviveSpellId = spellId;
		m_pendingReviveHealth = reviveHealth;
		m_pendingReviveMap = mapId;
		m_pendingRevivePosition = position;
		m_pendingReviveFacing = facing;
		m_hasPendingRevive = true;

		// (Re)start the expiry timer.
		m_pendingReviveTimeout.SetEnd(GetAsyncTimeMs() + constants::OneSecond * 60);

		// Prompt the client to accept or decline the revival.
		SendPacket([casterGuid, spellId](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::ReviveRequest);
				packet
					<< io::write_packed_guid(casterGuid)
					<< io::write<uint32>(spellId);
				packet.Finish();
			});
	}

	void Player::OnReviveResponse(uint16 opCode, uint32 size, io::Reader& contentReader)
	{
		uint8 accept = 0;
		if (!(contentReader >> io::read<uint8>(accept)))
		{
			ELOG("Failed to read ReviveResponse packet!");
			return;
		}

		// No offer pending (it may have expired or been cancelled): ignore.
		if (!m_hasPendingRevive)
		{
			return;
		}

		// Snapshot and clear the pending state before acting on it.
		const uint32 reviveHealth = m_pendingReviveHealth;
		const uint32 reviveMap = m_pendingReviveMap;
		const Vector3 revivePosition = m_pendingRevivePosition;
		const Radian reviveFacing = m_pendingReviveFacing;
		ClearPendingRevive();

		// Declined, or the player somehow became alive again in the meantime: do nothing.
		if (accept == 0 || !m_character || m_character->IsAlive())
		{
			return;
		}

		// Bring the player back to life at the location the revive spell was cast.
		ReviveAt(reviveMap, revivePosition, reviveFacing, [this, reviveHealth]()
			{
				m_character->Set<uint32>(object_fields::Health, std::min(reviveHealth, m_character->Get<uint32>(object_fields::MaxHealth)));
			});
	}

	void Player::ClearPendingRevive()
	{
		m_hasPendingRevive = false;
		m_pendingReviveCaster = 0;
		m_pendingReviveSpellId = 0;
		m_pendingReviveHealth = 0;
		m_pendingReviveMap = 0;
		m_pendingReviveTimeout.Cancel();
	}

	void Player::OnRandomRoll(uint16 opCode, uint32 size, io::Reader& contentReader)
	{
		int32 min, max;
		if (!(contentReader >> io::read<int32>(min) >> io::read<int32>(max)))
		{
			ELOG("Failed to read RandomRoll packet!");
			return;
		}

		if (!m_broadcastBudget.Spend(GetAsyncTimeMs()))
		{
			return;
		}

		// Ensure its correctly ordered
		const int32 tmp = min;
		min = std::min(min, max);
		max = std::max(tmp, max);

		// Roll
		std::uniform_int_distribution distribution(min, max);
		const int32 roll = min == max ? min : distribution(randomGenerator);

		std::vector<char> buffer;
		io::VectorSink sink{ buffer };
		game::OutgoingPacket packet{ sink };
		packet.Start(game::realm_client_packet::RandomRollResult);
		packet
			<< io::write<uint64>(m_character->GetGuid())
			<< io::write<int32>(min)
			<< io::write<int32>(max)
			<< io::write<int32>(roll);
		packet.Finish();

		// Send result to all nearby units including the player
		TileIndex2D center;
		m_character->GetTileIndex(center);
		ForEachSubscriberInSight(m_character->GetWorldInstance()->GetGrid(),
			center, [&packet, &buffer](TileSubscriber& subscriber)
			{
				subscriber.SendPacket(packet, buffer, true);
			});
	}

	/// Gets the kind of change that a control effect acknowledgement belongs to, or Invalid for any other packet.
	static MovementChangeType GetControlChangeOfAck(const uint16 opCode)
	{
		switch (opCode)
		{
		case game::client_realm_packet::MoveRootAck:		return MovementChangeType::Root;
		case game::client_realm_packet::MoveStunAck:		return MovementChangeType::Stun;
		case game::client_realm_packet::MoveSleepAck:		return MovementChangeType::Sleep;
		case game::client_realm_packet::MoveFearAck:		return MovementChangeType::Fear;
		case game::client_realm_packet::MoveDisorientAck:	return MovementChangeType::Disorient;
		default:											return MovementChangeType::Invalid;
		}
	}

	bool ValidateSpeedAck(const PendingMovementChange& change, float receivedSpeed, MovementType& outMoveTypeSent)
	{
		switch (change.changeType)
		{
		case MovementChangeType::SpeedChangeWalk:				outMoveTypeSent = movement_type::Walk; break;
		case MovementChangeType::SpeedChangeRun:				outMoveTypeSent = movement_type::Run; break;
		case MovementChangeType::SpeedChangeRunBack:			outMoveTypeSent = movement_type::Backwards; break;
		case MovementChangeType::SpeedChangeSwim:				outMoveTypeSent = movement_type::Swim; break;
		case MovementChangeType::SpeedChangeSwimBack:			outMoveTypeSent = movement_type::SwimBackwards; break;
		case MovementChangeType::SpeedChangeTurnRate:			outMoveTypeSent = movement_type::Turn; break;
		case MovementChangeType::SpeedChangeFlightSpeed:		outMoveTypeSent = movement_type::Flight; break;
		case MovementChangeType::SpeedChangeFlightBackSpeed:	outMoveTypeSent = movement_type::FlightBackwards; break;
		default:
			ELOG("Incorrect ack data for speed change ack");
			return false;
		}

		if (std::fabs(receivedSpeed - change.speed) > FLT_EPSILON)
		{
			ELOG("Incorrect speed value received in ack");
			return false;
		}

		return true;
	}

	void Player::OnClientAck(uint16 opCode, uint32 size, io::Reader& contentReader)
	{
		uint32 ackId;
		if (!(contentReader >> io::read<uint32>(ackId)))
		{
			ELOG("Failed to read ack id");
			Kick();
			return;
		}

		if (!m_character->HasPendingMovementChange())
		{
			ELOG("Received ack for movement change but no pending movement change was found");
			Kick();
			return;
		}

		// Try to consume client ack
		PendingMovementChange change = m_character->PopPendingMovementChange();
		if (change.counter != ackId)
		{
			ELOG("Received client ack with wrong index (different index expected)");
			Kick();
			return;
		}

		// Read movement info if applicable
		MovementInfo info;
		if (!(contentReader >> info))
		{
			ELOG("Could not read movement info from ack packet 0x" << std::hex << opCode);
			return;
		}

		if (!ValidateClientPosition(info.position, opCode))
		{
			return;
		}

		SanitizeClientMovement(info, m_character->GetMovementInfo());

		// Every change has an acknowledgement of its own. One of another kind would confirm the change
		// without taking it over.
		if (const MovementChangeType expectedChange = GetControlChangeOfAck(opCode);
			expectedChange != MovementChangeType::Invalid && expectedChange != change.changeType)
		{
			WLOG("Received wrong ack op-code for expected ack!");
			Kick();
			return;
		}

		if (opCode != game::client_realm_packet::MoveTeleportAck)
		{
			CheckTravelledDistance(m_character->GetMovementInfo(), info);
		}

		// Used by speed change acks
		MovementType typeSent = movement_type::Count;
		float receivedSpeed = 0.0f;

		// Check op-code dependant checks and actions
		switch (opCode)
		{
		case game::client_realm_packet::ForceMoveSetWalkSpeedAck:
		case game::client_realm_packet::ForceMoveSetRunSpeedAck:
		case game::client_realm_packet::ForceMoveSetRunBackSpeedAck:
		case game::client_realm_packet::ForceMoveSetSwimSpeedAck:
		case game::client_realm_packet::ForceMoveSetSwimBackSpeedAck:
		case game::client_realm_packet::ForceMoveSetTurnRateAck:
		case game::client_realm_packet::ForceSetFlightSpeedAck:
		case game::client_realm_packet::ForceSetFlightBackSpeedAck:
			{
				// Read the additional new speed value (note that this is in units/second).
				if (!(contentReader >> receivedSpeed))
				{
					WLOG("Incomplete ack packet data received!");
					Kick();
					return;
				}

				// Validate that all parameters match the pending movement change and also determine
				// the movement type that should be altered based on the change.
				if (!ValidateSpeedAck(change, receivedSpeed, typeSent))
				{
					Kick();
					return;
				}

				// Used to validate if the opCode matches the determined move code
				static uint16 speedAckOpCodes[MovementType::Count] = {
					game::client_realm_packet::ForceMoveSetWalkSpeedAck,
					game::client_realm_packet::ForceMoveSetRunSpeedAck,
					game::client_realm_packet::ForceMoveSetRunBackSpeedAck,
					game::client_realm_packet::ForceMoveSetSwimSpeedAck,
					game::client_realm_packet::ForceMoveSetSwimBackSpeedAck,
					game::client_realm_packet::ForceMoveSetTurnRateAck,
					game::client_realm_packet::ForceSetFlightSpeedAck,
					game::client_realm_packet::ForceSetFlightBackSpeedAck
				};

				// Validate that the movement type has the expected value based on the opcode
				if (typeSent >= MovementType::Count ||
					opCode != speedAckOpCodes[typeSent])
				{
					WLOG("Wrong movement type (" << typeSent << ") in speed ack packet (opcode: " << opCode << ")!");
					Kick();
					return;
				}

				// Determine the base speed and make sure it's greater than 0, since we want to
				// use it as divider
				const float baseSpeed = m_character->GetBaseSpeed(typeSent);
				ASSERT(baseSpeed > 0.0f);

				// Calculate the speed rate
				receivedSpeed /= baseSpeed;
				break;
			}
		case game::client_realm_packet::MoveRootAck:
			// When acknowledging root the client has to apply the root flag
			if (change.changeType == MovementChangeType::Root)
			{
				if (change.apply)
				{
					if ((info.movementFlags & movement_flags::Rooted) == 0)
					{
						ELOG("Client acked root but player is not rooted");
						Kick();
						return;
					}
				}
				else if ((info.movementFlags & movement_flags::Rooted) != 0)
				{
					ELOG("Client acked root but player is not unrooted");
					Kick();
					return;
				}
			}
			break;
		case game::client_realm_packet::MoveStunAck:
			if (change.changeType == MovementChangeType::Stun)
			{
				if (change.apply)
				{
					if ((info.movementFlags & movement_flags::Rooted) == 0)
					{
						ELOG("Client acked stun but player is not rooted");
						Kick();
						return;
					}
				}
				else if ((info.movementFlags & movement_flags::Rooted) != 0)
				{
					ELOG("Client acked unstun but player is still rooted");
					Kick();
					return;
				}
			}
			break;
		case game::client_realm_packet::MoveSleepAck:
			if (change.changeType == MovementChangeType::Sleep)
			{
				if (change.apply)
				{
					if ((info.movementFlags & movement_flags::Rooted) == 0)
					{
						ELOG("Client acked sleep but player is not rooted");
						Kick();
						return;
					}
				}
				else if ((info.movementFlags & movement_flags::Rooted) != 0)
				{
					ELOG("Client acked unsleep but player is still rooted");
					Kick();
					return;
				}
			}
			break;
		case game::client_realm_packet::MoveFearAck:
			if (change.changeType == MovementChangeType::Fear)
			{
				if (change.apply)
				{
					if ((info.movementFlags & movement_flags::Rooted) == 0)
					{
						ELOG("Client acked fear but player is not rooted");
						Kick();
						return;
					}
				}
				else if ((info.movementFlags & movement_flags::Rooted) != 0)
				{
					ELOG("Client acked unfear but player is still rooted");
					Kick();
					return;
				}
			}
			break;
		case game::client_realm_packet::MoveDisorientAck:
			if (change.changeType == MovementChangeType::Disorient)
			{
				if (change.apply)
				{
					if ((info.movementFlags & movement_flags::Rooted) == 0)
					{
						ELOG("Client acked disorient but player is not rooted");
						Kick();
						return;
					}
				}
				else if ((info.movementFlags & movement_flags::Rooted) != 0)
				{
					ELOG("Client acked undisorient but player is still rooted");
					Kick();
					return;
				}
			}
			break;
		case game::client_realm_packet::MoveChargeAck:
			{
				if (change.changeType != MovementChangeType::Charge)
				{
					WLOG("Received wrong ack op-code for expected ack!");
					Kick();
					return;
				}

				// Read the echoed charge speed and validate it against the pending change.
				float ackedSpeed = 0.0f;
				if (!(contentReader >> io::read<float>(ackedSpeed)))
				{
					WLOG("Incomplete charge ack packet data received!");
					Kick();
					return;
				}

				if (std::fabs(ackedSpeed - change.chargeInfo.speed) > FLT_EPSILON)
				{
					ELOG("Incorrect speed value received in charge ack");
					Kick();
					return;
				}
			}
			break;
		case game::client_realm_packet::MoveTeleportAck:
			if (change.changeType != MovementChangeType::Teleport)
			{
				WLOG("Received wrong ack op-code for expected ack!");
				Kick();
				return;
			}

			if (!(info.movementFlags & movement_flags::Falling))
			{
				ELOG("Teleport ack received but player is not falling while it should be!");
				Kick();
				return;
			}

			if (info.movementFlags & (movement_flags::Moving | movement_flags::Turning | movement_flags::Strafing))
			{
				ELOG("Teleport ack received but player is moving");
				Kick();
				return;
			}

			DLOG("Received teleport ack towards " << change.teleportInfo.x << "," << change.teleportInfo.y << "," << change.teleportInfo.z);

			// The client confirms the place, it does not choose it
			if (const Vector3 target(change.teleportInfo.x, change.teleportInfo.y, change.teleportInfo.z);
				!info.position.IsNearlyEqual(target, 5.0f))
			{
				WLOG("[AntiCheat] Player " << m_character->GetName() << " acknowledged a teleport to " << target
					<< " with the position " << info.position);
				info.position = target;
			}

			if (m_pendingTeleports > 0)
			{
				--m_pendingTeleports;
			}
			m_travelBudget.Refill(GetAsyncTimeMs());
			m_lastPositionPacketTimestamp = 0;

			// The teleport ended any glide; a client that has not closed its glider yet does so after
			// the ForceStopGlide sent with the teleport, through MoveStopGlide.
			info.movementFlags &= ~movement_flags::Gliding;

			// Start tracking fall damage from the teleport position since the player
			// is now falling after the teleport (Falling flag is always sent in teleport)
			m_fallStartHeight = info.position.y;
			m_trackingFall = true;
			m_pendingFallStart = false;
			break;
		}

		// Apply movement info
		m_character->ApplyMovementInfo(info);
		//m_character->Relocate(info.position, info.facing);

		// Perform application - we need to do this after all checks have been made
		switch (opCode)
		{
		case game::client_realm_packet::ForceMoveSetWalkSpeedAck:
		case game::client_realm_packet::ForceMoveSetRunSpeedAck:
		case game::client_realm_packet::ForceMoveSetRunBackSpeedAck:
		case game::client_realm_packet::ForceMoveSetSwimSpeedAck:
		case game::client_realm_packet::ForceMoveSetSwimBackSpeedAck:
		case game::client_realm_packet::ForceMoveSetTurnRateAck:
		case game::client_realm_packet::ForceSetFlightSpeedAck:
		case game::client_realm_packet::ForceSetFlightBackSpeedAck:
			// Apply speed rate so that anti cheat detection can detect speed hacks
			// properly now since we made sure that the client has received the speed
			// change and all following movement packets need to use these new speed
			// values.
			m_character->ApplySpeedChange(typeSent, receivedSpeed);
			// Reset the speed-check baseline. Movement packets in-flight during the
			// transition were sent at the old speed; comparing them against the new
			// (possibly lower) cap would cause false positive violations.
			m_lastPositionPacketTimestamp = 0;
			break;
		case game::client_realm_packet::MoveChargeAck:
			{
				// The client has acknowledged the charge and stopped sending movement packets:
				// now the server can safely take over movement control and start the charge.
				const Vector3 target(change.chargeInfo.x, change.chargeInfo.y, change.chargeInfo.z);
				if (!m_character->GetMover().MoveTo(target, change.chargeInfo.speed, change.chargeInfo.acceptanceRadius))
				{
					// No path could be found - the client releases control on its own after a
					// short timeout since no movement path will arrive.
					WLOG("Failed to start charge movement towards " << target << " for player " << m_character->GetName());
				}

				// The charge moves the character at a much higher speed than usual; reset the
				// speed-check baseline so the first packet after the charge isn't compared
				// against a pre-charge position.
				m_lastPositionPacketTimestamp = 0;
			}
			break;
		}
	}

	void Player::OnAttributePoint(uint16 opCode, uint32 size, io::Reader& contentReader)
	{
		uint32 attributeId;
		if (!(contentReader >> io::read<uint32>(attributeId)))
		{
			ELOG("Failed to read AttributePoint packet!");
			return;
		}

		// AddAttributePoint rejects ids that are no defined attribute and points the character cannot afford
		if (!m_character->AddAttributePoint(attributeId))
		{
			DLOG("Could not add attribute point to attribute " << attributeId);
		}
	}

	void Player::OnSpellLearned(GameUnitS& unit, const proto::SpellEntry& spellEntry)
	{
		// Don't notify if we are not spawned yet
		if (!m_spawned)
		{
			return;
		}

		// During a class switch many spells are learned/unlearned at once; suppress the per-spell
		// notifications and send a single consolidated spellbook refresh once the switch completes.
		if (m_character->IsClassSwitchInProgress())
		{
			return;
		}

		SendPacket([&spellEntry](game::OutgoingPacket& packet)
		{
			packet.Start(game::realm_client_packet::LearnedSpell);
			packet << io::write<uint32>(spellEntry.id());
			packet.Finish();
		});
	}

	void Player::OnSpellCooldownStarted(uint32 spellId, GameTime cooldownMs)
	{
		// Don't notify if we are not spawned yet.
		if (!m_spawned)
		{
			return;
		}

		// Inform the client that a (deferred) cooldown just started for this spell so the action bar
		// can display the cooldown sweep. Reuses the same packet used to restore cooldowns on spawn.
		SendPacket([spellId, cooldownMs](game::OutgoingPacket& packet)
		{
			packet.Start(game::realm_client_packet::SpellCooldown);
			packet << io::write<uint16>(1);
			packet
				<< io::write<uint32>(spellId)
				<< io::write<uint32>(static_cast<uint32>(cooldownMs));
			packet.Finish();
		});
	}

	void Player::OnSpellCooldownsReset(const std::vector<uint32>& spellIds)
	{
		if (!m_spawned)
		{
			return;
		}

		// A zero remaining time clears that spell's cooldown on the client. The closing entry for
		// spell 0 tells it every cooldown is gone: the global cooldown, which the server never
		// lists per spell, and the cast-start previews the client shows for spells whose
		// cooldown the server has not recorded yet. Sent even with no spells cleared, since the
		// global cooldown may still be running.
		SendPacket([&spellIds](game::OutgoingPacket& packet)
		{
			packet.Start(game::realm_client_packet::SpellCooldown);
			packet << io::write<uint16>(static_cast<uint16>(spellIds.size() + 1));
			for (const uint32 spellId : spellIds)
			{
				packet
					<< io::write<uint32>(spellId)
					<< io::write<uint32>(0);
			}
			packet
				<< io::write<uint32>(0)
				<< io::write<uint32>(0);
			packet.Finish();
		});
	}

	void Player::OnSpellUnlearned(GameUnitS& unit, const proto::SpellEntry& spellEntry)
	{
		// Don't notify if we are not spawned yet
		if (!m_spawned)
		{
			return;
		}

		// Suppressed during a class switch (see OnSpellLearned).
		if (m_character->IsClassSwitchInProgress())
		{
			return;
		}

		SendPacket([&spellEntry](game::OutgoingPacket& packet)
		{
			packet.Start(game::realm_client_packet::UnlearnedSpell);
			packet << io::write<uint32>(spellEntry.id());
			packet.Finish();
		});
	}

	void Player::SendInitialSpells()
	{
		// Sends the active spellbook (current class + persistent spells) to the client, replacing
		// whatever it had. Used on spawn and after a class switch.
		SendPacket([&](game::OutgoingPacket& packet)
		{
			packet.Start(game::realm_client_packet::InitialSpells);

			const auto& spells = m_character->GetSpells();
			packet << io::write<uint16>(spells.size());
			for (const auto* spell : spells)
			{
				if (!spell)
				{
					continue;
				}

				packet << io::write<uint32>(spell->id());
			}
			packet.Finish();
		}, false);
	}

	void Player::SendKnownClasses()
	{
		// Send every configured class so the client can render a complete overview. Progression and
		// switch data is populated only for classes the character has unlocked.
		const std::vector<CharacterClassData> knownClasses = m_character->GetKnownClasses();
		const uint32 activeClassId = m_character->Get<uint32>(object_fields::Class);
		GamePlayerS& character = *m_character;
		const auto& classes = m_project.classes.getTemplates().entry();
		SendPacket([&knownClasses, activeClassId, &character, &classes](game::OutgoingPacket& packet)
		{
			packet.Start(game::realm_client_packet::KnownClasses);
			// The active class id is carried in the packet (not just inferred from object_fields::Class)
			// so the client's class list refreshes consistently from a single message, regardless of
			// when the replicated Class field update arrives.
			packet << io::write<uint32>(activeClassId);
			packet << io::write<uint8>(static_cast<uint8>(classes.size()));
			for (const auto& classEntry : classes)
			{
				const auto knownIt = std::find_if(knownClasses.begin(), knownClasses.end(), [&classEntry](const CharacterClassData& classData)
				{
					return classData.classId == classEntry.id();
				});
				const bool isKnown = knownIt != knownClasses.end();
				const uint8 classLevel = isKnown ? std::max<uint8>(1, knownIt->classLevel) : 0;
				// Class max level derives from the class-level curve. A class without a curve does
				// not level: report the current class level as the max so the client renders a
				// capped state instead of fake progress.
				const bool hasCurve = classEntry.classlevels_size() > 0;
				const uint8 maxClassLevel = hasCurve
					? static_cast<uint8>(std::clamp<int>(classEntry.classlevels_size(), 1, 255))
					: std::max<uint8>(1, classLevel);
				const uint32 classXp = isKnown ? knownIt->classXp : 0;
				uint32 xpToNextLevel = 0;
				if (isKnown && hasCurve && classLevel < maxClassLevel)
				{
					xpToNextLevel = classEntry.classlevels(classLevel - 1).xptonextlevel();
				}
				const uint32 changeSpellId = isKnown ? character.GetClassChangeSpellId(classEntry.id()) : 0;

				packet
					<< io::write<uint32>(classEntry.id())
					<< io::write<uint8>(isKnown ? 1 : 0)
					<< io::write<uint8>(classLevel)
					<< io::write<uint8>(maxClassLevel)
					<< io::write<uint32>(classXp)
					<< io::write<uint32>(xpToNextLevel)
					<< io::write<uint32>(changeSpellId);
			}
			packet.Finish();
		}, false);
	}

	void Player::SendTradeSkills()
	{
		const std::vector<TradeSkillData> skills = m_character->GetTradeSkills().GetAll();
		SendPacket([skills](game::OutgoingPacket& packet)
		{
			packet.Start(game::realm_client_packet::TradeSkills);
			packet << io::write<uint8>(static_cast<uint8>(skills.size()));
			for (const auto& skill : skills)
			{
				packet << skill;
			}
			packet.Finish();
		}, false);
	}

	void Player::SendTradeSkillUpdate(const uint32 skillId)
	{
		const TradeSkillData* skill = m_character->GetTradeSkills().Get(skillId);
		if (!skill)
		{
			return;
		}

		const TradeSkillData copy = *skill;
		SendPacket([copy](game::OutgoingPacket& packet)
		{
			packet.Start(game::realm_client_packet::TradeSkillUpdate);
			packet << copy;
			packet.Finish();
		}, false);
	}

	void Player::OnClassXpGained(const uint32 classId, const uint32 xpGained, const uint8 classLevel, const uint32 classXp, const uint32 xpToNextLevel, const bool leveledUp, const uint32 talentPointsGained)
	{
		if (!m_spawned)
		{
			return;
		}

		SendPacket([classId, xpGained, classLevel, classXp, xpToNextLevel, leveledUp, talentPointsGained](game::OutgoingPacket& packet)
		{
			packet.Start(game::realm_client_packet::ClassXpUpdate);
			packet
				<< io::write<uint32>(classId)
				<< io::write<uint32>(xpGained)
				<< io::write<uint8>(classLevel)
				<< io::write<uint32>(classXp)
				<< io::write<uint32>(xpToNextLevel)
				<< io::write<uint8>(leveledUp ? 1 : 0)
				<< io::write<uint32>(talentPointsGained);
			packet.Finish();
		}, false);

		if (leveledUp)
		{
			// The max/derived values shown in the class list changed with the level: refresh the
			// full list and persist so the new class level survives a crash.
			SendKnownClasses();
			SaveCharacterData();
		}
	}

	void Player::OnKnownClassesChanged()
	{
		if (!m_spawned)
		{
			return;
		}

		// A new class became known (its class-change spell was learned). Refresh the client's list and
		// persist the new known-class set so the class survives logout even if never activated.
		SendKnownClasses();
		SaveCharacterData();
	}

	void Player::OnClassChanged()
	{
		if (!m_spawned)
		{
			return;
		}

		// Re-send the full active spellbook so the client drops the previous class's abilities and
		// shows only the new class's. The per-spell learn/unlearn packets were suppressed during the
		// switch. The client rebuilds its talent trees and prints a notification when it observes the
		// replicated Class field change.
		SendInitialSpells();

		// The known-class set may have gained a new entry (and class levels can differ), so refresh
		// the client's multi-class list as well.
		SendKnownClasses();

		// Push the updated character state (notably the new active class id) to the realm now so it
		// can swap the per-class action bar promptly instead of waiting for the next level-up/logout
		// save. The realm detects the class change in NotifyCharacterUpdate.
		SaveCharacterData();
	}

	void Player::OnTalentsReset()
	{
		// Don't notify if we are not spawned yet (e.g. talents auto-reset during login)
		if (!m_spawned)
		{
			return;
		}

		// Suppressed during a class switch: the talents are cleared as part of the switch and the
		// client rebuilds its talent trees from the class change, so no "talents reset" message.
		if (m_character->IsClassSwitchInProgress())
		{
			return;
		}

		SendPacket([](game::OutgoingPacket& packet)
		{
			packet.Start(game::realm_client_packet::CharacterPointsReset);
			packet << io::write<uint8>(game::character_points_reset_type::Talents);
			packet.Finish();
		});
	}

	void Player::OnAttributePointsReset()
	{
		// Don't notify if we are not spawned yet
		if (!m_spawned)
		{
			return;
		}

		SendPacket([](game::OutgoingPacket& packet)
		{
			packet.Start(game::realm_client_packet::CharacterPointsReset);
			packet << io::write<uint8>(game::character_points_reset_type::Attributes);
			packet.Finish();
		});
	}

	void Player::HandleVendorGossip(const proto::VendorEntry& vendor, const GameCreatureS& vendorUnit)
	{
		constexpr float interactionDistance = 5.0f;

		if (!vendorUnit.IsAlive())
		{
			SendVendorInventoryError(vendorUnit.GetGuid(), vendor_result::VendorIsDead);
		}
		else if (vendorUnit.UnitIsEnemy(*m_character))
		{
			SendVendorInventoryError(vendorUnit.GetGuid(), vendor_result::VendorHostile);
		}
		else if (m_character->GetSquaredDistanceTo(vendorUnit.GetPosition(), true) > interactionDistance * interactionDistance)
		{
			SendVendorInventoryError(vendorUnit.GetGuid(), vendor_result::VendorTooFarAway);
		}
		else if (!m_character->IsAlive())
		{
			SendVendorInventoryError(vendorUnit.GetGuid(), vendor_result::CantShopWhileDead);
		}
		else if (vendor.items_size() == 0)
		{
			SendVendorInventoryError(vendorUnit.GetGuid(), vendor_result::VendorHasNoItems);
		}
		else
		{
			SendVendorInventory(vendor, vendorUnit);
		}
	}

	void Player::SendVendorInventory(const proto::VendorEntry& vendor, const GameCreatureS& vendorUnit)
	{
		SendPacket([&vendor, &vendorUnit, this](game::OutgoingPacket& packet)
		{
			packet.Start(game::realm_client_packet::ListInventory);
			packet
				<< io::write<uint64>(vendorUnit.GetGuid())
				<< io::write<uint8>(vendor.items_size());

				uint32 index = 0;
				for (const auto& listEntry : vendor.items())
				{
					const proto::ItemEntry* item = m_project.items.getById(listEntry.item());
					if (!item)
					{
						continue;
					}

					packet
						<< io::write<uint32>(index++)
						<< io::write<uint32>(listEntry.item())
						<< io::write<uint32>(item->displayid())
						<< io::write<uint32>(listEntry.maxcount())
						<< io::write<uint32>(item->buyprice())
						<< io::write<uint32>(item->durability())
						<< io::write<uint32>(item->buycount())
						<< io::write<uint32>(listEntry.extendedcost())
						;
				}

			packet.Finish();
		});

		// The vendor window shows the buyback offers next to the vendor's own stock, so both lists
		// are sent together.
		SendBuyBackList(vendorUnit.GetGuid());
	}

	void Player::SendVendorInventoryError(uint64 vendorGuid, vendor_result::Type result)
	{
		SendPacket([&vendorGuid, &result](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::ListInventory);
				packet
					<< io::write<uint64>(vendorGuid)
					<< io::write<uint8>(0)		// Inventory size is 0 which opens the door for error event handling
					<< io::write<uint8>(result);
				packet.Finish();
			});
	}

	void Player::HandleTrainerGossip(const proto::TrainerEntry& trainer, const GameCreatureS& trainerUnit)
	{
		constexpr float interactionDistance = 5.0f;

		if (!trainerUnit.IsAlive())
		{
			return;
		}
		if (trainerUnit.UnitIsEnemy(*m_character))
		{
			return;
		}
		if (m_character->GetSquaredDistanceTo(trainerUnit.GetPosition(), true) > interactionDistance * interactionDistance)
		{
			return;
		}
		if (!m_character->IsAlive())
		{
			return;
		}
		if (trainer.spells_size() == 0)
		{
			return;
		}
		// A class trainer only serves players whose active class matches its class.
		if (!IsTrainerClassAllowed(trainer, *m_character))
		{
			return;
		}

		SendTrainerList(trainer, trainerUnit);
	}

	void Player::SendTrainerList(const proto::TrainerEntry& trainer, const GameCreatureS& trainerUnit)
	{
		SendPacket([&trainer, &trainerUnit, this](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::TrainerList);
				packet
					<< io::write<uint64>(trainerUnit.GetGuid())
					<< io::write<uint16>(trainer.spells_size())
					<< io::write_dynamic_range<uint8>(trainer.title())
					<< io::write<uint8>(static_cast<uint8>(trainer.type()));

				uint32 index = 0;
				for (const auto& trainerSpellEntry : trainer.spells())
				{
					packet
						<< io::write<uint32>(trainerSpellEntry.spell())
						<< io::write<uint32>(trainerSpellEntry.spellcost())
						<< io::write<uint32>(trainerSpellEntry.reqlevel())
						<< io::write<uint32>(trainerSpellEntry.reqskill())
						<< io::write<uint32>(trainerSpellEntry.reqskillval())
						;
				}

				packet.Finish();
			});
	}

	uint32 Player::GetTimePlayed() const
	{
		// Return stored time played plus current session duration
		return m_characterData.timePlayed + GetCurrentSessionDuration();
	}

	uint32 Player::GetCurrentSessionDuration() const
	{
		if (m_sessionStartTime == std::chrono::steady_clock::time_point{})
		{
			return 0;
		}

		const auto now = std::chrono::steady_clock::now();
		const auto duration = std::chrono::duration_cast<std::chrono::seconds>(now - m_sessionStartTime);
		return static_cast<uint32>(duration.count());
	}

	void Player::OnAttackSwingEvent(AttackSwingEvent attackSwingEvent)
	{
		// GameUnitS reports transitions only, so every event that arrives here is news for the
		// client -- including attack_swing_event::Success, which is what clears the error it is
		// currently repeating.
		SendPacket([attackSwingEvent](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::AttackSwingError);
				packet << io::write<uint32>(attackSwingEvent);
				packet.Finish();
			});
	}

	void Player::OnXpLog(uint32 amount)
	{
		SendPacket([amount](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::XpLog);
				packet << io::write<uint32>(amount);
				packet.Finish();
			});
	}

	void Player::RecordCombatEvent(const CombatEventType type, const uint64 otherGuid, const uint32 spellId, const uint32 amount, const uint32 school)
	{
		CombatEvent event;
		event.time = GetAsyncTimeMs();
		event.type = type;
		event.otherGuid = otherGuid;
		event.spellId = spellId;
		event.amount = amount;
		event.school = school;
		m_combatEvents.Add(event);
	}

	void Player::OnSpellDamageLog(uint64 targetGuid, uint32 amount, uint8 school, DamageFlags flags, const proto::SpellEntry& spell, uint32 blocked)
	{
		RecordCombatEvent(combat_event_type::DamageDone, targetGuid, spell.id(), amount, school);

		SendPacket([targetGuid, amount, school, flags, &spell, blocked](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::SpellDamageLog);
				packet
					<< io::write_packed_guid(targetGuid)
					<< io::write<uint32>(spell.id())
					<< io::write<uint32>(amount)
					<< io::write<uint8>(school)
					<< io::write<uint8>(flags)
					<< io::write<uint32>(blocked);
				packet.Finish();
			});
	}

	void Player::OnOwnedUnitSpellDamageLog(uint64 sourceGuid, uint64 targetGuid, uint32 amount, uint8 school, DamageFlags flags, const proto::SpellEntry& spell, uint32 blocked)
	{
		// The Pet flag tells the client the damage is not the player's own; the dealing unit's guid
		// follows the regular payload only then.
		const uint8 petFlags = static_cast<uint8>(flags | damage_flags::Pet);
		SendPacket([sourceGuid, targetGuid, amount, school, petFlags, &spell, blocked](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::SpellDamageLog);
				packet
					<< io::write_packed_guid(targetGuid)
					<< io::write<uint32>(spell.id())
					<< io::write<uint32>(amount)
					<< io::write<uint8>(school)
					<< io::write<uint8>(petFlags)
					<< io::write<uint32>(blocked)
					<< io::write_packed_guid(sourceGuid);
				packet.Finish();
			});
	}

	void Player::OnNonSpellDamageLog(uint64 targetGuid, uint32 amount, DamageFlags flags)
	{
		RecordCombatEvent(combat_event_type::DamageDone, targetGuid, 0, amount, 0);

		SendPacket([targetGuid, amount, flags](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::NonSpellDamageLog);
				packet
					<< io::write_packed_guid(targetGuid)
					<< io::write<uint32>(amount)
					<< io::write<uint8>(flags);
				packet.Finish();
			});
	}

	void Player::OnEnvironmentalDamageLog(uint64 targetGuid, uint32 amount, EnvironmentalDamageType type)
	{
		SendPacket([targetGuid, amount, type](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::EnvironmentalDamageLog);
				packet
					<< io::write_packed_guid(targetGuid)
					<< io::write<uint32>(amount)
					<< io::write<uint8>(type);
				packet.Finish();
			});
	}

	void Player::SetSaveInterval(const GameTime interval)
	{
		m_saveInterval = interval;
	}

	void Player::SetFallDamageConfig(float minHeight, float lethalHeight)
	{
		m_fallDamageMinHeight = minHeight;
		m_fallDamageLethalHeight = lethalHeight;
	}

	void Player::ForceStopGlide(const char* reason)
	{
		DLOG("Stopping the glide of player " << m_character->GetName() << ": " << reason);

		// This stop ends a glide the server accepted if the tracker still glides, or if the glide is
		// still followed (validator active) and no earlier forced stop ended it already. Repeated
		// stops in the grace period, refused starts (no glide accepted) and teleports (the teleport
		// restarts the fall itself) keep the fall height as it is.
		const bool endsAcceptedGlide = m_character->GetVigor().IsGliding() ||
			(m_glideForceStopTime == 0 && m_glideValidator.IsActive());

		m_glideForceStopTime = GetAsyncTimeMs();

		if (endsAcceptedGlide)
		{
			// Vigor stops draining now, not when the client's MoveStopGlide arrives.
			if (m_character->GetVigor().IsGliding())
			{
				m_character->SetVigorGliding(false, false);
			}

			// The fall continues from where the glider closed, at the glider's vertical speed.
			const Vector3 position = m_character->GetPosition();
			m_glideFallModel.Advance(GetAsyncTimeMs(), GetUpdraftStrength(m_worldInstance->GetUpdrafts(), position), m_character->GetVigor().GetSettings());
			m_fallStartHeight = m_glideFallModel.GetVirtualFallStartY(position.y);
			m_trackingFall = true;
			m_pendingFallStart = false;
		}

		const uint64 guid = m_character->GetGuid();
		SendPacket([guid](game::OutgoingPacket& packet)
		{
			packet.Start(game::realm_client_packet::ForceStopGlide);
			packet << io::write<uint64>(guid);
			packet.Finish();
		});
	}

	void Player::CheckTravelledDistance(const MovementInfo& previous, const MovementInfo& info)
	{
		// Packets from the old place are still on their way after a teleport
		if (m_pendingTeleports > 0)
		{
			return;
		}

		float speed = std::max(m_character->GetSpeed(movement_type::Run), m_character->GetSpeed(movement_type::Swim));
		if (previous.IsFalling() || info.IsFalling())
		{
			// A closed glider does not take the speed away until the character lands
			speed = std::max(speed, m_character->GetVigor().GetSettings().glideForwardSpeed);
		}

		const float x = info.position.x - previous.position.x;
		const float z = info.position.z - previous.position.z;
		const float distance = std::sqrt(x * x + z * z);
		if (!m_travelBudget.Spend(distance, speed, GetAsyncTimeMs()))
		{
			WLOG("[AntiCheat] Player " << m_character->GetName() << " got further than its speed of " << speed
				<< " allows, last by " << distance << " to " << info.position);
			RecordMovementViolation("travelled too far");
		}
	}

	bool Player::RecordMovementViolation(const char* what)
	{
		const GameTime now = GetAsyncTimeMs();
		m_antiCheatTracker.RecordViolation(now);
		if (!m_antiCheatTracker.ShouldKick(now))
		{
			return false;
		}

		ELOG("[AntiCheat] Kicking player " << m_character->GetName()
			<< " (GUID " << log_hex_digit(m_character->GetGuid()) << "): " << what);
		Kick();
		return true;
	}

	bool Player::ApplyGlideState(const GlideFlagChange change, const MovementInfo& previous, const MovementInfo& info)
	{
		const TraversalSettings& settings = m_character->GetVigor().GetSettings();
		const std::vector<UpdraftVolume>& updrafts = m_worldInstance->GetUpdrafts();

		if (change == GlideFlagChange::Start)
		{
			m_glideForceStopTime = 0;
			m_glideValidator.Begin(info.position, info.timestamp, GetAsyncTimeMs(), info.jumpVelocity.y, settings);
			m_character->SetVigorGliding(true, GetUpdraftStrength(updrafts, info.position) > 0.0f);

			// The glider starts braking at the speed of the fall it interrupts. From here on the fall
			// height follows the glider's vertical speed (GlideFallModel).
			m_glideFallModel.Begin(m_trackingFall ? m_fallStartHeight : info.position.y, info.position.y, GetAsyncTimeMs());
			m_fallStartHeight = info.position.y;
			m_trackingFall = true;
			m_pendingFallStart = false;
			return true;
		}

		if (!previous.IsGliding())
		{
			// Not gliding (any more): nothing waits for the client to close its glider.
			if (!info.IsGliding())
			{
				m_glideForceStopTime = 0;
			}
			return true;
		}

		// Every packet of a glide, including the one that ends it, counts for the speed check.
		if (m_glideValidator.Check(info.position, info.timestamp, GetAsyncTimeMs(), updrafts) == GlideMoveValidator::Result::Violation)
		{
			WLOG("[AntiCheat] Glide violation of player " << m_character->GetName() << ": too fast or rising without an updraft at "
				<< info.position << " (flags " << log_hex_digit(info.movementFlags) << ")");
			if (!m_character->HasPendingMovementChange() && RecordMovementViolation("glide speed or height hack"))
			{
				return false;
			}
		}

		m_glideFallModel.Advance(GetAsyncTimeMs(), GetUpdraftStrength(updrafts, info.position), settings);

		if (change == GlideFlagChange::Stop || change == GlideFlagChange::ImplicitStop)
		{
			m_glideValidator.End();
			if (m_character->GetVigor().IsGliding())
			{
				m_character->SetVigorGliding(false, false);
			}

			// Closing the glider in the air restarts the fall here, at the glider's vertical speed:
			// the fall is measured from the height a free fall needs for it (barely above the stop
			// at sink speed). After a ForceStopGlide the fall was already restarted where the server
			// closed it, which is not undercut by a late stop.
			if (change == GlideFlagChange::Stop)
			{
				const float stopFallStartY = m_glideFallModel.GetVirtualFallStartY(info.position.y);
				m_fallStartHeight = m_glideForceStopTime != 0 ? std::max(m_fallStartHeight, stopFallStartY) : stopFallStartY;
				m_trackingFall = true;
				m_pendingFallStart = false;
			}

			m_glideForceStopTime = 0;
			return true;
		}

		// Still gliding: entering or leaving an updraft changes the drain.
		if (m_character->GetVigor().IsGliding())
		{
			const bool inUpdraft = GetUpdraftStrength(updrafts, info.position) > 0.0f;
			if (inUpdraft != m_character->GetVigor().IsInUpdraft())
			{
				m_character->SetVigorGliding(true, inUpdraft);
			}
		}

		return true;
	}

	void Player::OnSpeedChangeApplied(MovementType type, float speed, uint32 ackId)
	{
		SendPacket([type, speed, ackId](game::OutgoingPacket& packet)
			{
				static const uint16 moveOpCodes[MovementType::Count] = {
					game::realm_client_packet::ForceMoveSetWalkSpeed,
					game::realm_client_packet::ForceMoveSetRunSpeed,
					game::realm_client_packet::ForceMoveSetRunBackSpeed,
					game::realm_client_packet::ForceMoveSetSwimSpeed,
					game::realm_client_packet::ForceMoveSetSwimBackSpeed,
					game::realm_client_packet::ForceMoveSetTurnRate,
					game::realm_client_packet::ForceSetFlightSpeed,
					game::realm_client_packet::ForceSetFlightBackSpeed
				};

				packet.Start(moveOpCodes[type]);
				packet
					<< io::write<uint32>(ackId)
					<< io::write<float>(speed);
				packet.Finish();
			});
	}

	void Player::OnTeleport(uint32 mapId, const Vector3& position, const Radian& facing)
	{
		ASSERT(m_worldInstance);

		if (mapId != m_worldInstance->GetMapId())
		{
			BeginMapTransfer(mapId, position, facing);
			return;
		}
		m_departure.Cancel();

		// The teleport ended any glide (GamePlayerS::OnTeleporting). A client that was gliding
		// closes its glider.
		if (m_glideValidator.IsActive())
		{
			m_glideValidator.End();
			ForceStopGlide("teleport");
		}

		// A cutscene belongs to the place the character stood at
		EndCutscene(cutscene_end_reason::Cancelled);

		const uint32 ackId = m_character->GenerateAckId();

		// Generate pending movement change
		PendingMovementChange change;
		change.changeType = MovementChangeType::Teleport;
		change.timestamp = GetAsyncTimeMs();
		change.counter = ackId;
		change.teleportInfo.x = position.x;
		change.teleportInfo.y = position.y;
		change.teleportInfo.z = position.z;
		change.teleportInfo.o = facing.GetValueRadians();
		m_character->PushPendingMovementChange(change);
		++m_pendingTeleports;

		// Send notification
		SendPacket([this, ackId](game::OutgoingPacket& packet) {

			const MovementInfo movementInfo = MakeTeleportArrival(m_character->GetMovementInfo());

			packet.Start(game::realm_client_packet::MoveTeleportAck);
			packet
				<< io::write_packed_guid(this->m_character->GetGuid())
				<< io::write<uint32>(ackId)
				<< movementInfo;
			packet.Finish();
			});
	}

	void Player::RequestShardMove(const InstanceId& target, const auth::ShardMoveMode mode)
	{
		// One forced order after another does not start the wait anew.
		const GameTime forcedSince = m_forcedMoveSince;
		CancelShardMove();

		if (mode == auth::shard_move_mode::SeamlessNow)
		{
			if (CanChangeShardSeamlessly(GetShardMoveState(), GetAsyncTimeMs()))
			{
				m_connector.SendShardMoveReady(m_character->GetGuid(), target);
			}
			else
			{
				m_connector.SendShardMoveRefused(m_character->GetGuid());
			}
			return;
		}

		m_shardMoveTarget = target;
		m_shardMoveMode = mode;
		if (IsMoveForced())
		{
			m_forcedMoveSince = forcedSince != 0 ? forcedSince : GetAsyncTimeMs();
			m_shardMoveTimer.SetEnd(GetAsyncTimeMs());
			return;
		}
		m_shardMoveTimer.SetEnd(GetAsyncTimeMs() + constants::OneSecond);
	}

	void Player::HandOver(const uint64 ticketId, const GameTime validFor)
	{
		StopShardMove();

		m_handOverTicket = ticketId;
		m_handOverDeadline = GetAsyncTimeMs() + validFor;
		m_ordersSeen = 0;
		m_shardMoveTimer.SetEnd(GetAsyncTimeMs());
	}

	void Player::CancelShardMove()
	{
		StopShardMove();
		m_shardMoveMode = auth::shard_move_mode::LoadingScreen;
		m_forcedMoveSince = 0;
	}

	void Player::StopShardMove()
	{
		if (m_handOverTicket != 0)
		{
			GiveUpHandOver();
		}

		m_shardMoveTarget.reset();
		m_shardMoveTimer.Cancel();
	}

	void Player::GiveUpHandOver()
	{
		m_connector.SendHandOverGivenUp(m_character->GetGuid(), std::exchange(m_handOverTicket, 0));
	}

	void Player::SetArrival(const CharacterTransit& transit)
	{
		m_transit = transit;

		// Before the auras are restored: some only last as long as the character sits.
		m_character->SetStandState(static_cast<unit_stand_state::Type>(transit.standState));
		if (transit.vigor >= 0.0f)
		{
			m_character->SetVigorOnSpawn(transit.vigor);
		}
		m_character->SetBreathOnSpawn(transit.breath);
	}

	ShardMoveState Player::GetShardMoveState() const
	{
		// Somewhat more than the distance at which npcs and mailboxes can be used.
		constexpr float serviceRange = 10.0f;

		// Farther than anything follows a player before it gives up.
		constexpr float escortRange = 100.0f;

		ShardMoveState state;
		state.alive = m_character->IsAlive();
		state.inCombat = m_character->IsInCombat();
		state.trading = IsTrading();
		state.looting = IsLooting();
		state.inCutscene = IsInCutscene();
		state.mailPending = m_pendingMail.active;
		state.mailAnswerPending = m_pendingMailTakes > 0;
		state.lastNpcInteraction = m_lastServiceTime;
		if (const GameObjectS* service = m_lastServiceGuid != 0 ? m_worldInstance->FindObjectByGuid(m_lastServiceGuid) : nullptr)
		{
			state.npcInRange = m_character->GetSquaredDistanceTo(service->GetPosition(), true) <= serviceRange * serviceRange;
		}

		const MovementInfo movement = m_character->GetMovementInfo();
		state.casting = m_character->IsCasting();
		state.airborne = movement.IsFalling() || movement.IsGliding();
		state.movedByServer = m_character->GetMover().IsMoving();
		state.petPending = m_character->HasPendingPetCreation();
		state.hasTimedSummon = m_character->GetPets().HasTimedPet();
		m_worldInstance->GetUnitFinder().FindUnits(Circle(movement.position.x, movement.position.z, escortRange), [this, &state](GameUnitS& unit)
		{
			const auto* creature = dynamic_cast<const GameCreatureS*>(&unit);
			state.escorting = creature && creature->GetFollowedUnit() == m_character &&
				creature->GetOwnerGuid() != m_character->GetGuid();
			return !state.escorting;
		});
		return state;
	}

	void Player::TryShardMove()
	{
		if (!m_character || !m_worldInstance)
		{
			return;
		}

		const GameTime now = GetAsyncTimeMs();
		if (m_departure.IsAsking())
		{
			// It is about to leave anyway. If it stays, the move goes on. One that has asked itself is over then, and the realm
			// orders it again.
			constexpr GameTime answerInterval = 100;
			if (m_handOverTicket != 0 && now >= m_handOverDeadline)
			{
				GiveUpHandOver();
			}
			else
			{
				m_shardMoveTimer.SetEnd(now + answerInterval);
			}
			return;
		}

		if (IsMoveForced())
		{
			TryForcedMove(now);
			return;
		}

		if (m_handOverTicket != 0)
		{
			constexpr GameTime handOverInterval = 100;
			if (now >= m_handOverDeadline)
			{
				DLOG("Character " << log_hex_digit(m_character->GetGuid()) << " could not change the shard in time");
				GiveUpHandOver();
			}
			else if (CanChangeShardSeamlessly(GetShardMoveState(), now))
			{
				ChangeShard(m_handOverTicket);
			}
			else
			{
				m_shardMoveTimer.SetEnd(now + handOverInterval);
			}
			return;
		}

		if (!m_shardMoveTarget)
		{
			return;
		}

		const ShardMoveState state = GetShardMoveState();
		const bool isSeamless = m_shardMoveMode != auth::shard_move_mode::LoadingScreen;
		if (!(isSeamless ? CanChangeShardSeamlessly(state, now) : CanChangeShard(state, now)))
		{
			m_shardMoveTimer.SetEnd(now + constants::OneSecond);
			return;
		}

		const InstanceId target = *std::exchange(m_shardMoveTarget, std::nullopt);
		if (isSeamless)
		{
			m_connector.SendShardMoveReady(m_character->GetGuid(), target);
			return;
		}

		DLOG("Character " << log_hex_digit(m_character->GetGuid()) << " moves to shard " << target);
		BeginMapTransfer(m_worldInstance->GetMapId(), m_character->GetPosition(), m_character->GetFacing());
	}

	void Player::TryForcedMove(const GameTime now)
	{
		constexpr GameTime interval = 100;

		if (m_handOverTicket == 0 && !m_shardMoveTarget)
		{
			return;
		}

		const ShardMoveState state = GetShardMoveState();
		const GameTime waited = now - m_forcedMoveSince;
		if (waited >= ForcedMoveLandingTime && MustStayInShard(state) && !std::exchange(m_isLateMoveReported, true))
		{
			ELOG("Character " << log_hex_digit(m_character->GetGuid()) << " cannot leave its closed shard: the realm has not answered about a mail or a pet");
		}

		const ForcedMove decision = DecideForcedMove(state, waited);
		if (m_handOverTicket != 0)
		{
			if (decision == ForcedMove::Go)
			{
				InterruptEverything();
				ChangeShard(m_handOverTicket);
			}
			else if (now >= m_handOverDeadline)
			{
				GiveUpHandOver();
			}
			else
			{
				m_shardMoveTimer.SetEnd(now + interval);
			}
			return;
		}

		if (decision == ForcedMove::Wait)
		{
			m_shardMoveTimer.SetEnd(now + interval);
			return;
		}

		const InstanceId target = *std::exchange(m_shardMoveTarget, std::nullopt);
		if (decision == ForcedMove::Go && m_shardMoveMode == auth::shard_move_mode::Forced)
		{
			m_connector.SendShardMoveReady(m_character->GetGuid(), target);
			return;
		}

		ILOG("Character " << log_hex_digit(m_character->GetGuid()) << " leaves its closed shard with a loading screen");
		BeginMapTransfer(m_worldInstance->GetMapId(), m_character->GetPosition(), m_character->GetFacing(), true, [this]() { InterruptEverything(); });
	}

	void Player::InterruptEverything()
	{
		EndCutscene(cutscene_end_reason::Cancelled);
		CancelTradeSession(static_cast<uint8>(game::trade_close_reason::Cancelled));
		CloseLootDialog();
		m_character->CancelCast(spell_interrupt_flags::Any);
		m_character->StopAttack();
	}

	void Player::ChangeShard(const uint64 ticketId)
	{
		const uint64 guid = m_character->GetGuid();
		DLOG("Handing character " << log_hex_digit(guid) << " over to another shard");

		SaveInventoryIfDirty();

		// The client ignores everything after this.
		SendPacket([ticketId](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::SwitchNode);
				packet << io::write<uint64>(ticketId);
				packet.Finish();
			});

		CharacterTransit transit;
		transit.movement = m_character->GetMovementInfo();
		transit.standState = static_cast<uint8>(m_character->GetStandState());
		VigorTracker& vigor = m_character->GetVigor();
		transit.vigor = vigor.GetMax() > 0.0f ? vigor.GetCurrent(GetAsyncTimeMs()) : -1.0f;
		const BreathTracker& breath = m_character->GetBreath();
		transit.breath = breath.GetCurrent(GetAsyncTimeMs()) / breath.GetMax();

		LeaveWorldInstance(auth::world_left_reason::ShardChange, [this, guid, &transit]()
			{
				m_connector.SendCharacterTransit(guid, m_ordersSeen, transit);
			});
	}

	void Player::OnServiceUsed(const uint64 objectGuid)
	{
		m_lastServiceGuid = objectGuid;
		m_lastServiceTime = GetAsyncTimeMs();
	}

	void Player::BeginMapTransfer(const uint32 mapId, const Vector3& position, const Radian& facing, const bool landsSafely, std::function<void()> onDeparture)
	{
		if (const auto number = m_departure.Ask({ mapId, position, facing, landsSafely, std::move(onDeparture) }))
		{
			m_connector.SendTeleportRequest(m_character->GetGuid(), *number, mapId, position, facing, landsSafely);
		}
	}

	void Player::OnMapTransferAnswered(const uint32 number, const bool isGranted)
	{
		const std::optional<MapDeparture::Target> target = m_departure.OnAnswer(number, isGranted);
		if (!target)
		{
			return;
		}

		if (target->onDeparture)
		{
			target->onDeparture();
		}

		// A cutscene belongs to the place the character stood at, and a glide ends with the map.
		EndCutscene(cutscene_end_reason::Cancelled);
		m_glideValidator.End();
		m_character->EndGlide();

		// Save inventory before teleporting to a different map
		SaveInventoryIfDirty();

		// Send transfer pending state. This will show up the loading screen at the client side. The realm
		// knows already where our character should be sent to
		SendPacket([map = target->map](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::TransferPending);
				packet << io::write<uint32>(map);
				packet.Finish();
			});

		// Leaving commits the pending teleport request
		LeaveWorldInstance(auth::world_left_reason::Teleport);
	}

	void Player::SaveInventoryIfDirty()
	{
		if (m_inventoryRepo && m_character->GetInventory().IsDirty())
		{
			m_character->GetInventory().SaveToRepository();
		}
	}

	void Player::LeaveWorldInstance(const auth::WorldLeftReason reason, const std::function<void()>& beforeReport)
	{
		const uint64 guid = m_character->GetGuid();

		// No longer watch tile
		VisibilityTile& tile = m_worldInstance->GetGrid().RequireTile(GetTileIndex());
		tile.GetWatchers().remove(this);

		// Remove the character from the world (this will save the character)
		m_worldInstance->RemoveGameObject(*m_character);

		// Notify realm that our character left this world instance
		if (beforeReport)
		{
			beforeReport();
		}
		m_connector.NotifyWorldInstanceLeft(guid, reason);

		// Destroy player instance
		m_character.reset();
		m_manager.RemovePlayer(shared_from_this());
	}

	void Player::OnLevelUp(uint32 newLevel, int32 healthDiff, int32 manaDiff, const std::array<int32, MaxAttributes>& attributeDiffs, int32 talentPoints, int32 attributePoints)
	{
		// One (attribute id, gain) pair per defined attribute, in attribute id order
		std::vector<std::pair<uint8, int32>> attributeGains;
		for (const auto& attribute : m_project.attributes.getTemplates().entry())
		{
			if (attribute.id() < MaxAttributes)
			{
				attributeGains.emplace_back(static_cast<uint8>(attribute.id()), attributeDiffs[attribute.id()]);
			}
		}
		std::sort(attributeGains.begin(), attributeGains.end());

		SendPacket([newLevel, healthDiff, manaDiff, &attributeGains, talentPoints, attributePoints](game::OutgoingPacket& packet) {
			packet.Start(game::realm_client_packet::LevelUp);
			packet
				<< io::write<uint8>(newLevel)
				<< io::write<int32>(healthDiff)
				<< io::write<int32>(manaDiff)
				<< io::write<int32>(talentPoints)
				<< io::write<int32>(attributePoints)
				<< io::write<uint8>(attributeGains.size());
			for (const auto& [attributeId, gain] : attributeGains)
			{
				packet << io::write<uint8>(attributeId) << io::write<int32>(gain);
			}
			packet.Finish();
			});

		// Save character due to levelup
		SaveCharacterData();
	}

	void Player::OnSpellModChanged(SpellModType type, uint8 effectIndex, SpellModOp op, int32 value)
	{
		SendPacket([type, effectIndex, op, value](game::OutgoingPacket& packet) {
			packet.Start(game::realm_client_packet::SpellModChanged);
			packet
				<< io::write<uint8>(static_cast<uint8>(type))
				<< io::write<uint8>(effectIndex)
				<< io::write<uint8>(static_cast<uint8>(op))
				<< io::write<int32>(value);
			packet.Finish();
		});
	}

	void Player::OnQuestKillCredit(const proto::QuestEntry& quest, uint64 guid, uint32 entry, uint32 count, uint32 maxCount)
	{
		SendPacket([&quest, guid, entry, count, maxCount](game::OutgoingPacket& packet) {
			packet.Start(game::realm_client_packet::QuestUpdateAddKill);
			packet
				<< io::write<uint32>(quest.id())
				<< io::write<uint32>(entry)
				<< io::write<uint32>(count)
				<< io::write<uint32>(maxCount)
				<< io::write<uint64>(guid);
			packet.Finish();
			});
	}

	void Player::OnQuestItemCredit(const proto::QuestEntry& quest, uint32 entry, uint32 count, uint32 maxCount)
	{
		SendPacket([&quest, entry, count, maxCount](game::OutgoingPacket& packet) {
			packet.Start(game::realm_client_packet::QuestUpdateAddItem);
			packet
				<< io::write<uint32>(quest.id())
				<< io::write<uint32>(entry)
				<< io::write<uint32>(count)
				<< io::write<uint32>(maxCount);
			packet.Finish();
			});
	}

	void Player::OnQuestObjectRequirementMet(const uint32 questId)
	{
		// The player just satisfied the object-use requirement for a specific world object.
		// Refresh the interactability of all nearby objects gated on this quest so the client
		// removes the use cursor immediately.
		RefreshQuestObjectInteractability(questId);
	}

	void Player::OnQuestDataChanged(uint32 questId, const QuestStatusData& data)
	{
		// Send quest data packet to realm server so that it will be persisted in the database
		m_connector.SendQuestData(m_character->GetGuid(), questId, data);

		// Refresh world object interactability whenever the quest status changes.
		// - Complete: objects become non-interactable (all objectives satisfied).
		// - Incomplete: objects become interactable again (e.g. quest items removed from inventory).
		// In both cases, PrepareDynamicFieldsFor re-evaluates IsUsable per object and sends
		// an UpdateObject packet with the correct DynamicObjectFlags to the client.
		if (data.status == quest_status::Complete || data.status == quest_status::Incomplete)
		{
			RefreshQuestObjectInteractability(questId);
		}

		if (data.status == quest_status::Complete)
		{
			SendPacket([&questId](game::OutgoingPacket& packet) {
				packet.Start(game::realm_client_packet::QuestUpdateComplete);
				packet
					<< io::write<uint32>(questId);
				packet.Finish();
				});
		}
	}

	void Player::OnQuestCompleted(uint64 questgiverGuid, uint32 questId, uint32 rewardedXp, uint32 rewardMoney)
	{
		SendPacket([&questgiverGuid, questId, rewardedXp, rewardMoney](game::OutgoingPacket& packet) {
			packet.Start(game::realm_client_packet::QuestGiverQuestComplete);
			packet
				<< io::write<uint64>(questgiverGuid)
				<< io::write<uint32>(questId)
				<< io::write<uint32>(rewardedXp)
				<< io::write<uint32>(rewardMoney);
			packet.Finish();
			});

		// Save character due to quest data change
		SaveCharacterData();
	}

	void Player::OnItemAdded(uint16 slot, uint16 amount, bool wasLooted, bool wasCreated)
	{
		if (std::shared_ptr<GameItemS> inst = m_character->GetInventory().GetItemAtSlot(slot))
		{
			const InventorySlot invSlot = InventorySlot::FromAbsolute(slot);
			const uint8 bag = invSlot.GetBag();
			const uint8 subslot = invSlot.GetSlot();
			const auto totalCount = m_character->GetInventory().GetItemCount(inst->GetEntry().id());

			SendPacket([bag, subslot, amount, totalCount, &inst, wasLooted, wasCreated, this](game::OutgoingPacket& packet) {
				packet.Start(game::realm_client_packet::ItemPushResult);
				packet
					<< io::write<uint64>(GetCharacterGuid())
					<< io::write<uint8>(wasLooted ? 1 : 0)
					<< io::write<uint8>(wasCreated ? 1 : 0)
					<< io::write<uint8>(bag)
					<< io::write<uint8>(subslot)
					<< io::write<uint32>(inst->GetEntry().id())
					<< io::write<uint16>(amount)
					<< io::write<uint16>(totalCount);
				packet.Finish();
				});

			if (wasCreated)
			{
				NotifyGroupOfCreatedItem(inst->GetEntry().id(), amount);
			}
		}
	}

	void Player::NotifyGroupOfCreatedItem(const uint32 itemId, const uint16 amount)
	{
		const uint64 groupId = m_character->GetGroupId();
		if (groupId == 0)
		{
			return;
		}

		// Bag and slot belong to the creator's inventory and total count is not known for others,
		// so they are sent as invalid markers - the client never uses them for other players.
		m_character->ForEachSubscriberInSight([this, groupId, itemId, amount](TileSubscriber& subscriber)
		{
			if (!subscriber.GetGameUnit().IsPlayer())
			{
				return;
			}

			GamePlayerS& other = subscriber.GetGameUnit().AsPlayer();
			if (!ShouldNotifyOfCreatedItem(m_character->GetGuid(), groupId, other.GetGuid(), other.GetGroupId()))
			{
				return;
			}

			const std::shared_ptr<Player> member = m_manager.GetPlayerByCharacterGuid(other.GetGuid());
			if (!member)
			{
				return;
			}

			const uint64 creatorGuid = GetCharacterGuid();
			member->SendPacket([creatorGuid, itemId, amount](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::ItemPushResult);
				packet
					<< io::write<uint64>(creatorGuid)
					<< io::write<uint8>(0)
					<< io::write<uint8>(1)
					<< io::write<uint8>(0xFF)
					<< io::write<uint8>(0xFF)
					<< io::write<uint32>(itemId)
					<< io::write<uint16>(amount)
					<< io::write<uint16>(0);
				packet.Finish();
			});
		});
	}

	void Player::OnObjectLoot()
	{
		std::shared_ptr<GameObjectS> lootObject = m_character->GetLootObject();
		if (!lootObject)
		{
			return;
		}

		std::shared_ptr<LootInstance> loot = lootObject->GetLoot();
		if (!loot)
		{
			SendPacket([&lootObject](game::OutgoingPacket& packet)
				{
					packet.Start(game::realm_client_packet::LootResponse);
					packet
						<< io::write<uint64>(lootObject->GetGuid())
						<< io::write<uint8>(loot_type::None)
						<< io::write<uint8>(loot_error::Locked);
					packet.Finish();
				});
			return;
		}

		// While it is somebody else's turn, a party member may still open the corpse for what the party
		// shares: an item to roll on (opening starts the roll), gold (split anyway), or - as loot master -
		// an item to hand out. Only a corpse holding nothing but the other member's items is refused.
		const uint64 roundRobinLooter = loot->GetRoundRobinLooter();
		if (roundRobinLooter != 0 && roundRobinLooter != m_character->GetGuid() && !loot->ContainsLootFor(m_character->GetGuid()))
		{
			bool hasItemsForDesignatedLooter = false;
			for (const auto& item : loot->GetItems())
			{
				if (!item.isLooted && !item.needsGroupRoll && !item.needsMasterAssignment)
				{
					hasItemsForDesignatedLooter = true;
					break;
				}
			}

			if (hasItemsForDesignatedLooter)
			{
				SendPacket([&lootObject](game::OutgoingPacket& packet)
					{
						packet.Start(game::realm_client_packet::LootResponse);
						packet
							<< io::write<uint64>(lootObject->GetGuid())
							<< io::write<uint8>(loot_type::None)
							<< io::write<uint8>(loot_error::Locked);
						packet.Finish();
					});
				return;
			}
		}

		OpenLootDialog(loot, lootObject);
	}

	void Player::OnRootChanged(bool applied, uint32 ackId)
	{
		SendPacket([applied, ackId](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::MoveRoot);
				packet
					<< io::write<uint32>(ackId)
					<< io::write<uint8>(applied);
				packet.Finish();
			});
	}

	void Player::OnStunChanged(bool applied, uint32 ackId)
	{
		SendPacket([applied, ackId](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::MoveStun);
				packet
					<< io::write<uint32>(ackId)
					<< io::write<uint8>(applied);
				packet.Finish();
			});
	}

	void Player::OnSleepChanged(bool applied, uint32 ackId)
	{
		SendPacket([applied, ackId](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::MoveSleep);
				packet
					<< io::write<uint32>(ackId)
					<< io::write<uint8>(applied);
				packet.Finish();
			});
	}

	void Player::OnFearChanged(bool applied, uint32 ackId)
	{
		SendPacket([applied, ackId](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::MoveFear);
				packet
					<< io::write<uint32>(ackId)
					<< io::write<uint8>(applied);
				packet.Finish();
			});
	}

	void Player::OnDisorientChanged(bool applied, uint32 ackId)
	{
		SendPacket([applied, ackId](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::MoveDisorient);
				packet
					<< io::write<uint32>(ackId)
					<< io::write<uint8>(applied);
				packet.Finish();
			});
	}

	void Player::OnPendingCharge(const float speed, const uint32 ackId)
	{
		SendPacket([speed, ackId](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::MoveCharge);
				packet
					<< io::write<uint32>(ackId)
					<< io::write<float>(speed);
				packet.Finish();
			});
	}

	void Player::OnProficiencyChanged(const uint32 proficiencyId, const bool added)
	{
		DLOG("Player " << m_character->GetName() << (added ? " gained" : " lost") << " proficiency " << proficiencyId);

		SendPacket([proficiencyId, added](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::SetProficiency);
				packet
					<< io::write<uint32>(proficiencyId)
					<< io::write<uint8>(added ? 1 : 0);
				packet.Finish();
			});
	}

	void Player::OnStealthDetected(const uint64 detectorGuid)
	{
		SendPacket([detectorGuid](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::StealthDetected);
				packet << io::write_packed_guid(detectorGuid);
				packet.Finish();
			});
	}

	void Player::SendPlaySound(const uint32 soundId)
	{
		SendPacket([soundId](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::PlaySoundById);
				packet
					<< io::write<uint32>(soundId)
					<< io::write<uint8>(game::play_sound_source::None);
				packet.Finish();
			});
	}

	void Player::SendPlaySound(const uint32 soundId, const Vector3& position)
	{
		SendPacket([soundId, &position](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::PlaySoundById);
				packet
					<< io::write<uint32>(soundId)
					<< io::write<uint8>(game::play_sound_source::Position)
					<< io::write<float>(position.x)
					<< io::write<float>(position.y)
					<< io::write<float>(position.z);
				packet.Finish();
			});
	}

	void Player::SendPlaySound(const uint32 soundId, const uint64 sourceGuid, const Vector3& position)
	{
		SendPacket([soundId, sourceGuid, &position](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::PlaySoundById);
				packet
					<< io::write<uint32>(soundId)
					<< io::write<uint8>(game::play_sound_source::Unit)
					<< io::write_packed_guid(sourceGuid)
					<< io::write<float>(position.x)
					<< io::write<float>(position.y)
					<< io::write<float>(position.z);
				packet.Finish();
			});
	}

	void Player::SendGameTimeInfo() const
	{
		if (!m_worldInstance)
		{
			WLOG("No world instance found when sending game time info");
			return;
		}

		// Get the current game time from the world instance
		const auto& gameTime = m_worldInstance->GetGameTime();
		
		SendPacket([&gameTime](game::OutgoingPacket& packet)
		{
			packet.Start(game::realm_client_packet::GameTimeInfo);
			packet
				<< io::write<uint64>(gameTime.GetTime())
				<< io::write<float>(gameTime.GetTimeSpeed())
				<< io::write<uint32>(0);
			packet.Finish();
		});
		
		DLOG("Sent game time to player: " << gameTime.GetTimeString() << " (speed: " << gameTime.GetTimeSpeed() << "x)");
	}

	void Player::SendInventoryError(InventoryChangeFailure error) const
	{
		SendPacket([error](game::OutgoingPacket& packet)
		{
			packet.Start(game::realm_client_packet::InventoryError);
			packet << io::write<uint8>(static_cast<uint8>(error));
			packet.Finish();
		});
	}

	void Player::OnTimePlayedRequest(uint16 opCode, uint32 size, io::Reader& contentReader)
	{
		// Get the current time played in seconds
		const uint32 timePlayed = GetTimePlayed();
		
		// Send the response back to the client
		SendPacket([timePlayed](game::OutgoingPacket& packet)
		{
			packet.Start(game::realm_client_packet::TimePlayedResponse);
			packet << io::write<uint32>(timePlayed);
			packet.Finish();
		});
		
		DLOG("Sent time played to player: " << timePlayed << " seconds");
	}

	void Player::OnPingNode(uint16 opCode, uint32 size, io::Reader& contentReader)
	{
		uint32 sequence = 0;
		if (!(contentReader >> io::read<uint32>(sequence)))
		{
			ELOG("Failed to read PingNode packet!");
			return;
		}

		SendPacket([sequence](game::OutgoingPacket& packet)
		{
			game::WritePing(packet, game::realm_client_packet::Pong, sequence);
		});
	}

	void Player::SendTimeSyncRequest()
	{
		// Increment the time sync index
		++m_timeSyncIndex;

		// Send the time sync request packet to the client
		SendPacket([this](game::OutgoingPacket& packet)
		{
			packet.Start(game::realm_client_packet::TimeSyncRequest);
			packet << io::write<uint32>(m_timeSyncIndex);
			packet.Finish();
		});

		DLOG("Sent time sync request to player with index: " << m_timeSyncIndex);
	}

	void Player::OnTimeSyncResponse(uint16 opCode, uint32 size, io::Reader& contentReader)
	{
		uint32 syncIndex;
		GameTime clientTimestamp;

		if (!(contentReader >> io::read<uint32>(syncIndex) >> io::read<GameTime>(clientTimestamp)))
		{
			ELOG("Failed to read TimeSyncResponse packet!");
			return;
		}

		// Verify that this response matches our current request
		if (syncIndex != m_timeSyncIndex)
		{
			WLOG("Received TimeSyncResponse with wrong index. Expected: " << m_timeSyncIndex << ", Received: " << syncIndex);
			return;
		}

		// Record the server timestamp when we received this response
		const GameTime serverTimestamp = GetAsyncTimeMs();

		// Calculate the time offset: client time - server time
		m_timeOffset = static_cast<int64>(clientTimestamp) - static_cast<int64>(serverTimestamp);

		// Store the timestamps
		m_clientTimestamp = clientTimestamp;
		m_serverTimestamp = serverTimestamp;
		m_hasReceivedTimeSyncResponse = true;

		DLOG("Received TimeSyncResponse - Index: " << syncIndex 
			<< ", Client Time: " << clientTimestamp 
			<< ", Server Time: " << serverTimestamp 
			<< ", Offset: " << m_timeOffset);

		// Schedule the next time sync request (every 2 minutes)
		m_timeSyncTimer.SetEnd(GetAsyncTimeMs() + constants::OneMinute * 2);
	}

	GameTime Player::ClientToServerTime(GameTime clientTimestamp) const
	{
		if (!m_hasReceivedTimeSyncResponse)
		{
			// If we haven't received a time sync response yet, just return the client timestamp as-is
			return clientTimestamp;
		}

		// Convert client time to server time: client_time - offset = server_time
		return clientTimestamp - m_timeOffset;
	}

	GameTime Player::ServerToClientTime(GameTime serverTimestamp) const
	{
		if (!m_hasReceivedTimeSyncResponse)
		{
			// If we haven't received a time sync response yet, just return the server timestamp as-is
			return serverTimestamp;
		}

		// Convert server time to client time: server_time + offset = client_time
		return serverTimestamp + m_timeOffset;
	}
}
