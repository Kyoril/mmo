// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
// Mock implementations of the narrow realm database sub-interfaces.
// Header-only — include in test translation units only.

#pragma once

#include "realm_server/database.h"
#include <algorithm>
#include <optional>
#include <vector>
#include <string>
#include <map>
#include <set>
#include <stdexcept>

namespace mmo
{

// -----------------------------------------------------------------------
// MockGuildDatabase
// -----------------------------------------------------------------------

struct MockGuildDatabase : IGuildDatabase
{
    std::vector<GuildData> guildsToReturn;
    bool loadGuildsCalled = false;

    std::optional<uint64> lastCreateGuildId;
    std::string lastCreateGuildName;
    uint64 lastCreateGuildLeaderGuid = 0;

    std::vector<std::pair<uint64, uint64>> addedMembers; // (guildId, memberGuid)
    std::vector<std::pair<uint64, uint64>> removedMembers;
    std::optional<uint64> disbandedGuildId;
    std::optional<std::tuple<uint64, uint64, uint32>> lastRankChange; // (guild, member, rank)
    std::optional<std::pair<uint64, std::string>> lastMotd; // (guildId, motd)

    std::optional<std::vector<GuildData>> LoadGuilds() override
    {
        loadGuildsCalled = true;
        return guildsToReturn;
    }

    void CreateGuild(uint64 id, String name, uint64 leaderGuid,
        const std::vector<GuildRank>&, const std::vector<GuildMember>&) override
    {
        lastCreateGuildId = id;
        lastCreateGuildName = name;
        lastCreateGuildLeaderGuid = leaderGuid;
    }

    void AddGuildMember(uint64 guildId, uint64 memberGuid, uint32) override
    {
        addedMembers.emplace_back(guildId, memberGuid);
    }

    void RemoveGuildMember(uint64 guildId, uint64 memberGuid) override
    {
        removedMembers.emplace_back(guildId, memberGuid);
    }

    void DisbandGuild(uint64 guildId) override
    {
        disbandedGuildId = guildId;
    }

    void SetGuildMemberRank(uint64 guildId, uint64 memberGuid, uint32 rank) override
    {
        lastRankChange = { guildId, memberGuid, rank };
    }

    void SetGuildMotd(uint64 guildId, const String& motd) override
    {
        lastMotd = { guildId, motd };
    }
};

// -----------------------------------------------------------------------
// MockMOTDDatabase
// -----------------------------------------------------------------------

struct MockMOTDDatabase : IMOTDDatabase
{
    std::optional<String> motdToReturn;
    std::optional<std::string> lastSetMotd;

    std::optional<String> GetMessageOfTheDay() override
    {
        return motdToReturn;
    }

    void SetMessageOfTheDay(const std::string& motd) override
    {
        lastSetMotd = motd;
    }
};

// -----------------------------------------------------------------------
// MockPetDatabase
// -----------------------------------------------------------------------

struct MockPetDatabase : IPetDatabase
{
    /// The rows per character. Loading fails while loadFails is set.
    std::map<uint64, std::vector<PersistentPetData>> petsByCharacter;
    bool loadFails = false;

    /// The id the next created pet gets; 0 makes the creation fail.
    uint64 nextPetId = 1;

    struct SaveCall
    {
        uint64 characterId;
        std::vector<PersistentPetData> pets;
        std::vector<uint64> removedPetIds;
        uint64 session = 0;
        bool isComplete = false;
    };
    std::vector<SaveCall> saves;

    /// Indices (0-based, in call order) of SaveCharacterPets calls that fail. A failing call is
    /// recorded in saves.
    std::set<size_t> failingSaves;

    /// Whether they throw instead of saying so.
    bool isThrowing = false;
    std::vector<std::pair<uint64, PersistentPetData>> creations;
    std::vector<uint64> creationSessions;
    std::vector<uint64> deletedCharacters;

    std::optional<std::vector<PersistentPetData>> LoadCharacterPets(uint64 characterId) override
    {
        if (loadFails)
        {
            return std::nullopt;
        }

        const auto it = petsByCharacter.find(characterId);
        return it != petsByCharacter.end() ? it->second : std::vector<PersistentPetData>{};
    }

    SaveResult SaveCharacterPets(uint64 characterId, uint64 session, const std::vector<PersistentPetData>& pets, const std::vector<uint64>& removedPetIds, bool isComplete) override
    {
        saves.push_back({ characterId, pets, removedPetIds, session, isComplete });
        if (failingSaves.count(saves.size() - 1) != 0)
        {
            if (isThrowing)
            {
                throw std::runtime_error("save failed");
            }
            return SaveResult::Failed;
        }
        return SaveResult::Written;
    }

    uint64 CreateCharacterPet(uint64 characterId, uint64 session, const PersistentPetData& pet) override
    {
        creations.emplace_back(characterId, pet);
        creationSessions.push_back(session);
        if (nextPetId == 0)
        {
            return 0;
        }

        return nextPetId++;
    }

    void DeleteCharacterPets(uint64 characterId) override
    {
        deletedCharacters.push_back(characterId);
        petsByCharacter.erase(characterId);
    }
};

// -----------------------------------------------------------------------
// MockTutorialDatabase
// -----------------------------------------------------------------------

struct MockTutorialDatabase : ITutorialDatabase
{
    std::map<uint64, TutorialAccountData> accounts;
    bool loadFails = false;
    bool loadThrows = false;

    std::optional<TutorialAccountData> LoadTutorial(uint64 accountId) override
    {
        if (loadThrows)
        {
            throw std::runtime_error("load failed");
        }

        if (loadFails)
        {
            return std::nullopt;
        }

        const auto it = accounts.find(accountId);
        return it != accounts.end() ? it->second : TutorialAccountData{};
    }

    void SetTutorialEnabled(uint64 accountId, bool enabled) override
    {
        accounts[accountId].enabled = enabled;
    }

    void AddTutorialLesson(uint64 accountId, uint16 lessonId) override
    {
        auto& lessons = accounts[accountId].completedLessons;
        if (std::find(lessons.begin(), lessons.end(), lessonId) == lessons.end())
        {
            lessons.push_back(lessonId);
        }
    }

    void ResetTutorial(uint64 accountId) override
    {
        accounts[accountId] = TutorialAccountData{};
    }
};

} // namespace mmo
