#pragma once
#include "login_server/database.h"
#include <map>
#include <optional>
#include <string>
#include <tuple>

namespace mmo {

struct MockDatabase : IDatabase {
    std::optional<AccountData> accountData;
    std::optional<AccountCreationResult> accountCreateResult = AccountCreationResult::Success;
    std::optional<RealmCreationResult> realmCreateResult = RealmCreationResult::Success;
    bool setGmLevelResult = true;

    std::optional<RealmAuthData> realmAuthData;

    std::optional<AccountData> GetAccountDataByName(std::string) override { return accountData; }
    std::optional<RealmAuthData> GetRealmAuthData(std::string) override { return realmAuthData; }
    std::optional<std::tuple<uint64, std::string, uint8>> sessionKeyResult = std::nullopt;
    std::optional<std::tuple<uint64, std::string, uint8>> GetAccountSessionKey(std::string) override { return sessionKeyResult; }
    bool SetAccountGMLevel(std::string, uint8) override { return setGmLevelResult; }
    void PlayerLogin(uint64, const std::string&, const std::string&) override {}
    void PlayerLoginFailed(uint64, const std::string&) override {}
    void RealmLogin(uint32, const std::string&, const std::string&, const std::string&) override {}
    std::optional<AccountCreationResult> AccountCreate(const std::string&, const std::string&, const std::string&) override { return accountCreateResult; }
    std::optional<RealmCreationResult> RealmCreate(const std::string&, const std::string&, uint16, const std::string&, const std::string&) override { return realmCreateResult; }
    void BanAccountByName(const std::string&, const std::string&, const std::string&) override {}
    void UnbanAccountByName(const std::string&, const std::string&) override {}
    std::optional<AccountListParams> lastAccountListParams;
    AccountListResult GetAccountList(const AccountListParams& params) override { lastAccountListParams = params; return {}; }

    std::optional<uint64> deletedAccountId;
    std::string lastDeletedAccount;
    std::optional<uint64> DeleteAccount(const std::string& name) override { lastDeletedAccount = name; return deletedAccountId; }
    /// The entries after knownDeletion.
    std::vector<auth::AccountDeletion> accountDeletions;
    auth::AccountDeletionPosition knownDeletion;
    auth::AccountDeletionBatch GetAccountDeletions(const auth::AccountDeletionPosition& last, uint32) override
    {
        return last == knownDeletion ? auth::AccountDeletionBatch{ last, true, accountDeletions } : auth::AccountDeletionBatch{ last };
    }

    /// The registered realms by id.
    std::map<uint32, std::string> realmNames;
    bool DeleteRealm(uint32 realmId) override { return realmNames.erase(realmId) > 0; }
    std::pair<std::string, std::string> lastRealmPassword;
    bool SetRealmPassword(uint32 realmId, const std::string& s, const std::string& v) override { lastRealmPassword = { s, v }; return realmNames.contains(realmId); }
    std::optional<std::string> GetRealmNameById(uint32 realmId) override
    {
        const auto it = realmNames.find(realmId);
        return it != realmNames.end() ? std::optional(it->second) : std::nullopt;
    }
    std::vector<RealmListEntry> GetRealmList() override { return {}; }

    std::vector<FeatureDefinition> GetFeatures() override { return {}; }
    std::optional<uint32> CreateFeature(const std::string&, const std::string&) override { return std::nullopt; }
    bool DeleteFeature(uint32) override { return true; }
    std::optional<uint32> GetFeatureIdByName(const std::string&) override { return std::nullopt; }
    std::optional<uint64> GetAccountIdByName(const std::string&) override { return std::nullopt; }
    bool GrantFeature(uint32, const std::vector<uint64>&, const std::string&) override { return true; }
    bool RevokeFeature(uint32, const std::vector<uint64>&) override { return true; }
    std::vector<AccountFeature> GetActiveAccountFeatures(uint64) override { return {}; }
    bool SetRealmFeatureRequirement(uint32, uint32, bool, bool) override { return true; }
    bool RemoveRealmFeatureRequirement(uint32, uint32) override { return true; }
    std::vector<RealmFeatureRequirement> GetRealmFeatureRequirements(uint32) override { return {}; }
    std::optional<uint32> realmIdByName = std::nullopt;
    std::optional<uint32> GetRealmIdByName(const std::string&) override { return realmIdByName; }
    bool setRealmCapacityResult = true;
    std::optional<std::pair<uint32, uint32>> lastRealmCapacity;
    bool SetRealmCapacity(uint32 realmId, uint32 capacity) override { lastRealmCapacity = std::make_pair(realmId, capacity); return setRealmCapacityResult; }
    std::optional<AccountAuthData> accountAuthData;
    std::optional<AccountAuthData> GetAccountAuthData(std::string) override { return accountAuthData; }
    StatsSummary GetStatsSummary() override { return {}; }
    std::vector<StatsBucket> GetLoginTimeSeries(StatsRange) override { return {}; }
    std::vector<StatsBucket> GetRegistrationTimeSeries(StatsRange) override { return {}; }
    std::vector<StatsBucket> GetPlayerCountTimeSeries(StatsRange, std::optional<uint32>) override { return {}; }
    std::vector<RecentActivityEntry> GetRecentActivity(uint32) override { return {}; }
    void AddPlayerCountSample(uint32, uint32) override {}
};

} // namespace mmo
