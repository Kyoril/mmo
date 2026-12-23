// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// Fixture for tests that play the game data as it is shipped: the real spells, creatures, factions,
// classes, races, items and pets from data/editor, in a world without map files. The data comes from
// the data submodule, which the Linux gate does not copy: start a case with REQUIRE_REAL_DATA() and it
// skips there (WARN) instead of failing.

#pragma once

#include "catch.hpp"
#include "persistent_pet_fixture.h"

#include "game_protocol/game_incoming_packet.h"
#include "game_server/spells/aura_container.h"
#include "game_server/world/tile_subscriber.h"
#include "game_server/world/visibility_grid.h"
#include "game_server/world/visibility_tile.h"

#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <sstream>
#include <string>

namespace mmo::real_data
{
	constexpr uint32 Mage = 0;
	constexpr uint32 Warrior = 1;
	constexpr uint32 Cleric = 2;
	constexpr uint32 Acolyte = 3;
	constexpr uint32 Scout = 4;

	constexpr uint32 HumanRaceId = 0;
	constexpr uint32 HumanPlayerTemplate = 0;

	// Creatures (data/editor units.data)
	constexpr uint32 GuardUnitId = 4;
	constexpr uint32 ForestBanditUnitId = 37;
	constexpr uint32 TrainingDummyUnitId = 40;

	inline std::filesystem::path EditorDataDir()
	{
		return std::filesystem::path(MMO_TEST_EDITOR_DATA_DIR);
	}

	/// Replaces the entries of a manager by the ones of a data file.
	template<typename Manager>
	bool LoadManager(Manager& manager, const char* fileName)
	{
		std::ifstream file(EditorDataDir() / fileName, std::ios::binary);
		if (!file)
		{
			return false;
		}

		// Read at once: protobuf parses from memory much faster than from a file stream in a debug build.
		std::istringstream content{ std::string{ std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() } };
		manager.clear();
		return manager.load(content);
	}

	/// A client near the caster that records which spells and channels it is told about.
	struct CastPacketLog final : TileSubscriber
	{
		explicit CastPacketLog(GameUnitS& unit)
			: unit(unit)
		{
			TileIndex2D index;
			VisibilityGrid& grid = unit.GetWorldInstance()->GetGrid();
			grid.GetTilePosition(unit.GetPosition(), index[0], index[1]);
			tile = &grid.RequireTile(index);
			tile->GetWatchers().add(this);
		}

		~CastPacketLog() override
		{
			tile->GetWatchers().remove(this);
		}

		GameUnitS& GetGameUnit() const override { return unit; }
		void NotifyObjectsUpdated(const std::vector<GameObjectS*>&) override {}
		void NotifyObjectsSpawned(const std::vector<GameObjectS*>&, game::spawn_reason::Type) override {}
		void NotifyObjectsDespawned(const std::vector<GameObjectS*>&, game::despawn_reason::Type) override {}
		GameTime ClientToServerTime(const GameTime clientTimestamp) const override { return clientTimestamp; }
		GameTime ServerToClientTime(const GameTime serverTimestamp) const override { return serverTimestamp; }
		bool HasReceivedTimeSyncResponse() const override { return true; }
		bool IsObjectKnown(uint64) const override { return true; }

		void SendPacket(game::Protocol::OutgoingPacket&, const std::vector<char>& buffer, bool) override
		{
			io::MemorySource source(buffer.data(), buffer.data() + buffer.size());
			game::IncomingPacket packet;
			REQUIRE(game::IncomingPacket::Start(packet, source) == receive_state::Complete);

			uint64 caster = 0;
			switch (packet.GetId())
			{
			case game::realm_client_packet::SpellGo:
			{
				uint32 spellId = 0;
				REQUIRE((packet >> io::read_packed_guid(caster) >> io::read<uint32>(spellId)));
				spellsGone.push_back(spellId);
				break;
			}

			case game::realm_client_packet::SpellFailure:
				++failures;
				break;

			case game::realm_client_packet::ChannelStart:
				++channelStarts;
				break;

			case game::realm_client_packet::ChannelUpdate:
				++channelEnds;
				break;

			default:
				break;
			}
		}

		uint32 CountGone(const uint32 spellId) const
		{
			return static_cast<uint32>(std::count(spellsGone.begin(), spellsGone.end(), spellId));
		}

		GameUnitS& unit;
		VisibilityTile* tile = nullptr;
		std::vector<uint32> spellsGone;
		uint32 failures = 0;
		uint32 channelStarts = 0;
		uint32 channelEnds = 0;
	};

	struct RealDataFixture : pet_tests::PersistentPetFixture
	{
		~RealDataFixture()
		{
			// A triggered cast that is still queued shares ownership of its caster. Left in the queue it
			// would free the caster after the project it refers to.
			io.restart();
			io.poll();
		}

		/// Replaces the test data by the shipped data.
		/// @returns False if the data submodule is not there.
		bool LoadRealData()
		{
			if (!std::filesystem::is_regular_file(EditorDataDir() / "spells.data"))
			{
				return false;
			}

			REQUIRE(LoadManager(project.spells, "spells.data"));
			REQUIRE(LoadManager(project.ranges, "ranges.data"));
			REQUIRE(LoadManager(project.units, "units.data"));
			REQUIRE(LoadManager(project.unitClasses, "unit_classes.data"));
			REQUIRE(LoadManager(project.factions, "factions.data"));
			REQUIRE(LoadManager(project.factionTemplates, "faction_templates.data"));
			REQUIRE(LoadManager(project.attributes, "attributes.data"));
			REQUIRE(LoadManager(project.classes, "classes.data"));
			REQUIRE(LoadManager(project.races, "races.data"));
			REQUIRE(LoadManager(project.items, "items.data"));
			REQUIRE(LoadManager(project.pets, "pets.data"));

			// Entries of the replaced test data
			mainClass = otherClass = nullptr;
			raceEntry = nullptr;
			impUnit = boarUnit = rockUnit = nullptr;
			impPet = beastPet = scholarPet = nullptr;

			// Nothing crits or is dodged by chance; a test that needs it asks for it.
			SetSpellCrits(false);
			project.combatSettings.set_base_dodge_chance(0.0f);
			return true;
		}

		void SetSpellCrits(const bool always)
		{
			// Below zero, because the attributes of the class add to it
			const float chance = always ? 100.0f : -100.0f;
			project.combatSettings.set_spell_default_crit_chance(chance);
			project.combatSettings.set_spell_weapon_default_crit_chance(chance);
		}

		proto::SpellEntry& Spell(const uint32 id)
		{
			auto* spell = project.spells.getById(id);
			INFO("spell " << id);
			REQUIRE(spell);
			return *spell;
		}

		/// Lets spells run faster: cast time, duration and tick interval are divided.
		void SpeedUp(const std::initializer_list<uint32> spellIds, const uint32 factor)
		{
			for (const uint32 id : spellIds)
			{
				proto::SpellEntry& spell = Spell(id);
				spell.set_casttime(spell.casttime() / factor);
				spell.set_duration(spell.duration() / factor);
				for (auto& effect : *spell.mutable_effects())
				{
					effect.set_amplitude(effect.amplitude() / factor);
				}
			}
		}

		/// A human player character of a class, facing +X, where the creatures are spawned.
		std::shared_ptr<GamePlayerS> SpawnCharacter(const uint32 classId, const uint32 level = 10, const Vector3& position = Vector3(0.0f, 0.0f, 0.0f))
		{
			const auto* classEntry = project.classes.getById(classId);
			const auto* race = project.races.getById(HumanRaceId);
			REQUIRE(classEntry);
			REQUIRE(race);

			auto player = std::make_shared<GamePlayerS>(project, timers);
			player->Initialize();
			player->Set<uint64>(object_fields::Guid, nextPlayerGuid++, false);

			CharacterClassData classData;
			classData.classId = classId;
			classData.classLevel = level;
			player->SetKnownClasses({ classData });
			player->SetClass(*classEntry);
			player->SetRace(*race);
			player->SetLevel(level);
			player->Set<uint32>(object_fields::FactionTemplate, HumanPlayerTemplate);
			player->Relocate(position, Radian(0.0f));
			player->SetPlayerWatcher(&watcher);
			world->AddGameObject(*player);
			player->Set<uint32>(object_fields::Health, player->GetMaxHealth());
			objects.push_back(player);
			return player;
		}

		std::shared_ptr<GameCreatureS> Spawn(const uint32 unitId, const Vector3& position)
		{
			const auto* entry = project.units.getById(unitId);
			REQUIRE(entry);
			auto creature = SpawnCreature(*entry, position);
			objects.push_back(creature);
			return creature;
		}

		static void RestorePower(GamePlayerS& player)
		{
			for (const uint32 power : { power_type::Mana, power_type::Rage, power_type::Energy })
			{
				player.Set<int32>(object_fields::MaxMana + power, 1000);
				player.Set<int32>(object_fields::Mana + power, 1000);
			}
		}

		/// Casts with full power and fresh cooldowns, facing the target.
		SpellCastResult TryCast(GamePlayerS& caster, const uint32 spellId, const GameUnitS* target, const uint32 castTime = 0)
		{
			RestorePower(caster);
			if (target && target != &caster)
			{
				caster.SetFacing(caster.GetAngle(*target));
			}
			return CastAt(caster, spellId, target, castTime);
		}

		void Cast(GamePlayerS& caster, const uint32 spellId, const GameUnitS* target, const uint32 castTime = 0)
		{
			INFO("spell " << spellId);
			REQUIRE(TryCast(caster, spellId, target, castTime) == spell_cast_result::CastOkay);
		}

		/// Casts and waits for the aura the spell leaves on the target.
		void Afflict(GamePlayerS& caster, const uint32 spellId, const GameUnitS& target)
		{
			Cast(caster, spellId, &target);
			INFO("spell " << spellId);
			REQUIRE(RunUntil([&] { return target.HasAuraSpell(spellId); }));
		}

		/// Runs the deferred (triggered) casts. Only for checking that something did not happen.
		void Settle()
		{
			RunFor(std::chrono::milliseconds(50));
		}

		std::vector<GameCreatureS*> CreaturesOf(const GameUnitS& owner, const uint32 unitId) const
		{
			std::vector<GameCreatureS*> result;
			world->ForEachObject([&](GameObjectS& object)
				{
					if (object.IsUnit() && !object.IsPlayer() && object.Get<uint32>(object_fields::Entry) == unitId &&
						&object.AsUnit().GetTopOwner() == &owner)
					{
						result.push_back(static_cast<GameCreatureS*>(&object));
					}
					return true;
				});
			return result;
		}

		static const AuraContainer* FindAura(const GameUnitS& unit, const uint32 spellId)
		{
			const AuraContainer* found = nullptr;
			unit.ForEachAura([&found, spellId](const AuraContainer& aura)
				{
					if (aura.GetSpellId() == spellId)
					{
						found = &aura;
					}
				});
			return found;
		}

	private:
		/// Keeps the characters and creatures alive until the last poll of the destructor: the world only
		/// points to its objects, and it is still updated there.
		std::vector<std::shared_ptr<GameObjectS>> objects;
	};
}

#define REQUIRE_REAL_DATA() \
	if (!LoadRealData()) \
	{ \
		WARN("Skipped: editor data not found at " << mmo::real_data::EditorDataDir().string()); \
		return; \
	}
