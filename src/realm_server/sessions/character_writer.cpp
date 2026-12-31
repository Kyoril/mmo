// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "character_writer.h"

#include "game_server/objects/game_player_s.h"
#include "proto_data/project.h"

#include <ctime>
#include <utility>

namespace mmo
{
	namespace
	{
		/// The classes of a character whose list of them is empty: the one it plays.
		std::vector<CharacterClassData> MakeActiveClass(const GamePlayerS& player)
		{
			CharacterClassData active;
			active.classId = player.Get<uint32>(object_fields::Class);
			active.classLevel = 1;
			for (uint32 i = 0; i < active.attributePointsSpent.size(); ++i)
			{
				active.attributePointsSpent[i] = player.GetAttributePointsByAttribute(i);
			}
			active.attributeLayout = player.GetAttributeLayout();
			for (const auto& [talentId, rank] : player.GetTalents())
			{
				active.talentRanks[talentId] = static_cast<uint8>(rank);
			}
			return { std::move(active) };
		}

		CharacterSave MakeSave(const uint32 map, const uint32 timePlayed, const GamePlayerS& player)
		{
			CharacterSave save;
			save.map = map;
			save.position = player.GetMovementInfo().position;
			save.facing = player.GetMovementInfo().facing;
			save.level = player.Get<uint32>(object_fields::Level);
			save.xp = player.Get<uint32>(object_fields::Xp);
			save.health = player.Get<uint32>(object_fields::Health);
			save.mana = player.Get<uint32>(object_fields::Mana);
			save.rage = player.Get<uint32>(object_fields::Rage);
			save.energy = player.Get<uint32>(object_fields::Energy);
			save.money = player.Get<uint32>(object_fields::Money);
			save.bankBagSlots = player.Get<uint32>(object_fields::BankBagSlotCount);
			save.extraBagSlots = player.Get<uint32>(object_fields::ExtraBagSlotCount);
			save.realmBagSlots = player.Get<uint32>(object_fields::RealmBagSlotCount);
			save.lootToRealmBags = player.IsLootToRealmBags();
			save.bindMap = player.GetBindMap();
			save.bindPosition = player.GetBindPosition();
			save.bindFacing = player.GetBindFacing();
			save.activeClass = player.Get<uint32>(object_fields::Class);
			save.timePlayed = timePlayed;
			save.moodEmote = player.Get<uint32>(object_fields::MoodEmote);
			save.idlePoseEmote = player.Get<uint32>(object_fields::IdlePoseEmote);
			save.sitPoseEmote = player.Get<uint32>(object_fields::SitPoseEmote);
			save.sleepPoseEmote = player.Get<uint32>(object_fields::SleepPoseEmote);

			// All known spells, also those of classes that are not active and therefore not in the spell book.
			const auto& spells = player.GetKnownSpellIds();
			save.spells.assign(spells.begin(), spells.end());
			const auto& emotes = player.GetKnownEmoteIds();
			save.emotes.assign(emotes.begin(), emotes.end());

			save.auras = player.GetDeserializedAuras();
			save.tradeSkills = player.GetTradeSkills().GetAll();

			// Cooldowns go on while the character is offline.
			const auto now = static_cast<GameTime>(std::time(nullptr));
			for (const auto& cooldown : player.GetDeserializedCooldowns())
			{
				save.cooldownEnds.emplace_back(cooldown.spellId, now + (cooldown.remainingMs + 999) / 1000);
			}
			return save;
		}
	}

	CharacterWriter::CharacterWriter(AsyncCharacterSaveDatabase& database, const proto::Project& project, TimerQueue& timers)
		: m_database(database)
		, m_project(project)
		, m_timers(timers)
	{
	}

	template <typename Method, typename... Args>
	void CharacterWriter::Request(const uint64 character, Done done, Method method, Args&&... args) const
	{
		const auto failed = [done]() { done(SaveResult::Failed); };
		m_database.asyncRequestKeyedOrFail(character, std::move(done), failed, method, std::forward<Args>(args)...);
	}

	bool CharacterWriter::WriteCharacter(const uint64 character, const uint64 session, io::Reader& content, Done done, const SeeCharacter& see) const
	{
		uint32 map = 0;
		InstanceId instance;
		uint32 timePlayed = 0;
		GamePlayerS player(m_project, m_timers);
		player.Initialize();
		if (!(content >> io::read<uint32>(map) >> instance >> io::read<uint32>(timePlayed) >> player))
		{
			return false;
		}

		CharacterSave save = MakeSave(map, timePlayed, player);
		if (see)
		{
			save.classes = see(map, instance, timePlayed, player);
		}
		if (save.classes.empty())
		{
			save.classes = player.GetKnownClasses();
		}
		if (save.classes.empty())
		{
			save.classes = MakeActiveClass(player);
		}

		Request(character, std::move(done), &ICharacterSaveDatabase::SaveCharacter, character, session, std::move(save));
		return true;
	}

	bool CharacterWriter::WriteQuest(const uint64 character, const uint64 session, io::Reader& content, Done done, const SeeQuest& see) const
	{
		uint32 quest = 0;
		QuestStatusData data;
		if (!(content >> io::read<uint32>(quest) >> data))
		{
			return false;
		}

		if (see)
		{
			see(quest, data);
		}
		Request(character, std::move(done), &ICharacterSaveDatabase::SetQuestData, character, session, quest, data);
		return true;
	}

	bool CharacterWriter::WriteInventory(const uint64 character, const uint64 session, io::Reader& content, Done done) const
	{
		uint16 count = 0;
		content >> io::read<uint16>(count);
		std::vector<ItemData> items;
		for (uint16 i = 0; i < count && content; ++i)
		{
			content >> items.emplace_back();
		}
		if (!content)
		{
			return false;
		}

		Request(character, std::move(done), &ICharacterSaveDatabase::SaveInventoryItems, character, session, std::move(items));
		return true;
	}

	bool CharacterWriter::WriteInventoryRemoval(const uint64 character, const uint64 session, io::Reader& content, Done done) const
	{
		uint16 count = 0;
		content >> io::read<uint16>(count);
		std::vector<uint16> slots;
		for (uint16 i = 0; i < count && content; ++i)
		{
			content >> io::read<uint16>(slots.emplace_back());
		}
		if (!content)
		{
			return false;
		}

		Request(character, std::move(done), &ICharacterSaveDatabase::DeleteInventoryItems, character, session, std::move(slots));
		return true;
	}
}
