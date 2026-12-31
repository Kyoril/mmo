// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "auth_protocol/account_deletion.h"
#include "base/typedefs.h"
#include "base/non_copyable.h"
#include "base/async_database.h"
#include "log/log_exception.h"
#include "base/sha1.h"
#include "game/character_view.h"

#include <functional>
#include <exception>
#include <optional>
#include <vector>

#include "game/action_button.h"
#include "game/mail.h"
#include "game/trade_skill.h"
#include "game_server/character_data.h"
#include "game_server/pets/persistent_pet.h"
#include "math/angle.h"
#include "realm_link/link_login.h"


namespace mmo
{
	class AvatarConfiguration;
}

namespace mmo
{
	struct QuestStatusData;
	class Degree;
	class Vector3;

	/// Contains data used by a world for authentication.
	struct WorldAuthData final
	{
		/// The unique world id.
		uint64 id;
		/// Name of the world.
		std::string name;
		/// Password salt.
		std::string s;
		/// Password verifier.
		std::string v;
	};

	enum class WorldCreationResult : uint8
	{
		Success,

		WorldNameAlreadyInUse,
		InternalServerError
	};

	enum class CharCreateResult : uint8
	{
		Success,

		NameAlreadyInUse,
		Error
	};

	struct CharacterLocationData
	{
		DatabaseId characterId{0 };

		uint32 map{0};

		Vector3 position{};

		Radian facing{0.0f};
	};

	struct GroupMemberData
	{
		uint64 guid;

		String name;
	};

	/// Represents data of a player group.
	struct GroupData
	{
		uint64 id = 0;

		/// Guid of the group leader.
		uint64 leaderGuid;

		/// Loot method for the group.
		uint8 lootMethod = 3;

		/// Loot quality threshold.
		uint8 lootThreshold = 2;

		/// Loot master character guid.
		uint64 lootMaster = 0;

		/// Vector of guids of all group members, including the leader.
		std::vector<GroupMemberData> members;
	};

	struct GuildRank
	{
		String name;

		uint32 permissions;
	};

	struct GuildMember
	{
		uint64 guid;

		uint32 rank;

		String name;

		uint32 level;

		uint32 raceId;

		uint32 classId;
	};

	struct GuildData
	{
		uint64 id;

		String name;

		uint64 leaderGuid;

		/// Message of the day; empty string if not yet set.
		String motd;

		std::vector<GuildRank> ranks;

		std::vector<GuildMember> members;
	};

	/// Represents data of a friend relationship.
	struct FriendData
	{
		uint64 guid;

		String name;

		uint32 level;

		uint32 raceId;

		uint32 classId;
	};

	/// Represents a single character's persisted membership decision for one chat channel.
	/// The persisted state is a delta from the channel's default behaviour: for a
	/// join-by-default channel only an explicit "left" (status == 0) is meaningful, while
	/// for any other channel only an explicit "joined" (status == 1) is meaningful. This
	/// lets channels that are created/renamed/deleted later resolve cleanly at login time.
	struct CharacterChannelState
	{
		/// Global id of the channel (matches the proto ChatChannelEntry id).
		uint32 channelId;

		/// 1 = the character is a member, 0 = the character has explicitly left.
		uint8 status;
	};

	// -------------------------------------------------------------------------
	// Focused sub-interfaces (Interface Segregation Principle)
	// -------------------------------------------------------------------------

	/// Character CRUD and persistence operations.
	struct ICharacterDatabase
	{
		virtual ~ICharacterDatabase() = default;

		/// Gets the list of character views for an account.
		virtual std::optional<std::vector<CharacterView>> GetCharacterViewsByAccountId(uint64 accountId) = 0;

		/// Persists the order in which the characters of an account are listed.
		/// @param accountId The owning account. Characters of other accounts are never touched.
		/// @param orderedGuids The account's character guids in the desired order.
		virtual void SetCharacterOrder(uint64 accountId, std::vector<uint64> orderedGuids) = 0;

		/// Checks whether a new character of an account could not get a name because it is taken. The name of
		/// a deleted character stays reserved for its former account.
		/// @returns nullopt if the database could not be asked.
		virtual std::optional<bool> IsCharacterNameInUse(std::string characterName, uint64 accountId) = 0;

		/// Creates a new character.
		virtual std::optional<CharCreateResult> CreateCharacter(std::string characterName, uint64 accountId, uint32 map, uint32 level, uint32 hp, uint32 gender, uint32 race, uint32 characterClass, const Vector3& position, const Degree& orientation, std::vector<uint32> spellIds, uint32 mana, uint32 rage, uint32 energy, std::map<uint8, ActionButton> actionButtons, const AvatarConfiguration& configuration,
			const std::vector<ItemData>& items) = 0;

		/// Loads character data when entering the world.
		virtual std::optional<CharacterData> CharacterEnterWorld(uint64 characterId, uint64 accountId) = 0;

		/// Gets the character that has the realm bags of an account, or had them last. Nobody else may load them before it is written.
		/// @returns 0 if nobody has them or a character that no longer exists, or nothing if the database could not do it.
		virtual std::optional<uint64> GetRealmBagHolder(uint64 accountId) = 0;

		/// Makes a character of the account the holder of its realm bags, if `previous`, nobody or a character that no longer exists
		/// has them. May be called by several connections at once.
		/// @param session The session number `previous` was claimed with. Nothing is changed if it is not the last one. Ignored if
		///        `previous` is 0.
		/// @returns Who has them now, as GetRealmBagHolder. Also nothing if the session number is outdated.
		virtual std::optional<uint64> ChangeRealmBagHolder(uint64 accountId, uint64 previous, uint64 session, uint64 next) = 0;

		/// Loads the action buttons for a character's given class (multi-class system: each known
		/// class keeps its own action bar layout).
		virtual std::optional<ActionButtons> GetActionButtons(uint64 characterId, uint32 classId) = 0;

		/// Looks up character location by name.
		virtual std::optional<CharacterLocationData> GetCharacterLocationDataByName(String characterName) = 0;

		/// Looks up character id by name.
		virtual std::optional<DatabaseId> GetCharacterIdByName(String characterName) = 0;

		/// Teleports a character by name.
		virtual void TeleportCharacterByName(String characterName, uint32 map, Vector3 position, Radian orientation) = 0;

		/// Gets a character name by GUID.
		virtual std::optional<String> GetCharacterNameById(uint64 characterId) = 0;
	};

	/// What came of a write that belongs to a session of a character.
	enum class SaveResult : uint8
	{
		Written,

		/// Nothing was changed: somebody else has the character by now, or it does not exist any more.
		Outdated,

		/// Nothing was changed because of an error.
		Failed
	};

	/// Everything a world node saves of a character at once.
	struct CharacterSave
	{
		uint32 map = 0;
		Vector3 position;
		Radian facing{ 0.0f };
		uint32 level = 1;
		uint32 xp = 0;
		uint32 health = 0;
		uint32 mana = 0;
		uint32 rage = 0;
		uint32 energy = 0;
		uint32 money = 0;
		uint32 bankBagSlots = 0;
		uint32 extraBagSlots = 0;

		/// They belong to the account.
		uint32 realmBagSlots = 0;
		bool lootToRealmBags = false;

		uint32 bindMap = 0;
		Vector3 bindPosition;
		Radian bindFacing{ 0.0f };
		uint32 activeClass = 0;
		uint32 timePlayed = 0;
		uint32 moodEmote = 0;
		uint32 idlePoseEmote = 0;
		uint32 sitPoseEmote = 0;
		uint32 sleepPoseEmote = 0;

		/// The spells of all classes, without those of talents.
		std::vector<uint32> spells;
		std::vector<uint32> emotes;
		std::vector<CharacterClassData> classes;

		/// They expire by their remaining time, so the time offline does not count.
		std::vector<PersistentAuraData> auras;
		std::vector<TradeSkillData> tradeSkills;

		/// Spell and the time when its cooldown ends, in seconds since 1970.
		std::vector<std::pair<uint32, GameTime>> cooldownEnds;
	};

	/// The writes that come from playing. Each one carries the session number of the character (see CharacterClaims::GetSession)
	/// and changes everything it is about, or nothing.
	struct ICharacterSaveDatabase
	{
		virtual ~ICharacterSaveDatabase() = default;

		/// Also stores the number of realm bag slots of the account. Outdated if another character holds the realm bags.
		virtual SaveResult SaveCharacter(uint64 characterId, uint64 session, const CharacterSave& save) = 0;

		/// Replaces the whole inventory, including the realm bags of the account. Outdated if another character holds them: nothing at all
		/// is written then, because items may have moved between them and the bags of the character.
		virtual SaveResult SaveInventoryItems(uint64 characterId, uint64 session, const std::vector<ItemData>& items) = 0;

		/// Outdated if another character holds the realm bags, as for SaveInventoryItems.
		virtual SaveResult DeleteInventoryItems(uint64 characterId, uint64 session, const std::vector<uint16>& slots) = 0;

		virtual SaveResult SetQuestData(uint64 characterId, uint64 session, uint32 questId, const QuestStatusData& data) = 0;

		/// Replaces the action bar of one of the classes of a character.
		virtual SaveResult SetCharacterActionButtons(uint64 characterId, uint64 session, uint32 classId, const ActionButtons& buttons) = 0;
	};

	/// What the directory stores about characters.
	struct IDirectoryDatabase
	{
		virtual ~IDirectoryDatabase() = default;

		/// Raises the session number of a character. From now on nobody can write with an older one.
		/// @param played 0 for a new session of a player, whose node is forgotten. Otherwise only something left of the session with this
		///        number is written with the new one, and nothing is raised if somebody has got the character for playing since.
		/// @returns The new number, 0 if nothing was raised or there is no such character, or nothing if the database could not do it.
		virtual std::optional<uint64> RaiseSessionNumber(uint64 characterId, uint64 played) = 0;

		/// Stores the number of the world node a character was sent to, 0 when it has left it in order. Does nothing if the session number
		/// is not the last one.
		virtual void SetSessionNode(uint64 characterId, uint64 session, uint64 node) = 0;

		/// Gets what SetSessionNode stored.
		/// @returns Nothing if the database could not do it.
		virtual std::optional<uint64> GetSessionNode(uint64 characterId) = 0;
	};

	/// A character as somebody who changes it needs it.
	struct AdminCharacter
	{
		uint64 id = 0;

		/// Whose character it is. Nothing if it is deleted.
		std::optional<uint64> account;

		/// Whose character it was before it was deleted.
		std::optional<uint64> deletedAccount;

		/// Meaningless if it is deleted.
		String name;

		/// The name it had before it was deleted.
		String deletedName;

		/// Whether the name it is meant to get belongs to another character.
		bool isNameInUse = false;
	};

	/// Which characters to list.
	struct CharacterQuery
	{
		bool isDeleted = false;

		/// What the name starts with. Empty for all.
		String namePrefix;

		/// Only characters that belong, or belonged, to this account. 0 for all.
		uint64 account = 0;

		/// Starts at 0.
		uint32 page = 0;
	};

	/// A character as a list shows it.
	struct ListedCharacter
	{
		uint64 id = 0;
		String name;
		uint64 account = 0;
		uint32 level = 0;
		uint32 raceId = 0;
		uint32 classId = 0;
		uint32 mapId = 0;

		/// Empty if it is not deleted.
		String deletedAt;

		/// Whether its guild ends with it.
		bool leadsGuild = false;
	};

	struct CharacterPage
	{
		static constexpr uint32 Size = 50;

		/// How many characters there are on all pages.
		uint64 total = 0;
		std::vector<ListedCharacter> characters;
	};

	/// Changes characters nobody plays. Every method throws if the database fails.
	struct ICharacterAdminDatabase
	{
		virtual ~ICharacterAdminDatabase() = default;

		/// Gets a character.
		/// @param newName The name it is meant to get, empty for the one it had before it was deleted.
		virtual std::optional<AdminCharacter> FindCharacter(uint64 characterId, const String& newName) = 0;

		/// Marks a character as deleted and frees its name for its account.
		virtual void SoftDeleteCharacter(uint64 characterId) = 0;

		/// Undoes SoftDeleteCharacter.
		/// @returns false if the name is taken.
		virtual bool RestoreCharacter(uint64 characterId, const String& name) = 0;

		/// @returns false if the name is taken.
		virtual bool RenameCharacter(uint64 characterId, const String& name) = 0;

		/// Removes a character and everything that belongs to it for good.
		virtual void PurgeCharacter(uint64 characterId) = 0;

		virtual CharacterPage ListCharacters(const CharacterQuery& query) = 0;
	};

	/// What belongs to accounts the login server deleted. Every method throws if the database fails.
	struct IAccountDeletionDatabase
	{
		virtual ~IAccountDeletionDatabase() = default;

		/// Gets the last deletion that is finished, or the beginning of the list.
		virtual auth::AccountDeletionPosition GetAccountDeletionProgress() = 0;

		/// Gets all characters of an account, those it deleted included.
		virtual std::vector<uint64> ListCharactersOfAccount(uint64 accountId) = 0;

		/// Removes what else belongs to the account, and notes that its deletion is finished.
		virtual void FinishAccountDeletion(const auth::AccountDeletion& deletion) = 0;

		/// Forgets which deletions are finished.
		virtual void ResetAccountDeletionProgress() = 0;
	};

	/// Login data of a worker process of the realm.
	struct WorkerAuthData final
	{
		uint64 id = 0;
		String name;

		/// Password salt.
		String s;

		/// Password verifier.
		String v;
	};

	enum class WorkerCreationResult : uint8
	{
		Success,

		WorkerNameAlreadyInUse
	};

	/// The worker processes that may log in at the hub.
	struct IWorkerDatabase
	{
		virtual ~IWorkerDatabase() = default;

		/// Gets the login data of a worker.
		virtual std::optional<WorkerAuthData> GetWorkerAuthData(String name) = 0;

		/// Creates a worker. Throws if the database fails.
		virtual std::optional<WorkerCreationResult> CreateWorker(const String& name, const String& s, const String& v) = 0;
	};

	/// A registered world node.
	struct WorldListEntry final
	{
		uint64 id = 0;
		String name;

		/// Empty as long as it never logged in.
		String lastLogin;
		String lastIp;
		String lastBuild;
	};

	/// World node authentication and registration operations.
	struct IWorldNodeDatabase
	{
		virtual ~IWorldNodeDatabase() = default;

		/// Obtains world auth data by name.
		virtual std::optional<WorldAuthData> GetWorldAuthData(std::string name) = 0;

		/// Records a successful world node login.
		virtual void WorldLogin(uint64 worldId, const std::string& sessionKey, const std::string& ip, const std::string& build) = 0;

		/// Creates a new world node entry with SRP credentials.
		virtual std::optional<WorldCreationResult> CreateWorld(const String& name, const String& s, const String& v) = 0;

		/// Lists all registered world nodes.
		virtual std::optional<std::vector<WorldListEntry>> ListWorlds() = 0;

		/// Deletes a world node, so that it cannot log in any more. Throws if the database fails.
		/// @returns false if there is none with this id.
		virtual bool DeleteWorld(uint64 worldId) = 0;

		/// Changes the password of a world node. Throws if the database fails.
		/// @param s,v New salt and verifier.
		/// @returns false if there is no node with this id.
		virtual bool SetWorldPassword(uint64 worldId, const String& s, const String& v) = 0;
	};

	/// A worker or world node that is logged in at the hub.
	struct HubMember
	{
		LinkKind kind = LinkKind::Worker;
		uint64 number = 0;
		String name;

		bool operator==(const HubMember& other) const = default;
	};

	/// What the last hub left behind.
	struct HubStateData
	{
		/// How often a hub has started, including this time.
		uint64 starts = 0;
		uint64 nextWorker = 1;
		uint64 nextNode = 1;

		/// When the realm shuts down, in seconds of the system clock, 0 if it does not.
		uint64 shutdownAt = 0;
		uint64 timeOffset = 0;
		bool isTimeChanged = false;

		/// Who was logged in.
		std::vector<HubMember> members;

		/// Subsystems that were switched, and whether they are on.
		std::vector<std::pair<uint8, bool>> switches;
	};

	/// What the hub stores about itself and the realm. The writes throw if the database fails.
	struct IHubDatabase
	{
		virtual ~IHubDatabase() = default;

		/// Counts a start of the hub.
		/// @returns What the last one left behind, or nothing if the database failed.
		virtual std::optional<HubStateData> StartHub() = 0;

		/// Somebody has logged in with a new number. Replaces everybody else with the name.
		virtual void AddHubMember(const HubMember& member) = 0;
		virtual void RemoveHubMember(LinkKind kind, uint64 number) = 0;

		/// Nobody is logged in, and nothing is changed for the realm.
		virtual void ForgetHub() = 0;

		/// @param at In seconds of the system clock, 0 if the realm does not shut down.
		virtual void SetRealmShutdown(uint64 at) = 0;

		/// @param isChanged Whether the time of day differs from the system time by the offset.
		virtual void SetRealmTime(uint64 offset, bool isChanged) = 0;
		virtual void SetSubsystemSwitch(uint8 subsystem, bool isEnabled) = 0;
	};

	/// Whose dungeon instance it is.
	enum class BindingOwner : uint8
	{
		Character,
		Group
	};

	/// An instance a character or group has open.
	struct DungeonBinding
	{
		BindingOwner kind = BindingOwner::Character;
		uint64 owner = 0;
		MapId map = 0;
		InstanceId instance;
	};

	/// Where a character went into the dungeon it is in.
	struct StoredEntrance
	{
		uint64 character = 0;
		MapId map = 0;
		Vector3 position;

		/// In radians.
		float facing = 0.0f;

		/// The instance it is in, or nil, see DungeonEntrance.
		InstanceId instance;
	};

	struct DungeonData
	{
		std::vector<DungeonBinding> bindings;
		std::vector<StoredEntrance> entrances;
	};

	/// What the hub stores about dungeons. The writes throw if the database fails.
	struct IDungeonDatabase
	{
		virtual ~IDungeonDatabase() = default;

		virtual std::optional<DungeonData> LoadDungeons() = 0;

		/// Replaces the instance the owner had on the map.
		virtual void StoreDungeonBinding(const DungeonBinding& binding) = 0;
		virtual void RemoveDungeonBinding(BindingOwner kind, uint64 owner, MapId map) = 0;

		/// Replaces the entrance the character had.
		virtual void StoreDungeonEntrance(const StoredEntrance& entrance) = 0;
		virtual void RemoveDungeonEntrance(uint64 character) = 0;
	};

	/// Group management operations.
	struct IGroupDatabase
	{
		virtual ~IGroupDatabase() = default;

		virtual void CreateGroup(uint64 id, uint64 leaderGuid, uint8 lootMethod, uint8 lootThreshold) = 0;
		virtual void SetGroupLootMethod(uint64 groupId, uint8 lootMethod, uint64 lootMaster, uint8 lootThreshold) = 0;
		virtual void SetGroupLeader(uint64 groupId, uint64 leaderGuid) = 0;
		virtual void AddGroupMember(uint64 groupId, uint64 memberGuid) = 0;
		virtual void RemoveGroupMember(uint64 groupId, uint64 memberGuid) = 0;
		virtual void DisbandGroup(uint64 groupId) = 0;

		/// Loads all groups with their members.
		virtual std::optional<std::vector<GroupData>> LoadGroups() = 0;
	};

	/// Guild management operations.
	struct IGuildDatabase
	{
		virtual ~IGuildDatabase() = default;

		virtual std::optional<std::vector<GuildData>> LoadGuilds() = 0;
		virtual void CreateGuild(uint64 id, String name, uint64 leaderGuid, const std::vector<GuildRank>& ranks, const std::vector<GuildMember>& member) = 0;
		virtual void AddGuildMember(uint64 guildId, uint64 memberGuid, uint32 rank) = 0;
		virtual void RemoveGuildMember(uint64 guildId, uint64 memberGuid) = 0;
		virtual void DisbandGuild(uint64 guildId) = 0;
		virtual void SetGuildMemberRank(uint64 guildId, uint64 memberGuid, uint32 rank) = 0;
		virtual void SetGuildMotd(uint64 guildId, const String& motd) = 0;
	};

	/// Friend list operations.
	struct IFriendDatabase
	{
		virtual ~IFriendDatabase() = default;

		virtual void AddFriend(uint64 characterId, uint64 friendId) = 0;
		virtual void RemoveFriend(uint64 characterId, uint64 friendId) = 0;
		virtual std::optional<std::vector<FriendData>> LoadFriendList(uint64 characterId) = 0;
		/// Finds a character that can be added as a friend, whether it is online or not.
		virtual std::optional<FriendData> FindCharacterByName(String name) = 0;

		/// Removes a character from the friend lists of all others.
		virtual void RemoveFromFriendLists(uint64 characterId) = 0;
	};

	/// Message of the Day operations.
	struct IMOTDDatabase
	{
		virtual ~IMOTDDatabase() = default;

		virtual std::optional<String> GetMessageOfTheDay() = 0;
		virtual void SetMessageOfTheDay(const std::string& motd) = 0;
	};

	/// Chat logging operations.
	struct IChatDatabase
	{
		virtual ~IChatDatabase() = default;

		virtual void ChatMessage(uint64 characterId, uint16 type, String message) = 0;
	};

	/// Chat channel membership operations.
	struct IChatChannelDatabase
	{
		virtual ~IChatChannelDatabase() = default;

		/// Loads the persisted channel membership deltas for a single character.
		virtual std::optional<std::vector<CharacterChannelState>> LoadCharacterChannelStates(uint64 characterId) = 0;

		/// Persists a single character's membership decision for one channel (upsert).
		/// @param status 1 if the character joined the channel, 0 if the character left it.
		virtual void SetCharacterChannelState(uint64 characterId, uint32 channelId, uint8 status) = 0;

		/// Stores the persistent game master flags (gm_flags::Type bits) of a character.
		virtual void SetCharacterGmFlags(uint64 characterId, uint8 flags) = 0;
	};

	/// Mail storage operations. Money and item attachments stay stored with the mail
	/// until the recipient takes them, so no character resources are modified here.
	struct IMailDatabase
	{
		virtual ~IMailDatabase() = default;

		/// Persists a new mail addressed to a character by name. If the draft is known already, nothing is written, and the result is
		/// Ok.
		virtual MailCreationResult CreateMail(const MailDraft& draft) = 0;

		/// Gives a draft that has no recipient back to its sender, as a mail. From then on the draft is known.
		virtual MailCreationResult ReturnMail(const MailDraft& draft) = 0;

		/// Forgets which drafts have been written before a time.
		/// @param before In seconds since 1970.
		/// @returns false if that failed.
		virtual bool DeleteOldMailDrafts(uint64 before) = 0;

		/// Loads all mails of a character, deleting expired ones first.
		virtual std::optional<std::vector<MailInfo>> GetMailList(uint64 characterId) = 0;

		/// Gets the number of unread mails of a character.
		virtual std::optional<uint32> GetUnreadMailCount(uint64 characterId) = 0;

		/// Atomically removes the money from a mail and returns the removed amount.
		/// @returns Empty optional on error, 0 if the mail didn't exist or had no money.
		virtual std::optional<uint32> TakeMailMoney(uint64 characterId, uint64 mailId) = 0;

		/// Atomically removes the given attachment from a mail and returns its data.
		/// @returns Empty optional if the attachment doesn't exist or on error.
		virtual std::optional<MailAttachment> TakeMailItem(uint64 characterId, uint64 mailId, uint64 attachmentId) = 0;

		/// Re-attaches an item to a mail after a failed delivery (recipient inventory full).
		virtual void RestoreMailItem(uint64 mailId, const MailAttachment& attachment) = 0;

		/// Deletes a mail if it carries no more money or attachments.
		/// @returns true if the mail was deleted.
		virtual bool DeleteMail(uint64 characterId, uint64 mailId) = 0;

		/// Flags a mail as read.
		virtual void MarkMailRead(uint64 characterId, uint64 mailId) = 0;
	};

	/// Stored (persistent) pet operations: the character_pets and character_pet_spells tables.
	/// Every operation is scoped to one character, so callers key them by its id.
	struct IPetDatabase
	{
		virtual ~IPetDatabase() = default;

		/// Loads the stored pets of a character with their learned spells.
		/// @returns Empty optional on error.
		virtual std::optional<std::vector<PersistentPetData>> LoadCharacterPets(uint64 characterId) = 0;

		/// Saves stored pets of a character in one transaction. Each pet's row is updated by its id
		/// (rows are never deleted and reinserted: the id is part of the pet's guid) and its learned
		/// spells are replaced. Pets of other characters are never touched.
		/// @param pets The pets whose state changed.
		/// @param removedPetIds Pets the character no longer has; their rows and spells are deleted.
		/// @param isComplete Whether pets has all pets of the character. The rows of others are deleted, too.
		virtual SaveResult SaveCharacterPets(uint64 characterId, uint64 session, const std::vector<PersistentPetData>& pets, const std::vector<uint64>& removedPetIds, bool isComplete) = 0;

		/// Creates a stored pet of a character with its learned spells. It is stored as not summoned.
		/// @returns The new pet's database id, or 0 if it could not be created.
		virtual uint64 CreateCharacterPet(uint64 characterId, uint64 session, const PersistentPetData& pet) = 0;

		/// Deletes every stored pet of a character with their spells (character deletion).
		virtual void DeleteCharacterPets(uint64 characterId) = 0;
	};

	/// What an account has learned from the tutorial.
	struct TutorialAccountData
	{
		/// Whether hints are shown.
		bool enabled = true;

		/// Ids of the completed lessons.
		std::vector<uint16> completedLessons;
	};

	/// Tutorial progress: the account_tutorial and account_tutorial_lessons tables. Every operation is
	/// scoped to one account, so callers key them by its id.
	struct ITutorialDatabase
	{
		virtual ~ITutorialDatabase() = default;

		/// Loads the tutorial progress of an account. An account without any has the tutorial on and
		/// nothing completed.
		/// @returns Empty optional on error.
		virtual std::optional<TutorialAccountData> LoadTutorial(uint64 accountId) = 0;

		/// Switches the hints of an account on or off.
		virtual void SetTutorialEnabled(uint64 accountId, bool enabled) = 0;

		/// Stores that an account has completed a lesson. Harmless if it already has.
		virtual void AddTutorialLesson(uint64 accountId, uint16 lessonId) = 0;

		/// Forgets every completed lesson of an account and switches its hints on.
		virtual void ResetTutorial(uint64 accountId) = 0;
	};

	// -------------------------------------------------------------------------
	// Composite interface — still used by MySQLDatabase and legacy call sites
	// that depend on a single database reference.
	// -------------------------------------------------------------------------

	/// Basic interface for a database system used by the realm server.
	/// Composes all focused sub-interfaces for backward compatibility.
	struct IDatabase
		: public NonCopyable
		, public ICharacterDatabase
		, public ICharacterSaveDatabase
		, public IDirectoryDatabase
		, public ICharacterAdminDatabase
		, public IAccountDeletionDatabase
		, public IWorldNodeDatabase
		, public IWorkerDatabase
		, public IHubDatabase
		, public IDungeonDatabase
		, public IGroupDatabase
		, public IGuildDatabase
		, public IFriendDatabase
		, public IMOTDDatabase
		, public IChatDatabase
		, public IChatChannelDatabase
		, public IMailDatabase
		, public IPetDatabase
		, public ITutorialDatabase
	{
		virtual ~IDatabase() override;
	};


	/// Async database wrapper for the realm server.
	/// Inherits from the shared AsyncDatabaseT template, bound to this server's IDatabase interface.
	class AsyncDatabase final : public AsyncDatabaseT<IDatabase>
	{
	public:
		using AsyncDatabaseT<IDatabase>::AsyncDatabaseT;
	};

	/// Narrow async wrappers — one per focused sub-interface.
	/// Use these in subsystem constructors to express the minimum DB surface needed.
	using AsyncGuildDatabase    = AsyncDatabaseT<IGuildDatabase>;
	using AsyncGroupDatabase    = AsyncDatabaseT<IGroupDatabase>;
	using AsyncFriendDatabase   = AsyncDatabaseT<IFriendDatabase>;
	using AsyncMOTDDatabase     = AsyncDatabaseT<IMOTDDatabase>;
	using AsyncCharacterDatabase = AsyncDatabaseT<ICharacterDatabase>;
	using AsyncCharacterSaveDatabase = AsyncDatabaseT<ICharacterSaveDatabase>;
	using AsyncCharacterAdminDatabase = AsyncDatabaseT<ICharacterAdminDatabase>;
	using AsyncAccountDeletionDatabase = AsyncDatabaseT<IAccountDeletionDatabase>;
	using AsyncWorldNodeDatabase = AsyncDatabaseT<IWorldNodeDatabase>;
	using AsyncWorkerDatabase   = AsyncDatabaseT<IWorkerDatabase>;
	using AsyncHubDatabase      = AsyncDatabaseT<IHubDatabase>;
	using AsyncDungeonDatabase  = AsyncDatabaseT<IDungeonDatabase>;
	using AsyncChatDatabase     = AsyncDatabaseT<IChatDatabase>;
	using AsyncChatChannelDatabase = AsyncDatabaseT<IChatChannelDatabase>;
	using AsyncMailDatabase     = AsyncDatabaseT<IMailDatabase>;
	using AsyncPetDatabase      = AsyncDatabaseT<IPetDatabase>;
	using AsyncTutorialDatabase = AsyncDatabaseT<ITutorialDatabase>;

	typedef std::function<void()> Action;
}
