// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "database.h"
#include "mysql_wrapper/mysql_connection.h"
#include "base/countdown.h"

#include <mutex>


namespace mmo
{
	namespace proto
	{
		class Project;
	}

	/// MySQL implementation of the realm server database system.
	class MySQLDatabase final 
		: public IDatabase
	{
	public:
		/// Creates a MySQL database instance for the realm server.
		explicit MySQLDatabase(mysql::DatabaseInfo connectionInfo, const proto::Project& project);

		/// Opens the connection and applies any pending schema migrations.
		/// Equivalent to Connect() followed by ApplyMigrations().
		bool Load();

		/// Opens the connection without touching the schema.
		bool Connect();

		/// Applies pending schema migrations.
		///
		/// Must run on exactly ONE connection. Running the update scripts from several
		/// connections at once races on the history table: two of them see the same migration
		/// as unapplied and both try to apply it.
		bool ApplyMigrations();

		/// Pings the connection so the server does not drop it as idle.
		///
		/// Called only from this connection's own pool thread -- see DatabasePool::KeepAlive.
		bool KeepAlive();

	private:
		/// Schedules the next keep-alive ping to the database.

	public:
		/// @copydoc IDatabase::GetCharacterViewsByAccountId
		std::optional<std::vector<CharacterView>> GetCharacterViewsByAccountId(uint64 accountId) final override;

		/// @copydoc IDatabase::GetWorldAuthData
		std::optional<WorldAuthData> GetWorldAuthData(std::string name) final override;
		
		/// @copydoc IDatabase::WorldLogin
		void WorldLogin(uint64 worldId, const std::string& sessionKey, const std::string& ip, const std::string& build) final override;

		/// @copydoc IWorldNodeDatabase::ListWorlds
		std::optional<std::vector<WorldListEntry>> ListWorlds() final override;

		/// @copydoc IWorldNodeDatabase::DeleteWorld
		bool DeleteWorld(uint64 worldId) final override;

		/// @copydoc IWorldNodeDatabase::SetWorldPassword
		bool SetWorldPassword(uint64 worldId, const String& s, const String& v) final override;

		/// @copydoc IDatabase::LoadGuilds
		std::optional<std::vector<GuildData>> LoadGuilds() final override;

		/// @copydoc ICharacterAdminDatabase::FindCharacter
		std::optional<AdminCharacter> FindCharacter(uint64 characterId, const String& newName) final override;

		/// @copydoc ICharacterAdminDatabase::SoftDeleteCharacter
		void SoftDeleteCharacter(uint64 characterId) final override;

		/// @copydoc ICharacterAdminDatabase::RestoreCharacter
		bool RestoreCharacter(uint64 characterId, const String& name) final override;

		/// @copydoc ICharacterAdminDatabase::RenameCharacter
		bool RenameCharacter(uint64 characterId, const String& name) final override;

		/// @copydoc ICharacterAdminDatabase::PurgeCharacter
		void PurgeCharacter(uint64 characterId) final override;

		/// @copydoc ICharacterAdminDatabase::ListCharacters
		CharacterPage ListCharacters(const CharacterQuery& query) final override;

		/// @copydoc IAccountDeletionDatabase::GetAccountDeletionProgress
		auth::AccountDeletionPosition GetAccountDeletionProgress() final override;

		/// @copydoc IAccountDeletionDatabase::ListCharactersOfAccount
		std::vector<uint64> ListCharactersOfAccount(uint64 accountId) final override;

		/// @copydoc IAccountDeletionDatabase::FinishAccountDeletion
		void FinishAccountDeletion(const auth::AccountDeletion& deletion) final override;

		/// @copydoc IAccountDeletionDatabase::ResetAccountDeletionProgress
		void ResetAccountDeletionProgress() final override;

		/// @copydoc IDatabase::SetCharacterOrder
		void SetCharacterOrder(uint64 accountId, std::vector<uint64> orderedGuids) final override;
		
		/// @copydoc IDatabase::IsCharacterNameInUse
		std::optional<bool> IsCharacterNameInUse(std::string characterName, uint64 accountId) final override;

		/// @copydoc IDatabase::CreateCharacter
		std::optional<CharCreateResult> CreateCharacter(std::string characterName, uint64 accountId, uint32 map, uint32 level, uint32 hp, uint32 gender, uint32 race, uint32 characterClass, const Vector3& position, const Degree& orientation, std::vector<uint32> spellIds, uint32 mana, uint32 rage, uint32 energy, std::map<uint8, ActionButton> actionButtons, const AvatarConfiguration& configuration, const std::vector<ItemData>& items) final override;
		
		/// @copydoc IDatabase::CharacterEnterWorld
		std::optional<CharacterData> CharacterEnterWorld(uint64 characterId, uint64 accountId) override;

		std::optional<uint64> GetRealmBagHolder(uint64 accountId) override;
		std::optional<uint64> ChangeRealmBagHolder(uint64 accountId, uint64 previous, uint64 next) override;

		/// @copydoc IHubDatabase::StartHub
		std::optional<HubStateData> StartHub() override;

		/// @copydoc IHubDatabase::AddHubMember
		void AddHubMember(const HubMember& member) override;

		/// @copydoc IHubDatabase::RemoveHubMember
		void RemoveHubMember(LinkKind kind, uint64 number) override;

		/// @copydoc IHubDatabase::ForgetHub
		void ForgetHub() override;

		/// @copydoc IHubDatabase::SetRealmShutdown
		void SetRealmShutdown(uint64 at) override;

		/// @copydoc IHubDatabase::SetRealmTime
		void SetRealmTime(uint64 offset, bool isChanged) override;

		/// @copydoc IHubDatabase::SetSubsystemSwitch
		void SetSubsystemSwitch(uint8 subsystem, bool isEnabled) override;

		/// @copydoc IDungeonDatabase::LoadDungeons
		std::optional<DungeonData> LoadDungeons() override;

		/// @copydoc IDungeonDatabase::StoreDungeonBinding
		void StoreDungeonBinding(const DungeonBinding& binding) override;

		/// @copydoc IDungeonDatabase::RemoveDungeonBinding
		void RemoveDungeonBinding(BindingOwner kind, uint64 owner, MapId map) override;

		/// @copydoc IDungeonDatabase::StoreDungeonEntrance
		void StoreDungeonEntrance(const StoredEntrance& entrance) override;

		/// @copydoc IDungeonDatabase::RemoveDungeonEntrance
		void RemoveDungeonEntrance(uint64 character) override;

		/// @copydoc IWorkerDatabase::GetWorkerAuthData
		std::optional<WorkerAuthData> GetWorkerAuthData(String name) final override;

		/// @copydoc IWorkerDatabase::CreateWorker
		std::optional<WorkerCreationResult> CreateWorker(const String& name, const String& s, const String& v) final override;

		/// @copydoc IDatabase::CreateWorld
		std::optional<WorldCreationResult> CreateWorld(const String& name, const String& s, const String& v) override;

		/// @copydoc IDatabase::ChatMessage
		void ChatMessage(uint64 characterId, uint16 type, String message) override;

		SaveResult SaveCharacter(uint64 characterId, uint64 session, const CharacterSave& save) override;
		SaveResult SaveInventoryItems(uint64 characterId, uint64 session, const std::vector<ItemData>& items) override;
		SaveResult DeleteInventoryItems(uint64 characterId, uint64 session, const std::vector<uint16>& slots) override;
		SaveResult SetQuestData(uint64 characterId, uint64 session, uint32 questId, const QuestStatusData& data) override;
		SaveResult SetCharacterActionButtons(uint64 characterId, uint64 session, uint32 classId, const ActionButtons& buttons) override;

		std::optional<uint64> RaiseSessionNumber(uint64 characterId, uint64 played) override;
		void SetSessionNode(uint64 characterId, uint64 session, uint64 node) override;
		std::optional<uint64> GetSessionNode(uint64 characterId) override;

		/// @copydoc IDatabase::GetActionButtons
		std::optional<ActionButtons> GetActionButtons(uint64 characterId, uint32 classId) override;

		/// @copydoc IDatabase::GetCharacterLocationDataByName
		std::optional<CharacterLocationData> GetCharacterLocationDataByName(String characterName) override;

		/// @copydoc IDatabase::GetCharacterIdByName
		std::optional<DatabaseId> GetCharacterIdByName(String characterName) override;

		/// @copydoc IDatabase::TeleportCharacterByName
		void TeleportCharacterByName(String characterName, uint32 map, Vector3 position, Radian orientation) override;

		/// @copydoc IDatabase::CreateGroup
		void CreateGroup(uint64 id, uint64 leaderGuid, uint8 lootMethod, uint8 lootThreshold) override;

		/// @copydoc IDatabase::SetGroupLootMethod
		void SetGroupLootMethod(uint64 groupId, uint8 lootMethod, uint64 lootMaster, uint8 lootThreshold) override;

		/// @copydoc IDatabase::SetGroupLeader
		void SetGroupLeader(uint64 groupId, uint64 leaderGuid) override;

		/// @copydoc IDatabase::AddGroupMember
		void AddGroupMember(uint64 groupId, uint64 memberGuid) override;

		/// @copydoc IDatabase::RemoveGroupMember
		void RemoveGroupMember(uint64 groupId, uint64 memberGuid) override;

		/// @copydoc IDatabase::DisbandGroup
		void DisbandGroup(uint64 groupId) override;

		/// @copydoc IGroupDatabase::LoadGroups
		std::optional<std::vector<GroupData>> LoadGroups() override;

		/// @copydoc IDatabase::GetCharacterNameById
		std::optional<String> GetCharacterNameById(uint64 characterId) override;

		/// @copydoc IDatabase::CreateGuild
		void CreateGuild(uint64 id, String name, uint64 leaderGuid, const std::vector<GuildRank>& ranks, const std::vector<GuildMember>& member) override;

		/// @copydoc IDatabase::AddGuildMember
		void AddGuildMember(uint64 guildId, uint64 memberGuid, uint32 rank) override;

		/// @copydoc IDatabase::RemoveGuildMember
		void RemoveGuildMember(uint64 guildId, uint64 memberGuid) override;

		/// @copydoc IDatabase::DisbandGuild
		void DisbandGuild(uint64 guildId) override;

		/// @copydoc IDatabase::SetGuildMemberRank
		void SetGuildMemberRank(uint64 guildId, uint64 memberGuid, uint32 rank) override;

		/// @copydoc IDatabase::SetGuildMotd
		void SetGuildMotd(uint64 guildId, const String& motd) override;

		/// @copydoc IDatabase::AddFriend
		void AddFriend(uint64 characterId, uint64 friendId) override;

		/// @copydoc IDatabase::RemoveFriend
		void RemoveFriend(uint64 characterId, uint64 friendId) override;

		/// @copydoc IDatabase::LoadFriendList
		std::optional<std::vector<FriendData>> LoadFriendList(uint64 characterId) override;

		/// @copydoc IFriendDatabase::FindCharacterByName
		std::optional<FriendData> FindCharacterByName(String name) override;

		/// @copydoc IFriendDatabase::RemoveFromFriendLists
		void RemoveFromFriendLists(uint64 characterId) override;

		/// @copydoc IDatabase::GetMessageOfTheDay
		std::optional<String> GetMessageOfTheDay() override;

		/// @copydoc IDatabase::SetMessageOfTheDay
		void SetMessageOfTheDay(const std::string& motd) override;

		/// @copydoc IDatabase::LoadCharacterChannelStates
		std::optional<std::vector<CharacterChannelState>> LoadCharacterChannelStates(uint64 characterId) override;

		/// @copydoc IDatabase::SetCharacterChannelState
		void SetCharacterChannelState(uint64 characterId, uint32 channelId, uint8 status) override;

		/// @copydoc IDatabase::SetCharacterGmFlags
		void SetCharacterGmFlags(uint64 characterId, uint8 flags) override;

		/// @copydoc IMailDatabase::CreateMail
		MailCreationResult CreateMail(const MailDraft& draft) override;

		/// @copydoc IMailDatabase::ReturnMail
		MailCreationResult ReturnMail(const MailDraft& draft) override;

		/// @copydoc IMailDatabase::DeleteOldMailDrafts
		bool DeleteOldMailDrafts(uint64 before) override;

		/// @copydoc IDatabase::GetMailList
		std::optional<std::vector<MailInfo>> GetMailList(uint64 characterId) override;

		/// @copydoc IDatabase::GetUnreadMailCount
		std::optional<uint32> GetUnreadMailCount(uint64 characterId) override;

		/// @copydoc IDatabase::TakeMailMoney
		std::optional<uint32> TakeMailMoney(uint64 characterId, uint64 mailId) override;

		/// @copydoc IDatabase::TakeMailItem
		std::optional<MailAttachment> TakeMailItem(uint64 characterId, uint64 mailId, uint64 attachmentId) override;

		/// @copydoc IDatabase::RestoreMailItem
		void RestoreMailItem(uint64 mailId, const MailAttachment& attachment) override;

		/// @copydoc IDatabase::DeleteMail
		bool DeleteMail(uint64 characterId, uint64 mailId) override;

		/// @copydoc IDatabase::MarkMailRead
		void MarkMailRead(uint64 characterId, uint64 mailId) override;

		/// @copydoc IPetDatabase::LoadCharacterPets
		std::optional<std::vector<PersistentPetData>> LoadCharacterPets(uint64 characterId) override;

		/// @copydoc IPetDatabase::SaveCharacterPets
		SaveResult SaveCharacterPets(uint64 characterId, uint64 session, const std::vector<PersistentPetData>& pets, const std::vector<uint64>& removedPetIds, bool isComplete) override;

		/// @copydoc IPetDatabase::CreateCharacterPet
		uint64 CreateCharacterPet(uint64 characterId, uint64 session, const PersistentPetData& pet) override;

		/// @copydoc IPetDatabase::DeleteCharacterPets
		void DeleteCharacterPets(uint64 characterId) override;

		/// @copydoc ITutorialDatabase::LoadTutorial
		std::optional<TutorialAccountData> LoadTutorial(uint64 accountId) override;

		/// @copydoc ITutorialDatabase::SetTutorialEnabled
		void SetTutorialEnabled(uint64 accountId, bool enabled) override;

		/// @copydoc ITutorialDatabase::AddTutorialLesson
		void AddTutorialLesson(uint64 accountId, uint16 lessonId) override;

		/// @copydoc ITutorialDatabase::ResetTutorial
		void ResetTutorial(uint64 accountId) override;

	private:
		/// Logs the last database error to the default logger.
		void PrintDatabaseError();

		/// Throws if the query fails.
		void ExecuteOrThrow(const String& query);

		/// Runs a query that gives a character a name.
		/// @returns false if another character has the name.
		bool StoreName(const String& query);

		/// Runs a statement that waits only shortly for the locks of others. They may be those of a machine that is gone, and the other
		/// characters of this connection have to wait as well.
		/// @returns false if it failed. The error is printed.
		bool ExecuteWithShortLockWait(const String& query);

		/// Prints the error of the database and throws, unless the last query was a success.
		void ThrowUnless(bool success);

		/// Runs `statements` in one transaction, retrying the whole transaction a bounded number of
		/// times when InnoDB rolls it back for lock contention (deadlock 1213, lock wait timeout 1205).
		/// Throws mysql::Exception when a statement fails for any other reason or retries run out.
		/// @param what Short description of the operation, used in log output and the exception.
		void ExecuteTransactionWithLockRetry(const char* what, uint64 characterId, const std::vector<String>& statements);

		/// Writes a mail together with the number of its draft.
		/// @returns Ok without writing anything if the draft is known.
		MailCreationResult WriteMail(const MailDraft& draft, std::optional<uint64> recipientId);

		/// Like ExecuteTransactionWithLockRetry, but answers instead of throwing.
		/// @param session If set, nothing is written unless this is the session number of the character.
		/// @param checksRealmBags Whether nothing is written either if another character of the account holds the realm bags.
		SaveResult WriteWithLockRetry(const char* what, uint64 characterId, std::optional<uint64> session, const std::vector<String>& statements, bool checksRealmBags = false);

		/// Locks the row of a character for the current transaction.
		/// @returns Nothing if this session may write, otherwise what came of the write.
		std::optional<SaveResult> CheckSession(uint64 characterId, uint64 session);

		/// Locks the realm bags of the account of a character for the current transaction, if there are any.
		/// @returns Nothing if this character may write them, otherwise what came of the write.
		std::optional<SaveResult> CheckRealmBags(uint64 characterId);

		/// Loads the items of one table.
		/// @param from Table and condition.
		/// @param items Gets the items added.
		void LoadItems(const String& from, std::vector<ItemData>& items);

	private:
		const proto::Project& m_project;
		mysql::DatabaseInfo m_connectionInfo;
		mysql::Connection m_connection;
		/// Serializes every access to the single MySQL connection. The connection is shared between
		/// the database worker thread (async requests) and the IO threads (synchronous web-API
		/// handlers, e.g. CreateWorld), and a MYSQL handle must never be touched from two threads at
		/// once. Recursive in case a locked method calls another locked method.
		mutable std::recursive_mutex m_databaseMutex;
	};
}
