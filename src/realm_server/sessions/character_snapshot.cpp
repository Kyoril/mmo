// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "character_snapshot.h"

#include "character_spell_cache.h"

#include "game_server/character_data.h"
#include "game_server/objects/game_player_s.h"

namespace mmo
{
	void ApplyCharacterSnapshot(CharacterData& data, const GamePlayerS& character, const uint32 timePlayed)
	{
		data.level = static_cast<uint8>(character.GetLevel());
		data.xp = character.Get<uint32>(object_fields::Xp);
		data.hp = character.GetHealth();
		data.maxHp = character.GetMaxHealth();
		data.mana = character.Get<uint32>(object_fields::Mana);
		data.maxMana = character.Get<uint32>(object_fields::MaxMana);
		data.rage = character.Get<uint32>(object_fields::Rage);
		data.maxRage = character.Get<uint32>(object_fields::MaxRage);
		data.energy = character.Get<uint32>(object_fields::Energy);
		data.maxEnergy = character.Get<uint32>(object_fields::MaxEnergy);
		data.money = character.Get<uint32>(object_fields::Money);

		data.knownClasses = character.GetKnownClasses();
		data.tradeSkills = character.GetTradeSkills().GetAll();
		data.spellIds = CollectCachedSpellIds(character);

		data.position = character.GetPosition();
		data.facing = character.GetFacing();
		data.bindMap = character.GetBindMap();
		data.bindPosition = character.GetBindPosition();
		data.bindFacing = character.GetBindFacing();

		// Items are also persisted separately; the next world node starts from this copy.
		data.items = character.GetInventory().GetItemData();

		data.auras = character.GetDeserializedAuras();
		data.cooldowns = character.GetDeserializedCooldowns();

		data.bankBagSlotCount = character.GetBankBagSlotCount();
		data.extraBagSlotCount = character.GetExtraBagSlotCount();
		data.realmBagSlotCount = character.GetRealmBagSlotCount();
		data.lootToRealmBags = character.IsLootToRealmBags();

		const auto& knownEmotes = character.GetKnownEmoteIds();
		data.emoteIds.assign(knownEmotes.begin(), knownEmotes.end());
		data.moodEmote = character.Get<uint32>(object_fields::MoodEmote);
		data.idlePoseEmote = character.Get<uint32>(object_fields::IdlePoseEmote);
		data.sitPoseEmote = character.Get<uint32>(object_fields::SitPoseEmote);
		data.sleepPoseEmote = character.Get<uint32>(object_fields::SleepPoseEmote);

		// The next node adds its own session to this, and a zero would play the intro again.
		data.timePlayed = timePlayed;
	}
}
