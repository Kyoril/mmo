// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "mysql_database.h"
#include "item_storage.h"

#include <utility>

#include "mysql_wrapper/mysql_row.h"
#include "mysql_wrapper/mysql_select.h"
#include "mysql_wrapper/mysql_statement.h"
#include "log/default_log_levels.h"
#include "game/character_flags.h"
#include "game_server/inventory.h"
#include "math/vector3.h"
#include "math/degree.h"
#include "proto_data/project.h"
#include "virtual_dir/file_system_reader.h"
#include <format>
#include <ctime>
#include <map>
#include <sstream>
#include <unordered_map>

#include "game/character_customization/customizable_avatar_definition.h"
#include "game_server/character_data.h"
#include "game_server/objects/game_player_s.h"

namespace mmo
{
	namespace
	{
		/// While it exists, a connection waits only shortly for the locks of others. They may be those of a machine that is gone, and the
		/// other characters of this connection have to wait as well. Has to outlive a transaction it is for.
		class ShortLockWait final : public NonCopyable
		{
		public:
			explicit ShortLockWait(mysql::Connection& connection)
				: m_connection(connection)
				, m_isSet(Set("2"))
			{
			}

			~ShortLockWait() override
			{
				Set("DEFAULT");
			}

		public:
			/// Whether the database has accepted it. Without it nothing should be done that may wait.
			[[nodiscard]] bool IsSet() const { return m_isSet; }

		private:
			bool Set(const char* seconds) const
			{
				if (!m_connection.Execute(String("SET SESSION innodb_lock_wait_timeout = ") + seconds))
				{
					ELOG("Could not change how long the realm database waits for locks: " << m_connection.GetErrorMessage());
					return false;
				}
				return true;
			}

		private:
			mysql::Connection& m_connection;
			const bool m_isSet;
		};
	}

	MySQLDatabase::MySQLDatabase(mysql::DatabaseInfo connectionInfo, const proto::Project& project)
		: m_project(project)
		, m_connectionInfo(std::move(connectionInfo))
	{
	}

	bool MySQLDatabase::KeepAlive()
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);
		if (!m_connection.KeepAlive())
		{
			ELOG("MySQL ping failed: " << m_connection.GetErrorMessage());
			return false;
		}

		return true;
	}

	bool MySQLDatabase::Connect()
	{
		// READ COMMITTED, because the realm saves per-character collections as "DELETE WHERE owner,
		// then INSERT", on several pooled connections at once. Under the default REPEATABLE READ the
		// DELETE also gap-locks the key range up to the next character's rows, so two characters with
		// adjacent ids saving together deadlock (1213) and one save is rolled back and lost. The only
		// locking reads (mail, FOR UPDATE by primary key) take record locks either way, and ordering
		// per character comes from the pool's keyed queues, not from snapshot reads.
		//
		// The database cannot see that the machine of a worker is gone. It ends a silent connection after this time, and with it the
		// transaction, whose locks nobody else gets past until then. The pool pings every 30 seconds.
		m_connectionInfo.initCommands = { "SET SESSION TRANSACTION ISOLATION LEVEL READ COMMITTED", "SET SESSION wait_timeout = 90" };

		if (!m_connection.Connect(m_connectionInfo, true))
		{
			ELOG("Could not connect to the realm database");
			ELOG(m_connection.GetErrorMessage());
			return false;
		}
		ILOG("Connected to MySQL at " << m_connectionInfo.host << ":" << m_connectionInfo.port);

		return true;
	}

	/// Retained so single-connection callers keep one entry point.
	bool MySQLDatabase::Load()
	{
		return Connect() && ApplyMigrations();
	}

	bool MySQLDatabase::ApplyMigrations()
	{
		// Apply all updates
		ILOG("Checking for database updates...");

		virtual_dir::FileSystemReader reader(m_connectionInfo.updatePath);
		auto updates = reader.queryEntries("");

		// Iterate through all updates
		for (const auto& update : updates)
		{
			// Check for .sql ending in string
			if (!update.ends_with(".sql"))
			{
				continue;
			}

			// Remove ending .sql from file
			const auto updateName = update.substr(0, update.size() - 4);

			// Check if update has already been applied
			mysql::Select select(m_connection, "SELECT 1 FROM `history` WHERE `id` = '" + m_connection.EscapeString(updateName) + "' LIMIT 1;");
			if (!select.Success())
			{
				// There was an error
				PrintDatabaseError();
				return false;
			}

			if (!mysql::Row(select))
			{
				ILOG("Applying database update " << updateName << "...");

				// Row does not exist, apply update
				std::ostringstream buffer;
				auto stream = reader.readFile(update, true);

				mysql::Transaction transaction(m_connection);

				std::string line;
				while (std::getline(*stream, line))
				{
					buffer << line << "\n";
				}

				buffer << "INSERT INTO `history` (`id`) VALUES ('" << m_connection.EscapeString(updateName) << "');";

				if (!m_connection.Execute(buffer.str()))
				{
					PrintDatabaseError();
					return false;
				}

				// Drop all results
				do
				{
					if (auto* result = m_connection.StoreResult())
					{
						::mysql_free_result(result);
					}
				} while (!mysql_next_result(m_connection.GetHandle()));

				transaction.Commit();
			}
		}

		m_connection.Disconnect();

		if (!m_connection.Connect(m_connectionInfo, false))
		{
			ELOG("Could not reconnect to the realm database");
			ELOG(m_connection.GetErrorMessage());
			return false;
		}

		ILOG("Database is ready!");

		return true;
	}

	std::optional<std::vector<CharacterView>> MySQLDatabase::GetCharacterViewsByAccountId(uint64 accountId)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		mysql::Select select(m_connection, "SELECT `id`, `name`, `level`, `map`, `zone`, `race`, `class`, `gender`, `flags` FROM `characters` WHERE `account_id`=" + std::to_string(accountId) + " ORDER BY (`sort_index` = 0), `sort_index`, `id`");
		if (select.Success())
		{
			std::vector<CharacterView> result;

			mysql::Row row(select);
			while (row)
			{
				uint64 guid = 0;
				std::string name;
				uint8 level = 1, gender = 0;
				uint32 map = 0, zone = 0, race = 0, charClass = 0, flags = 0;

				uint32 index = 0;
				row.GetField(index++, guid);
				row.GetField(index++, name);
				row.GetField<uint8, uint16>(index++, level);
				row.GetField(index++, map);
				row.GetField(index++, zone);
				row.GetField(index++, race);
				row.GetField(index++, charClass);
				row.GetField<uint8, uint16>(index++, gender);
				row.GetField(index++, flags);

				auto view = CharacterView(
					guid,
					std::move(name),
					level,
					map,
					zone,
					race,
					charClass,
					gender,
					(flags & character_flags::Dead) != 0,
					0);

				// Load configuration as well
				mysql::Select customizationSelect(m_connection, "SELECT `property_group_id`, `property_value_id`, `scalar_value` FROM `character_customization` WHERE `character_id`=" + std::to_string(guid));
				if (customizationSelect.Success())
				{
					mysql::Row customizationRow(customizationSelect);
					while (customizationRow)
					{
						uint32 propertyGroupId = 0;
						uint32 propertyValueId = 0;
						float scalarValue = 0.0f;
						customizationRow.GetField(0, propertyGroupId);
						if (customizationRow.GetField(1, propertyValueId))
						{
							view.GetConfiguration().chosenOptionPerGroup[propertyGroupId] = propertyValueId;
						}
						if (customizationRow.GetField(2, scalarValue))
						{
							view.GetConfiguration().scalarValues[propertyGroupId] = scalarValue;
						}
						customizationRow = mysql::Row::Next(customizationSelect);
					}
				}
				else
				{
					PrintDatabaseError();
					throw mysql::Exception("Could not load character customization data");
				}

				// Load equipment display IDs for the character selection preview.
				// Absolute slot encoding: (bag << 8) | slot. Equipment slots are in
				// bag 255 (0xFF), so absolute values are 0xFF00 through 0xFF12.
				const uint32 equipBase = static_cast<uint32>(player_inventory_slots::Bag_0) << 8;
				const uint32 equipEnd  = equipBase + player_equipment_slots::Count_;
				mysql::Select equipSelect(m_connection,
					"SELECT `slot`, `entry` FROM `character_items`"
					" WHERE `owner`=" + std::to_string(guid) +
					" AND `slot` >= " + std::to_string(equipBase) +
					" AND `slot` < "  + std::to_string(equipEnd));
				if (equipSelect.Success())
				{
					mysql::Row equipRow(equipSelect);
					while (equipRow)
					{
						uint16 slot = 0;
						uint32 entry = 0;
						equipRow.GetField(0, slot);
						equipRow.GetField(1, entry);
						if (const auto* itemEntry = m_project.items.getById(entry))
						{
							// Low byte of the absolute slot is the equipment slot index (0-18)
							view.SetEquipmentDisplayId(static_cast<uint8>(slot & 0xFF), itemEntry->displayid());
						}
						equipRow = mysql::Row::Next(equipSelect);
					}
				}

				result.emplace_back(std::move(view));

				// Next line entry
				row = row.Next(select);
			}

			return result;
		}
		else
		{
			// There was an error
			PrintDatabaseError();
		}

		return {};
	}

	std::optional<WorldAuthData> MySQLDatabase::GetWorldAuthData(const std::string name)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		mysql::Select select(m_connection, "SELECT id,name,s,v FROM world WHERE name = '" + m_connection.EscapeString(name) + "' LIMIT 1");
		if (select.Success())
		{
			mysql::Row row(select);
			if (row)
			{
				// Create the structure and fill it with data
				WorldAuthData data{};
				row.GetField(0, data.id);
				row.GetField(1, data.name);
				row.GetField(2, data.s);
				row.GetField(3, data.v);
				return std::optional<WorldAuthData>(data);
			}
		}
		else
		{
			// There was an error
			PrintDatabaseError();
		}

		return {};
	}

	void MySQLDatabase::WorldLogin(const uint64 worldId, const std::string& sessionKey, const std::string& ip, const std::string& build)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		if (!m_connection.Execute("UPDATE world SET k = '"
			+ m_connection.EscapeString(sessionKey)
			+ "', last_login = NOW(), last_ip = '"
			+ m_connection.EscapeString(ip)
			+ "', last_build = '"
			+ m_connection.EscapeString(build)
			+ "' WHERE id = " + std::to_string(worldId)))
		{
			PrintDatabaseError();
			throw mysql::Exception("Could not update world table on login");
		}
	}

	std::optional<std::vector<GuildData>> MySQLDatabase::LoadGuilds()
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		std::vector<GuildData> result;

		mysql::Select select(m_connection, "SELECT `id`, `name`, `leader`, COALESCE(`motd`, '') FROM `guilds`");
		if (select.Success())
		{
			mysql::Row row(select);
			while (row)
			{
				// Create the structure and fill it with data
				GuildData info;
				row.GetField(0, info.id);
				row.GetField(1, info.name);
				row.GetField(2, info.leaderGuid);
				row.GetField(3, info.motd);

				// Load guild ranks
				mysql::Select rankSelect(m_connection, "SELECT `name`, `permissions` FROM `guild_ranks` WHERE `guild_id` = '" + std::to_string(info.id) + "' ORDER BY id ASC LIMIT 10");
				if (rankSelect.Success())
				{
					mysql::Row rankRow(rankSelect);
					while (rankRow)
					{
						GuildRank rank;
						rankRow.GetField(0, rank.name);
						rankRow.GetField(1, rank.permissions);
						info.ranks.push_back(rank);

						rankRow = mysql::Row::Next(rankSelect);
					}
				}
				else
				{
					PrintDatabaseError();
					throw mysql::Exception("Could not load guild ranks");
				}

				// Load guild member ids
				mysql::Select memberSelect(m_connection, "SELECT gm.`guid`, gm.`rank`, c.`name`, c.`level`, c.`race`, c.`class` "
                    "FROM `guild_members` gm "
                    "JOIN `characters` c ON c.`id` = gm.`guid` "
					"WHERE gm.`guild_id` = '" + std::to_string(info.id) + "' "
					"ORDER BY gm.`rank` DESC");
				if (memberSelect.Success())
				{
					mysql::Row memberRow(memberSelect);
					while (memberRow)
					{
						GuildMember member;
						memberRow.GetField(0, member.guid);
						memberRow.GetField(1, member.rank);
						memberRow.GetField(2, member.name);
						memberRow.GetField(3, member.level);
						memberRow.GetField(4, member.raceId);
						memberRow.GetField(5, member.classId);
						info.members.push_back(member);

						memberRow = mysql::Row::Next(memberSelect);
					}
				}
				else
				{
					PrintDatabaseError();
					throw mysql::Exception("Could not load guild members");
				}

				result.emplace_back(std::move(info));

				row = mysql::Row::Next(select);
			}
		}
		else
		{
			// There was an error
			PrintDatabaseError();
			return {};
		}

		return result;
	}

	std::optional<AdminCharacter> MySQLDatabase::FindCharacter(const uint64 characterId, const String& newName)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		AdminCharacter character;
		{
			mysql::Select select(m_connection, "SELECT `account_id`, `deleted_account`, `name`, `deleted_name` FROM `characters` WHERE `id` = " + std::to_string(characterId));
			ThrowUnless(select.Success());
			const mysql::Row row(select);
			if (!row)
			{
				return std::nullopt;
			}

			character.id = characterId;
			const auto readAccount = [&row](const size_t index)
			{
				uint64 account = 0;
				return row.GetField(index, account) ? std::optional(account) : std::nullopt;
			};
			character.account = readAccount(0);
			character.deletedAccount = readAccount(1);
			row.GetField(2, character.name);
			row.GetField(3, character.deletedName);
		}

		// Reserved are the names of deleted characters, except for the account they belonged to.
		const String name = m_connection.EscapeString(newName.empty() ? character.deletedName : newName);
		const String account = std::to_string(character.account.value_or(character.deletedAccount.value_or(0)));
		mysql::Select select(m_connection, "SELECT 1 FROM `characters` WHERE `id` != " + std::to_string(characterId) + " AND (`name` = '" + name
			+ "' OR (`deleted_name` = '" + name + "' AND `account_id` IS NULL AND `deleted_account` != " + account + ")) LIMIT 1");
		ThrowUnless(select.Success());
		character.isNameInUse = static_cast<bool>(mysql::Row(select));
		return character;
	}

	void MySQLDatabase::SoftDeleteCharacter(const uint64 characterId)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		// We do not delete a character for real, we just mark it as deleted. In order to free the character name, we also replace it with a random unique id value
		// so that there are no conflicts in the database when trying to delete a character.
		ExecuteOrThrow("UPDATE `characters` SET `deleted_account` = `account_id`, `account_id` = NULL, `deleted_name` = `name`, `name` = HEX(UUID_SHORT()), `deleted_at` = NOW() WHERE `id` = " + std::to_string(characterId) + " AND `account_id` IS NOT NULL LIMIT 1;");
	}

	bool MySQLDatabase::RestoreCharacter(const uint64 characterId, const String& name)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		return StoreName("UPDATE `characters` SET `account_id` = `deleted_account`, `deleted_account` = NULL, `name` = '" + m_connection.EscapeString(name)
			+ "', `deleted_name` = NULL, `deleted_at` = NULL WHERE `id` = " + std::to_string(characterId) + " AND `account_id` IS NULL");
	}

	bool MySQLDatabase::RenameCharacter(const uint64 characterId, const String& name)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		return StoreName("UPDATE `characters` SET `name` = '" + m_connection.EscapeString(name) + "' WHERE `id` = " + std::to_string(characterId) + " AND `account_id` IS NOT NULL");
	}

	bool MySQLDatabase::StoreName(const String& query)
	{
		if (!m_connection.Execute(query))
		{
			constexpr int duplicateEntry = 1062;
			if (m_connection.GetErrorCode() == duplicateEntry)
			{
				return false;
			}
			ThrowUnless(false);
		}
		return true;
	}

	void MySQLDatabase::PurgeCharacter(const uint64 characterId)
	{
		// Every other table goes with the row of the character. Mail it sent stays with who got it.
		const String id = std::to_string(characterId);
		ExecuteTransactionWithLockRetry("purge the character", characterId, {
			"DELETE s FROM `character_pet_spells` s JOIN `character_pets` p ON p.`id` = s.`pet_id` WHERE p.`character_id` = " + id,
			"DELETE FROM `character_pets` WHERE `character_id` = " + id,
			"DELETE FROM `mail` WHERE `recipient` = " + id,
			"DELETE FROM `guild_members` WHERE `guid` = " + id,
			"DELETE FROM `dungeon_binding` WHERE `owner_kind` = 0 AND `owner` = " + id,
			"DELETE FROM `dungeon_entrance` WHERE `character_id` = " + id,
			"DELETE FROM `characters` WHERE `id` = " + id });
	}

	CharacterPage MySQLDatabase::ListCharacters(const CharacterQuery& query)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		const String nameColumn = query.isDeleted ? "`deleted_name`" : "`name`";
		const String accountColumn = query.isDeleted ? "`deleted_account`" : "`account_id`";
		String where = String(" FROM `characters` c WHERE `account_id` IS ") + (query.isDeleted ? "NULL" : "NOT NULL");
		if (query.account != 0)
		{
			where += " AND " + accountColumn + " = " + std::to_string(query.account);
		}
		if (!query.namePrefix.empty())
		{
			// These have a meaning in a pattern.
			String pattern;
			for (const char letter : query.namePrefix)
			{
				if (letter == '%' || letter == '_' || letter == '\\')
				{
					pattern += '\\';
				}
				pattern += letter;
			}
			where += " AND " + nameColumn + " LIKE '" + m_connection.EscapeString(pattern) + "%'";
		}

		CharacterPage page;
		{
			mysql::Select select(m_connection, "SELECT COUNT(*)" + where);
			ThrowUnless(select.Success());
			mysql::Row(select).GetField(0, page.total);
		}

		mysql::Select select(m_connection, "SELECT `id`, COALESCE(" + nameColumn + ", ''), COALESCE(" + accountColumn + ", 0), `level`, COALESCE(`race`, 0), COALESCE(`class`, 0), `map`, "
			"COALESCE(`deleted_at`, ''), EXISTS(SELECT 1 FROM `guilds` g WHERE g.`leader` = c.`id`)" + where + " ORDER BY " + nameColumn + ", `id` LIMIT "
			+ std::to_string(CharacterPage::Size) + " OFFSET " + std::to_string(static_cast<uint64>(query.page) * CharacterPage::Size));
		ThrowUnless(select.Success());
		for (mysql::Row row(select); row; row = mysql::Row::Next(select))
		{
			ListedCharacter& character = page.characters.emplace_back();
			uint32 leadsGuild = 0;
			row.GetField(0, character.id);
			row.GetField(1, character.name);
			row.GetField(2, character.account);
			row.GetField(3, character.level);
			row.GetField(4, character.raceId);
			row.GetField(5, character.classId);
			row.GetField(6, character.mapId);
			row.GetField(7, character.deletedAt);
			row.GetField(8, leadsGuild);
			character.leadsGuild = leadsGuild != 0;
		}
		return page;
	}

	auth::AccountDeletionPosition MySQLDatabase::GetAccountDeletionProgress()
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		mysql::Select select(m_connection, "SELECT `deletion_id`, `token` FROM `account_deletion_progress`");
		ThrowUnless(select.Success());

		auth::AccountDeletionPosition progress;
		if (const mysql::Row row(select); row)
		{
			row.GetField(0, progress.id);
			row.GetField(1, progress.token);
		}
		return progress;
	}

	std::vector<uint64> MySQLDatabase::ListCharactersOfAccount(const uint64 accountId)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		const String id = std::to_string(accountId);
		mysql::Select select(m_connection, "SELECT `id` FROM `characters` WHERE `account_id` = " + id + " UNION SELECT `id` FROM `characters` WHERE `account_id` IS NULL AND `deleted_account` = " + id);
		ThrowUnless(select.Success());

		std::vector<uint64> characters;
		for (mysql::Row row(select); row; row = mysql::Row::Next(select))
		{
			row.GetField(0, characters.emplace_back());
		}
		return characters;
	}

	void MySQLDatabase::FinishAccountDeletion(const auth::AccountDeletion& deletion)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);
		mysql::Transaction transaction(m_connection);

		const String account = std::to_string(deletion.accountId);
		ExecuteOrThrow("DELETE FROM `account_tutorial_lessons` WHERE `account_id` = " + account);
		ExecuteOrThrow("DELETE FROM `account_tutorial` WHERE `account_id` = " + account);
		// In the order in which a save locks them.
		ExecuteOrThrow("DELETE FROM `account_bags` WHERE `account_id` = " + account);
		ExecuteOrThrow("DELETE FROM `account_bag_items` WHERE `account_id` = " + account);
		ExecuteOrThrow("REPLACE INTO `account_deletion_progress` (`id`, `deletion_id`, `token`) VALUES (1, " + std::to_string(deletion.position.id) + ", " + std::to_string(deletion.position.token) + ")");
		transaction.Commit();
	}

	void MySQLDatabase::ResetAccountDeletionProgress()
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		ExecuteOrThrow("DELETE FROM `account_deletion_progress`");
	}

	void MySQLDatabase::SetCharacterOrder(const uint64 accountId, std::vector<uint64> orderedGuids)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		mysql::Transaction transaction(m_connection);
		for (size_t i = 0; i < orderedGuids.size(); ++i)
		{
			const String query = "UPDATE `characters` SET `sort_index` = " + std::to_string(i + 1) + " WHERE `id` = " + std::to_string(orderedGuids[i]) + " AND `account_id` = " + std::to_string(accountId);
			if (!m_connection.Execute(query))
			{
				PrintDatabaseError();
				throw mysql::Exception("Could not update character order");
			}
		}

		transaction.Commit();
	}

	std::optional<bool> MySQLDatabase::IsCharacterNameInUse(std::string characterName, uint64 accountId)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		// Character names are tied to accounts even after the account deleted that character
		const String escapedName = m_connection.EscapeString(characterName);
		mysql::Select select(m_connection, "SELECT 1 FROM `characters` WHERE `name` = '" + escapedName + "' OR (`deleted_name` = '" + escapedName + "' AND `deleted_account` != '" + std::to_string(accountId) + "') LIMIT 1");
		if (!select.Success())
		{
			PrintDatabaseError();
			return std::nullopt;
		}

		mysql::Row row(select);
		return static_cast<bool>(row);
	}

	std::optional<CharCreateResult> MySQLDatabase::CreateCharacter(std::string characterName, uint64 accountId, uint32 map, uint32 level, uint32 hp, uint32 gender, uint32 race, uint32 characterClass, const Vector3& position, const Degree& orientation, std::vector<uint32> spellIds, uint32 mana, uint32 rage, uint32 energy, std::map<uint8, ActionButton> actionButtons, const AvatarConfiguration& configuration, const std::vector<ItemData>& items)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		if (IsCharacterNameInUse(characterName, accountId).value_or(false))
		{
			return CharCreateResult::NameAlreadyInUse;
		}

		mysql::Transaction transaction(m_connection);

		if (!m_connection.Execute("INSERT INTO characters (account_id, name, map, level, race, class, gender, hp, x, y, z, o, bind_x, bind_y, bind_z, bind_o , mana, rage, energy) VALUES (" +
			std::to_string(accountId) + ", '" + m_connection.EscapeString(characterName) + "', " + std::to_string(map) + ", " + std::to_string(level) + ", " +
			std::to_string(race) + ", " + std::to_string(characterClass) + ", " + std::to_string(gender) + ", " + std::to_string(hp) + ", " + 
			std::to_string(position.x) + ", " + std::to_string(position.y) + ", " + std::to_string(position.z) + ", " + std::to_string(orientation.GetValueRadians()) + ", " + 
			std::to_string(position.x) + ", " + std::to_string(position.y) + ", " + std::to_string(position.z) + ", " + std::to_string(orientation.GetValueRadians()) + ", " + 
			std::to_string(mana) + ", " + std::to_string(rage) + ", " + std::to_string(energy) + ");"))
		{
			PrintDatabaseError();

			if (m_connection.GetErrorCode() == 1062)
			{
				return CharCreateResult::NameAlreadyInUse;
			}

			return CharCreateResult::Error;
		}

		const auto characterId = m_connection.GetLastInsertId();

		// Seed the initial known class (class level 1, no spending yet). The character can later
		// learn additional classes and switch between them.
		if (!m_connection.Execute(std::format(
			"INSERT INTO `character_classes` (`character`, `class`, `level`, `xp`) VALUES ({0}, {1}, 1, 0);"
			, characterId, characterClass)))
		{
			PrintDatabaseError();
			return CharCreateResult::Error;
		}

		// Insert character customization settings
		if (!configuration.chosenOptionPerGroup.empty() || !configuration.scalarValues.empty())
		{
			std::ostringstream customizationQuery;
			customizationQuery << "INSERT INTO `character_customization` (`character_id`, `property_group_id`, `property_value_id`, `scalar_value`) VALUES ";

			for (const auto& customization : configuration.chosenOptionPerGroup)
			{
				customizationQuery << "('" << characterId << "', '" << customization.first << "', '" << customization.second << "', NULL),";
			}
			for (const auto& customization : configuration.scalarValues)
			{
				customizationQuery << "('" << characterId << "', '" << customization.first << "', NULL, '" << customization.second << "'),";
			}

			// Delete the last character from the customization query since this is the "," character
			customizationQuery.seekp(-1, std::ios_base::end);
			customizationQuery << ";";

			const String query = customizationQuery.str();
			if (!m_connection.Execute(query))
			{
				PrintDatabaseError();
				return CharCreateResult::Error;
			}
		}

		if (!items.empty())
		{
			std::ostringstream fmtStrm;
			fmtStrm << "INSERT INTO `character_items` (`owner`, `entry`, `slot`, `count`, `durability`) VALUES ";

			// Add items
			bool isFirstEntry = true;
			for (const auto& item : items)
			{
				if (item.stackCount == 0)
					continue;;

				if (isFirstEntry)
				{
					isFirstEntry = false;
				}
				else
				{
					fmtStrm << ",";
				}

				fmtStrm << "(" << characterId << "," << item.entry << "," << item.slot << "," << static_cast<uint16>(item.stackCount) << "," << item.durability << ")";
			}

			// Now, learn all initial spells
			if (!m_connection.Execute(fmtStrm.str()))
			{
				// Could not learn initial spells
				PrintDatabaseError();
				return CharCreateResult::Error;
			}
		}

		if (!spellIds.empty())
		{
			std::ostringstream queryString;
			queryString << "INSERT INTO character_spells (`character`, spell) VALUES ";

			for (const auto spellId : spellIds)
			{
				queryString << "(" << characterId << ", " << spellId << "),";
			}

			queryString.seekp(-1, std::ios_base::end);
			queryString << ";";

			// Adding spells to the character may fail but we don't cancel in this case right now
			if (!m_connection.Execute(queryString.str()))
			{
				PrintDatabaseError();
			}

			if (!actionButtons.empty())
			{
				std::ostringstream actionString;
				actionString << "INSERT INTO character_actions (`character_id`, `class`, `button`, `action`, `type`) VALUES ";
				for (const auto& actionBarBinding : actionButtons)
				{
					actionString << "(" << characterId << ", " << characterClass << ", " << static_cast<uint16>(actionBarBinding.first) << ", " << actionBarBinding.second.action << ", " << static_cast<uint16>(actionBarBinding.second.type) << "),";
				}
				actionString.seekp(-1, std::ios_base::end);
				actionString << ";";

				// Adding spells to the character may fail but we don't cancel in this case right now
				if (!m_connection.Execute(actionString.str()))
				{
					PrintDatabaseError();
				}
			}
		}

		transaction.Commit();

		return CharCreateResult::Success;
	}

	void MySQLDatabase::LoadItems(const String& from, std::vector<ItemData>& items)
	{
		mysql::Select select(m_connection, "SELECT `entry`, `slot`, `creator`, `count`, `durability`, `flags` FROM " + from);
		if (!select.Success())
		{
			// Without these items the next save would delete them.
			PrintDatabaseError();
			throw mysql::Exception("Could not load items");
		}

		for (mysql::Row row(select); row; row = mysql::Row::Next(select))
		{
			ItemData data;
			row.GetField(0, data.entry);
			row.GetField(1, data.slot);
			row.GetField(2, data.creator);
			row.GetField<uint8, uint16>(3, data.stackCount);
			row.GetField(4, data.durability);
			row.GetField(5, data.flags);

			const auto* itemEntry = m_project.items.getById(data.entry);
			if (!itemEntry)
			{
				WLOG("Unknown item in character database: " << data.entry);
				continue;
			}

			// Conjured items do not survive a logout.
			if ((itemEntry->flags() & item_flags::Conjured) == 0)
			{
				items.push_back(std::move(data));
			}
		}
	}

	std::optional<uint64> MySQLDatabase::GetRealmBagHolder(const uint64 accountId)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		mysql::Select select(m_connection, std::format(
			"SELECT c.`id` FROM `account_bags` b JOIN `characters` c ON c.`id` = b.`holder` WHERE b.`account_id` = {0};", accountId));
		if (!select.Success())
		{
			PrintDatabaseError();
			return std::nullopt;
		}

		uint64 holder = 0;
		if (const mysql::Row row(select); row)
		{
			row.GetField(0, holder);
		}
		return holder;
	}

	std::optional<uint64> MySQLDatabase::ChangeRealmBagHolder(const uint64 accountId, const uint64 previous, const uint64 session, const uint64 next)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		const ShortLockWait shortWait(m_connection);
		if (!shortWait.IsSet())
		{
			return std::nullopt;
		}

		// Locked in the order of a save: the character, then the bags.
		mysql::Transaction transaction(m_connection);
		if (previous != 0 && CheckSession(previous, session))
		{
			return std::nullopt;
		}

		// One statement, so that nobody gets in between, also if there is no row yet. A client may name any character: one of another
		// account selects nothing. READ COMMITTED reads the characters without locking them, so a save that has its character and waits
		// for the bags is not in the way.
		if (!m_connection.Execute(std::format(
			"INSERT INTO `account_bags` (`account_id`, `holder`) SELECT n.`account_id`, n.`id` FROM `characters` n WHERE n.`id` = {2} AND n.`account_id` = {0} "
			"ON DUPLICATE KEY UPDATE `holder` = IF(`account_bags`.`holder` IN (0, {1}) OR NOT EXISTS (SELECT 1 FROM `characters` h WHERE h.`id` = `account_bags`.`holder`), "
			"{2}, `account_bags`.`holder`);", accountId, previous, next)))
		{
			PrintDatabaseError();
			return std::nullopt;
		}
		transaction.Commit();
		return GetRealmBagHolder(accountId);
	}

	std::optional<CharacterData> MySQLDatabase::CharacterEnterWorld(const uint64 characterId, const uint64 accountId)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		const GameTime startTime = GetAsyncTimeMs();

		mysql::Select select(m_connection, "SELECT name, level, map, instance, x, y, z, o, gender, race, class, xp, hp, mana, rage, energy, timePlayed, money, bank_bag_slots, extra_bag_slots, (SELECT slots FROM account_bags WHERE account_bags.account_id = characters.account_id), bind_map, bind_x, bind_y, bind_z, bind_o, last_group, mood_emote, idle_pose, sit_pose, sleep_pose, gm_flags FROM characters WHERE id = " + std::to_string(characterId) + " AND account_id = " + std::to_string(accountId) + " LIMIT 1");
		if (select.Success())
		{
			if (const mysql::Row row(select); row)
			{
				CharacterData result;
				result.characterId = characterId;

				String instanceId;
				float facing = 0.0f;

				uint32 index = 0;
				row.GetField(index++, result.name);
				row.GetField<uint8, uint16>(index++, result.level);

				// Load position and rotation
				row.GetField(index++, result.mapId);
				row.GetField(index++, instanceId);
				row.GetField(index++, result.position.x);
				row.GetField(index++, result.position.y);
				row.GetField(index++, result.position.z);
				row.GetField(index++, facing);

				// Character settings
				row.GetField<uint8, uint16>(index++, result.gender);
				row.GetField(index++, result.raceId);
				row.GetField(index++, result.classId);

				// Character state (attributes)
				row.GetField(index++, result.xp);
				row.GetField(index++, result.hp);
				row.GetField(index++, result.mana);
				row.GetField(index++, result.rage);
				row.GetField(index++, result.energy);
				row.GetField(index++, result.timePlayed);
				row.GetField(index++, result.money);
				row.GetField<uint8, uint16>(index++, result.bankBagSlotCount);
				row.GetField<uint8, uint16>(index++, result.extraBagSlotCount);

				// Stays 0 if the account has no realm bags yet.
				row.GetField<uint8, uint16>(index++, result.realmBagSlotCount);

				// Load bind position and rotation
				row.GetField(index++, result.bindMap);
				row.GetField(index++, result.bindPosition.x);
				row.GetField(index++, result.bindPosition.y);
				row.GetField(index++, result.bindPosition.z);
				float bindFacing = 0.0f;
				row.GetField(index++, bindFacing);

				row.GetField(index++, result.groupId);

				// Load mood and per-context pose selections
				row.GetField(index++, result.moodEmote);
				row.GetField(index++, result.idlePoseEmote);
				row.GetField(index++, result.sitPoseEmote);
				row.GetField(index++, result.sleepPoseEmote);
				row.GetField<uint8, uint16>(index++, result.gmFlags);

				result.instanceId = InstanceId::from_string(instanceId).value_or(InstanceId());
				result.facing = Radian(facing);
				result.bindFacing = Radian(bindFacing);

				// Load character spell ids
				if(mysql::Select spellSelect(m_connection, "SELECT spell FROM character_spells WHERE `character` = " + std::to_string(characterId)); spellSelect.Success())
				{
					mysql::Row spellRow(spellSelect);
					while (spellRow)
					{
						uint32 spellId = 0;
						spellRow.GetField(0, spellId);
						result.spellIds.push_back(spellId);
						spellRow = mysql::Row::Next(spellSelect);
					}
				}
				else
				{
					PrintDatabaseError();
					throw mysql::Exception("Could not load character spells");
				}

				// Load unlocked emote ids
				if (mysql::Select emoteSelect(m_connection, "SELECT emote FROM character_emotes WHERE `character` = " + std::to_string(characterId)); emoteSelect.Success())
				{
					mysql::Row emoteRow(emoteSelect);
					while (emoteRow)
					{
						uint32 emoteId = 0;
						emoteRow.GetField(0, emoteId);
						result.emoteIds.push_back(emoteId);
						emoteRow = mysql::Row::Next(emoteSelect);
					}
				}
				else
				{
					PrintDatabaseError();
					throw mysql::Exception("Could not load character emotes");
				}

				// Load profession (trade skill) values and caps
				if (mysql::Select skillSelect(m_connection, "SELECT `skill`, `value`, `max` FROM `character_skills` WHERE `character` = " + std::to_string(characterId)); skillSelect.Success())
				{
					mysql::Row skillRow(skillSelect);
					while (skillRow)
					{
						TradeSkillData skill;
						skillRow.GetField(0, skill.skillId);
						skillRow.GetField(1, skill.value);
						skillRow.GetField(2, skill.max);
						result.tradeSkills.push_back(skill);
						skillRow = mysql::Row::Next(skillSelect);
					}
				}
				else
				{
					PrintDatabaseError();
					throw mysql::Exception("Could not load character trade skills");
				}

				LoadItems("`character_items` WHERE `owner` = " + std::to_string(characterId), result.items);
				LoadItems("`character_extra_bag_items` WHERE `owner` = " + std::to_string(characterId), result.items);
				LoadItems("`account_bag_items` WHERE `account_id` = " + std::to_string(accountId), result.items);

				// Load configuration
				mysql::Select customizationSelect(m_connection, "SELECT `property_group_id`, `property_value_id`, `scalar_value` FROM `character_customization` WHERE `character_id`=" + std::to_string(characterId));
				if (customizationSelect.Success())
				{
					mysql::Row customizationRow(customizationSelect);
					while (customizationRow)
					{
						uint32 propertyGroupId = 0;
						uint32 propertyValueId = 0;
						float scalarValue = 0.0f;
						customizationRow.GetField(0, propertyGroupId);
						if (customizationRow.GetField(1, propertyValueId))
						{
							result.configuration.chosenOptionPerGroup[propertyGroupId] = propertyValueId;
						}
						if (customizationRow.GetField(2, scalarValue))
						{
							result.configuration.scalarValues[propertyGroupId] = scalarValue;
						}
						customizationRow = mysql::Row::Next(customizationSelect);
					}
				}
				else
				{
					PrintDatabaseError();
					throw mysql::Exception("Could not load character customization data");
				}

				// Load quest data
				mysql::Select questSelect(m_connection,
					"SELECT `quest`, `status`, `explored`, `timer`, "
					"JSON_EXTRACT(`unit_kills`, '$[0]') AS `kill_count_0`, "
					"JSON_EXTRACT(`unit_kills`, '$[1]') AS `kill_count_1`, "
					"JSON_EXTRACT(`unit_kills`, '$[2]') AS `kill_count_2`, "
					"JSON_EXTRACT(`unit_kills`, '$[3]') AS `kill_count_3` "
					"FROM `character_quests` WHERE `character_id`=" + std::to_string(characterId));
				if (questSelect.Success())
				{
					mysql::Row questRow(questSelect);
					while (questRow)
					{
						// Read item data
						uint32 questId = 0;
						QuestStatusData data;
						questRow.GetField(0, questId);

						uint8 status = 0;
						questRow.GetField<uint8, uint16>(1, status);
						data.status = static_cast<QuestStatus>(status);

						questRow.GetField(2, data.explored);
						questRow.GetField(3, data.expiration);

						for (uint32 i = 0; i < 4; ++i)
						{
							uint16 counter = 0;
							questRow.GetField(4 + i, counter);
							data.creatures[i] = static_cast<uint8>(counter);
						}

						if (data.status == quest_status::Rewarded)
						{
							if (data.expiration > 0)
							{
								// Daily/weekly quest that is on cooldown until its stored reset time.
								result.repeatableQuestResets[questId] = data.expiration;
							}
							else
							{
								result.rewardedQuestIds.push_back(questId);
							}
						}
						else
						{
							result.questStatus[questId] = data;
						}

						// Next row
						questRow = mysql::Row::Next(questSelect);
					}
				}
				else
				{
					PrintDatabaseError();
					throw mysql::Exception("Could not load character quests");
				}

				// Load known classes (per-class level, xp and the attribute layout of their spending).
				mysql::Select classSelect(m_connection, "SELECT `class`, `level`, `xp`, `attr_layout`, `attr_0`, `attr_1`, `attr_2`, `attr_3`, `attr_4` FROM `character_classes` WHERE `character`=" + std::to_string(characterId));
				if (classSelect.Success())
				{
					mysql::Row classRow(classSelect);
					while (classRow)
					{
						CharacterClassData classData;
						classRow.GetField(0, classData.classId);
						classRow.GetField<uint8, uint16>(1, classData.classLevel);
						classRow.GetField(2, classData.classXp);
						classRow.GetField(3, classData.attributeLayout);

						// Layout 0: the row was last written by a server build that predates data-driven
						// attributes (e.g. after a rollback), which only maintains the legacy columns for
						// attribute ids 0 - 4 and leaves character_class_attributes stale. Rows written by
						// this build always carry a non-zero layout and are read from that table below.
						if (classData.attributeLayout == 0)
						{
							for (uint32 attribute = 0; attribute < 5; ++attribute)
							{
								classRow.GetField(4 + attribute, classData.attributePointsSpent[attribute]);
							}
						}

						result.knownClasses.push_back(std::move(classData));

						classRow = mysql::Row::Next(classSelect);
					}
				}
				else
				{
					PrintDatabaseError();
					throw mysql::Exception("Could not load character classes");
				}

				// Load per-class attribute spending (points bought per attribute id).
				mysql::Select attributeSelect(m_connection, "SELECT `class`, `attribute`, `points` FROM `character_class_attributes` WHERE `character`=" + std::to_string(characterId));
				if (attributeSelect.Success())
				{
					mysql::Row attributeRow(attributeSelect);
					while (attributeRow)
					{
						uint32 classId = 0, attribute = 0, points = 0;
						attributeRow.GetField(0, classId);
						attributeRow.GetField(1, attribute);
						attributeRow.GetField(2, points);

						const auto classIt = std::find_if(result.knownClasses.begin(), result.knownClasses.end(),
							[classId](const CharacterClassData& classData) { return classData.classId == classId; });
						if (classIt != result.knownClasses.end() && classIt->attributeLayout == 0)
						{
							// Spending of this class comes from the legacy columns (see above)
						}
						else if (classIt != result.knownClasses.end() && attribute < MaxAttributes)
						{
							classIt->attributePointsSpent[attribute] = points;
						}
						else
						{
							WLOG("Ignoring attribute spending of character " << characterId << " for class " << classId << ", attribute " << attribute);
						}

						attributeRow = mysql::Row::Next(attributeSelect);
					}
				}
				else
				{
					PrintDatabaseError();
					throw mysql::Exception("Could not load character class attributes");
				}

				// Defensive fallback: ensure the active class always exists (e.g. legacy characters or
				// freshly created ones whose class row is somehow missing). Attribute spending starts
				// empty; per-class attribute spending lives in `character_classes`.
				if (result.knownClasses.empty())
				{
					CharacterClassData classData;
					classData.classId = result.classId;
					classData.classLevel = 1;
					result.knownClasses.push_back(std::move(classData));
				}

				// Load talent data (scoped per class). Each rank is assigned to the owning class,
				// falling back to the active class if its class row is somehow missing.
				mysql::Select talentSelect(m_connection, "SELECT `talent`, `rank`, `class` FROM `character_talents` WHERE `character`=" + std::to_string(characterId));
				if (talentSelect.Success())
				{
					mysql::Row talentRow(talentSelect);
					while (talentRow)
					{
						uint32 talentId = 0;
						uint8 rank = 0;
						uint32 talentClassId = 0;
						talentRow.GetField(0, talentId);
						talentRow.GetField<uint8, uint16>(1, rank);
						talentRow.GetField(2, talentClassId);

						CharacterClassData* target = nullptr;
						for (auto& classData : result.knownClasses)
						{
							if (classData.classId == talentClassId)
							{
								target = &classData;
								break;
							}
						}
						if (!target)
						{
							for (auto& classData : result.knownClasses)
							{
								if (classData.classId == result.classId)
								{
									target = &classData;
									break;
								}
							}
						}
						if (target)
						{
							target->talentRanks[talentId] = rank;
						}

						// Next row
						talentRow = mysql::Row::Next(talentSelect);
					}
				}
				else
				{
					PrintDatabaseError();
					throw mysql::Exception("Could not load character talents");
				}

				// Load persisted auras (header rows; stored as remaining duration so offline time
				// does not elapse). The `slot` maps each header to its child effect rows below.
				std::unordered_map<uint32, size_t> auraSlotToIndex;
				mysql::Select auraSelect(m_connection,
					"SELECT `slot`, `spell`, `caster`, `remaining_duration`, `stacks`, `realtime` "
					"FROM `character_auras` WHERE `character_id`=" + std::to_string(characterId));
				if (auraSelect.Success())
				{
					mysql::Row auraRow(auraSelect);
					while (auraRow)
					{
						uint32 slot = 0;
						auraRow.GetField(0, slot);

						PersistentAuraData aura;
						auraRow.GetField(1, aura.spellId);
						auraRow.GetField(2, aura.casterId);
						auraRow.GetField(3, aura.remainingDuration);

						uint32 stacks = 1;
						auraRow.GetField(4, stacks);
						aura.stackCount = (stacks < 1) ? 1 : stacks;

						uint8 realtime = 0;
						auraRow.GetField<uint8, uint16>(5, realtime);
						aura.realtime = (realtime != 0);

						auraSlotToIndex[slot] = result.auras.size();
						result.auras.push_back(std::move(aura));
						auraRow = mysql::Row::Next(auraSelect);
					}
				}
				else
				{
					PrintDatabaseError();
					throw mysql::Exception("Could not load character auras");
				}

				// Load aura effect rows and attach them to their parent aura by slot.
				mysql::Select auraEffectSelect(m_connection,
					"SELECT `slot`, `effect_index`, `base_points` "
					"FROM `character_aura_effects` WHERE `character_id`=" + std::to_string(characterId));
				if (auraEffectSelect.Success())
				{
					mysql::Row effectRow(auraEffectSelect);
					while (effectRow)
					{
						uint32 slot = 0;
						PersistentAuraEffect effect;
						effectRow.GetField(0, slot);
						effectRow.GetField(1, effect.effectIndex);
						effectRow.GetField(2, effect.basePoints);

						const auto it = auraSlotToIndex.find(slot);
						if (it != auraSlotToIndex.end())
						{
							result.auras[it->second].effects.push_back(effect);
						}

						effectRow = mysql::Row::Next(auraEffectSelect);
					}
				}
				else
				{
					PrintDatabaseError();
					throw mysql::Exception("Could not load character aura effects");
				}

				// Load persisted spell cooldowns (realtime). Expired cooldowns are dropped and pruned.
				const GameTime nowSeconds = static_cast<GameTime>(::time(nullptr));
				std::vector<uint32> expiredCooldownSpells;
				mysql::Select cooldownSelect(m_connection,
					"SELECT `spell`, `end_time` FROM `character_spell_cooldowns` WHERE `character_id`=" + std::to_string(characterId));
				if (cooldownSelect.Success())
				{
					mysql::Row cooldownRow(cooldownSelect);
					while (cooldownRow)
					{
						uint32 spellId = 0;
						GameTime endTime = 0;
						cooldownRow.GetField(0, spellId);
						cooldownRow.GetField(1, endTime);

						if (endTime > nowSeconds)
						{
							PersistentCooldownData cooldown;
							cooldown.spellId = spellId;
							cooldown.remainingMs = (endTime - nowSeconds) * 1000;
							result.cooldowns.push_back(cooldown);
						}
						else
						{
							expiredCooldownSpells.push_back(spellId);
						}

						cooldownRow = mysql::Row::Next(cooldownSelect);
					}
				}
				else
				{
					PrintDatabaseError();
					throw mysql::Exception("Could not load character cooldowns");
				}

				// Prune expired cooldown rows so they don't accumulate over time.
				if (!expiredCooldownSpells.empty())
				{
					std::ostringstream deleteStream;
					deleteStream << "DELETE FROM `character_spell_cooldowns` WHERE `character_id`=" << characterId << " AND `spell` IN (";
					for (size_t i = 0; i < expiredCooldownSpells.size(); ++i)
					{
						if (i > 0)
						{
							deleteStream << ",";
						}
						deleteStream << expiredCooldownSpells[i];
					}
					deleteStream << ");";
					m_connection.Execute(deleteStream.str());
				}

				// Load guild membership
				mysql::Select guildSelect(m_connection, std::format("SELECT `guild_id` FROM `guild_members` WHERE `guid`='{0}' LIMIT 1", characterId));
				if (guildSelect.Success())
				{
					if (const mysql::Row guildRow(guildSelect); guildRow)
					{
						uint32 guildId = 0;
						guildRow.GetField(0, guildId);
						result.guildId = guildId;
					}
				}
				else
				{
					PrintDatabaseError();
					throw mysql::Exception("Could not load character guild membership");
				}

				const GameTime endTime = GetAsyncTimeMs();
				DLOG("Character data loaded in " << endTime - startTime << " ms");

				return result;
			}
		}
		else
		{
			// There was an error
			PrintDatabaseError();
		}

		return {};
	}

	std::optional<WorldCreationResult> MySQLDatabase::CreateWorld(const String& name, const String& s, const String& v)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		{
			// The table has no unique key for the name, which old rows could violate.
			mysql::Select select(m_connection, "SELECT 1 FROM `world` WHERE `name` = '" + m_connection.EscapeString(name) + "' LIMIT 1");
			ThrowUnless(select.Success());
			if (mysql::Row(select))
			{
				return WorldCreationResult::WorldNameAlreadyInUse;
			}
		}

		if (!m_connection.Execute("INSERT INTO world (name, s, v) VALUES ('"
			+ m_connection.EscapeString(name) + "', '"
			+ m_connection.EscapeString(s) + "', '"
			+ m_connection.EscapeString(v) + "')"))
		{
			PrintDatabaseError();

			const auto errorCode = m_connection.GetErrorCode();
			if (errorCode == 1062)
			{
				return WorldCreationResult::WorldNameAlreadyInUse;
			}

			throw mysql::Exception("Could not create world");
		}

		return WorldCreationResult::Success;
	}

	std::optional<HubStateData> MySQLDatabase::StartHub()
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		if (!m_connection.Execute("INSERT INTO `hub_state` (`id`, `starts`, `next_worker`, `next_node`) VALUES (1, 1, 1, 1) ON DUPLICATE KEY UPDATE `starts` = `starts` + 1"))
		{
			PrintDatabaseError();
			return std::nullopt;
		}

		HubStateData data;
		{
			mysql::Select select(m_connection, "SELECT `starts`, `next_worker`, `next_node`, `shutdown_at`, `time_offset`, `is_time_changed` FROM `hub_state` WHERE `id` = 1");
			const mysql::Row row(select);
			if (!select.Success() || !row)
			{
				PrintDatabaseError();
				return std::nullopt;
			}

			uint16 isTimeChanged = 0;
			row.GetField(0, data.starts);
			row.GetField(1, data.nextWorker);
			row.GetField(2, data.nextNode);
			row.GetField(3, data.shutdownAt);
			row.GetField(4, data.timeOffset);
			row.GetField(5, isTimeChanged);
			data.isTimeChanged = isTimeChanged != 0;
		}

		mysql::Select members(m_connection, "SELECT `kind`, `number`, `name` FROM `hub_member` ORDER BY `kind`, `number`");
		if (!members.Success())
		{
			PrintDatabaseError();
			return std::nullopt;
		}
		for (mysql::Row row(members); row; row = mysql::Row::Next(members))
		{
			uint16 kind = 0;
			HubMember member;
			row.GetField(0, kind);
			row.GetField(1, member.number);
			row.GetField(2, member.name);
			member.kind = static_cast<LinkKind>(kind);
			data.members.push_back(std::move(member));
		}

		mysql::Select switches(m_connection, "SELECT `subsystem`, `is_enabled` FROM `subsystem_switch`");
		if (!switches.Success())
		{
			PrintDatabaseError();
			return std::nullopt;
		}
		for (mysql::Row row(switches); row; row = mysql::Row::Next(switches))
		{
			uint16 subsystem = 0;
			uint16 isEnabled = 0;
			row.GetField(0, subsystem);
			row.GetField(1, isEnabled);
			data.switches.emplace_back(static_cast<uint8>(subsystem), isEnabled != 0);
		}
		return data;
	}

	void MySQLDatabase::AddHubMember(const HubMember& member)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		const auto kind = static_cast<uint32>(member.kind);
		const String name = m_connection.EscapeString(member.name);
		mysql::Transaction transaction(m_connection);
		ExecuteOrThrow(std::format("UPDATE `hub_state` SET `{}` = {} WHERE `id` = 1", member.kind == LinkKind::Worker ? "next_worker" : "next_node", member.number + 1));
		ExecuteOrThrow(std::format("DELETE FROM `hub_member` WHERE `kind` = {} AND (`name` = '{}' OR `number` = {})", kind, name, member.number));
		ExecuteOrThrow(std::format("INSERT INTO `hub_member` (`kind`, `number`, `name`) VALUES ({}, {}, '{}')", kind, member.number, name));
		transaction.Commit();
	}

	void MySQLDatabase::RemoveHubMember(const LinkKind kind, const uint64 number)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);
		ExecuteOrThrow(std::format("DELETE FROM `hub_member` WHERE `kind` = {} AND `number` = {}", static_cast<uint32>(kind), number));
	}

	void MySQLDatabase::ForgetHub()
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		mysql::Transaction transaction(m_connection);
		ExecuteOrThrow("DELETE FROM `hub_member`");
		ExecuteOrThrow("DELETE FROM `subsystem_switch`");
		ExecuteOrThrow("UPDATE `hub_state` SET `shutdown_at` = 0, `time_offset` = 0, `is_time_changed` = 0 WHERE `id` = 1");
		transaction.Commit();
	}

	void MySQLDatabase::SetRealmShutdown(const uint64 at)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);
		ExecuteOrThrow(std::format("UPDATE `hub_state` SET `shutdown_at` = {} WHERE `id` = 1", at));
	}

	void MySQLDatabase::SetRealmTime(const uint64 offset, const bool isChanged)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);
		ExecuteOrThrow(std::format("UPDATE `hub_state` SET `time_offset` = {}, `is_time_changed` = {} WHERE `id` = 1", offset, isChanged ? 1 : 0));
	}

	void MySQLDatabase::SetSubsystemSwitch(const uint8 subsystem, const bool isEnabled)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);
		ExecuteOrThrow(std::format("REPLACE INTO `subsystem_switch` (`subsystem`, `is_enabled`) VALUES ({}, {})", static_cast<uint32>(subsystem), isEnabled ? 1 : 0));
	}

	std::optional<DungeonData> MySQLDatabase::LoadDungeons()
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		DungeonData data;
		mysql::Select bindings(m_connection, "SELECT `owner_kind`, `owner`, `map`, `instance` FROM `dungeon_binding`");
		if (!bindings.Success())
		{
			PrintDatabaseError();
			return std::nullopt;
		}
		for (mysql::Row row(bindings); row; row = mysql::Row::Next(bindings))
		{
			uint16 kind = 0;
			String instance;
			DungeonBinding binding;
			row.GetField(0, kind);
			row.GetField(1, binding.owner);
			row.GetField(2, binding.map);
			row.GetField(3, instance);
			binding.kind = static_cast<BindingOwner>(kind);
			binding.instance = InstanceId::from_string(instance).value_or(InstanceId());
			data.bindings.push_back(binding);
		}

		mysql::Select entrances(m_connection, "SELECT `character_id`, `map`, `x`, `y`, `z`, `facing`, `instance` FROM `dungeon_entrance`");
		if (!entrances.Success())
		{
			PrintDatabaseError();
			return std::nullopt;
		}
		for (mysql::Row row(entrances); row; row = mysql::Row::Next(entrances))
		{
			String instance;
			StoredEntrance entrance;
			row.GetField(0, entrance.character);
			row.GetField(1, entrance.map);
			row.GetField(2, entrance.position.x);
			row.GetField(3, entrance.position.y);
			row.GetField(4, entrance.position.z);
			row.GetField(5, entrance.facing);
			row.GetField(6, instance);
			entrance.instance = InstanceId::from_string(instance).value_or(InstanceId());
			data.entrances.push_back(entrance);
		}
		return data;
	}

	void MySQLDatabase::StoreDungeonBinding(const DungeonBinding& binding)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);
		ExecuteOrThrow(std::format("REPLACE INTO `dungeon_binding` (`owner_kind`, `owner`, `map`, `instance`) VALUES ({}, {}, {}, '{}')",
			static_cast<uint32>(binding.kind), binding.owner, binding.map, binding.instance.to_string()));
	}

	void MySQLDatabase::RemoveDungeonBinding(const BindingOwner kind, const uint64 owner, const MapId map)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);
		ExecuteOrThrow(std::format("DELETE FROM `dungeon_binding` WHERE `owner_kind` = {} AND `owner` = {} AND `map` = {}", static_cast<uint32>(kind), owner, map));
	}

	void MySQLDatabase::StoreDungeonEntrance(const StoredEntrance& entrance)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);
		ExecuteOrThrow(std::format("REPLACE INTO `dungeon_entrance` (`character_id`, `map`, `x`, `y`, `z`, `facing`, `instance`) VALUES ({}, {}, {}, {}, {}, {}, '{}')",
			entrance.character, entrance.map, entrance.position.x, entrance.position.y, entrance.position.z, entrance.facing, entrance.instance.to_string()));
	}

	void MySQLDatabase::RemoveDungeonEntrance(const uint64 character)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);
		ExecuteOrThrow(std::format("DELETE FROM `dungeon_entrance` WHERE `character_id` = {}", character));
	}

	std::optional<WorkerAuthData> MySQLDatabase::GetWorkerAuthData(const String name)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		mysql::Select select(m_connection, "SELECT id,name,s,v FROM worker WHERE name = '" + m_connection.EscapeString(name) + "' LIMIT 1");
		if (!select.Success())
		{
			PrintDatabaseError();
			return {};
		}

		mysql::Row row(select);
		if (!row)
		{
			return {};
		}

		WorkerAuthData data;
		row.GetField(0, data.id);
		row.GetField(1, data.name);
		row.GetField(2, data.s);
		row.GetField(3, data.v);
		return data;
	}

	std::optional<WorkerCreationResult> MySQLDatabase::CreateWorker(const String& name, const String& s, const String& v)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		if (!m_connection.Execute("INSERT INTO worker (name, s, v) VALUES ('"
			+ m_connection.EscapeString(name) + "', '"
			+ m_connection.EscapeString(s) + "', '"
			+ m_connection.EscapeString(v) + "')"))
		{
			PrintDatabaseError();
			if (m_connection.GetErrorCode() == 1062)
			{
				return WorkerCreationResult::WorkerNameAlreadyInUse;
			}

			throw mysql::Exception("Could not create worker");
		}

		return WorkerCreationResult::Success;
	}

	std::optional<std::vector<WorldListEntry>> MySQLDatabase::ListWorlds()
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		mysql::Select select(m_connection, "SELECT `id`, `name`, COALESCE(`last_login`, ''), COALESCE(`last_ip`, ''), COALESCE(`last_build`, '') FROM `world` ORDER BY `name`, `id`");
		if (!select.Success())
		{
			PrintDatabaseError();
			return {};
		}

		std::vector<WorldListEntry> worlds;
		for (mysql::Row row(select); row; row = mysql::Row::Next(select))
		{
			WorldListEntry& world = worlds.emplace_back();
			row.GetField(0, world.id);
			row.GetField(1, world.name);
			row.GetField(2, world.lastLogin);
			row.GetField(3, world.lastIp);
			row.GetField(4, world.lastBuild);
		}
		return worlds;
	}

	bool MySQLDatabase::DeleteWorld(const uint64 worldId)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		ExecuteOrThrow("DELETE FROM `world` WHERE `id` = " + std::to_string(worldId));
		return mysql_affected_rows(m_connection.GetHandle()) > 0;
	}

	bool MySQLDatabase::SetWorldPassword(const uint64 worldId, const String& s, const String& v)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		// The salt is random, so the row always changes.
		ExecuteOrThrow("UPDATE `world` SET `s` = '" + m_connection.EscapeString(s) + "', `v` = '" + m_connection.EscapeString(v) + "' WHERE `id` = " + std::to_string(worldId));
		return mysql_affected_rows(m_connection.GetHandle()) > 0;
	}

	void MySQLDatabase::ChatMessage(const uint64 characterId, const uint16 type, const String message)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		if (!m_connection.Execute("INSERT INTO character_chat (`character`, `type`, `message`, `timestamp`) VALUES ("
			+ std::to_string(characterId) + ", "
			+ std::to_string(type) + ", '"
			+ m_connection.EscapeString(message) + "', NOW())"))
		{
			PrintDatabaseError();
			throw mysql::Exception("Could not save chat message to database");
		}
	}
	
	namespace
	{
		/// Puts rows together for one INSERT.
		class RowList final
		{
		public:
			/// Starts a row.
			std::ostringstream& Add()
			{
				m_text << (m_isEmpty ? "" : ",");
				m_isEmpty = false;
				return m_text;
			}

			/// Adds the statement that writes the rows, unless there are none.
			/// @param into Table and columns.
			void AppendTo(std::vector<String>& statements, const char* into) const
			{
				if (!m_isEmpty)
				{
					statements.push_back(String("INSERT INTO ") + into + " VALUES " + m_text.str() + ";");
				}
			}

		private:
			std::ostringstream m_text;
			bool m_isEmpty = true;
		};

		void AppendCharacterStatement(std::vector<String>& statements, const uint64 characterId, const CharacterSave& save)
		{
			statements.push_back(String("UPDATE characters SET ")
				+ "map = '" + std::to_string(save.map) + "'"
				+ ", level = '" + std::to_string(save.level) + "'"
				+ ", class = " + std::to_string(save.activeClass)
				+ ", x = '" + std::to_string(save.position.x) + "'"
				+ ", y = '" + std::to_string(save.position.y) + "'"
				+ ", z = '" + std::to_string(save.position.z) + "'"
				+ ", o = '" + std::to_string(save.facing.GetValueRadians()) + "'"
				+ ", xp = " + std::to_string(save.xp)
				+ ", hp = " + std::to_string(save.health)
				+ ", mana = " + std::to_string(save.mana)
				+ ", rage = " + std::to_string(save.rage)
				+ ", energy = " + std::to_string(save.energy)
				+ ", timePlayed = " + std::to_string(save.timePlayed)
				+ ", money = " + std::to_string(save.money)
				+ ", bank_bag_slots = " + std::to_string(save.bankBagSlots)
				+ ", extra_bag_slots = " + std::to_string(save.extraBagSlots)
				+ ", bind_map = " + std::to_string(save.bindMap)
				+ ", bind_x = " + std::to_string(save.bindPosition.x)
				+ ", bind_y = " + std::to_string(save.bindPosition.y)
				+ ", bind_z = " + std::to_string(save.bindPosition.z)
				+ ", bind_o = " + std::to_string(save.bindFacing.GetValueRadians())
				+ ", mood_emote = " + std::to_string(save.moodEmote)
				+ ", idle_pose = " + std::to_string(save.idlePoseEmote)
				+ ", sit_pose = " + std::to_string(save.sitPoseEmote)
				+ ", sleep_pose = " + std::to_string(save.sleepPoseEmote)
				+ " WHERE id = '" + std::to_string(characterId) + "' LIMIT 1");
		}

		/// Does nothing for a character whose account was deleted.
		void AppendRealmBagSlotStatement(std::vector<String>& statements, const uint64 characterId, const uint32 slots)
		{
			statements.push_back(std::format(
				"INSERT INTO `account_bags` (`account_id`, `slots`, `holder`) "
				"SELECT c.`account_id`, {1}, c.`id` FROM `characters` c WHERE c.`id` = {0} AND c.`account_id` IS NOT NULL "
				"ON DUPLICATE KEY UPDATE `slots` = IF(`account_bags`.`holder` IN (0, {0}), {1}, `account_bags`.`slots`);"
				, characterId, slots));
		}

		void AppendClassStatements(std::vector<String>& statements, const uint64 characterId, const std::vector<CharacterClassData>& knownClasses)
		{
			statements.push_back(std::format("DELETE FROM `character_class_attributes` WHERE `character`={0};", characterId));
			statements.push_back(std::format("DELETE FROM `character_classes` WHERE `character`={0};", characterId));
			statements.push_back(std::format("DELETE FROM `character_talents` WHERE `character`={0};", characterId));

			RowList classes;
			RowList attributes;
			RowList talents;
			for (const auto& classData : knownClasses)
			{
				// attr_0 .. attr_4 are legacy columns, still written for attribute ids 0 - 4 so that a rolled
				// back server build reads current values (see 20261029_1_data_driven_attributes.sql).
				std::ostringstream& row = classes.Add();
				row << "(" << characterId
					<< "," << classData.classId
					<< "," << static_cast<uint32>(classData.classLevel)
					<< "," << classData.classXp;
				for (uint32 attribute = 0; attribute < 5; ++attribute)
				{
					row << "," << classData.attributePointsSpent[attribute];
				}
				row << "," << classData.attributeLayout << ")";

				for (uint32 attribute = 0; attribute < MaxAttributes; ++attribute)
				{
					if (classData.attributePointsSpent[attribute] != 0)
					{
						attributes.Add() << "(" << characterId << "," << classData.classId << "," << attribute << "," << classData.attributePointsSpent[attribute] << ")";
					}
				}

				for (const auto& [talentId, rank] : classData.talentRanks)
				{
					talents.Add() << "(" << characterId << "," << classData.classId << "," << talentId << "," << static_cast<uint32>(rank) << ")";
				}
			}

			classes.AppendTo(statements, "`character_classes` (`character`, `class`, `level`, `xp`, `attr_0`, `attr_1`, `attr_2`, `attr_3`, `attr_4`, `attr_layout`)");
			attributes.AppendTo(statements, "`character_class_attributes` (`character`, `class`, `attribute`, `points`)");
			talents.AppendTo(statements, "`character_talents` (`character`, `class`, `talent`, `rank`)");
		}

		void AppendAuraStatements(std::vector<String>& statements, const uint64 characterId, const std::vector<PersistentAuraData>& auras)
		{
			// Deleting the header rows cascades to `character_aura_effects`.
			statements.push_back(std::format("DELETE FROM `character_auras` WHERE `character_id`={0};", characterId));

			RowList headers;
			RowList effects;
			uint32 slot = 0;
			for (const auto& aura : auras)
			{
				headers.Add() << "(" << characterId
					<< "," << slot
					<< "," << aura.spellId
					<< "," << aura.casterId
					<< "," << aura.remainingDuration
					<< "," << aura.stackCount
					<< "," << (aura.realtime ? 1 : 0)
					<< ")";
				for (const auto& effect : aura.effects)
				{
					effects.Add() << "(" << characterId << "," << slot << "," << effect.effectIndex << "," << effect.basePoints << ")";
				}
				++slot;
			}

			// The headers first, the effects refer to them.
			headers.AppendTo(statements, "`character_auras` (`character_id`, `slot`, `spell`, `caster`, `remaining_duration`, `stacks`, `realtime`)");
			effects.AppendTo(statements, "`character_aura_effects` (`character_id`, `slot`, `effect_index`, `base_points`)");
		}
	}

	SaveResult MySQLDatabase::SaveCharacter(const uint64 characterId, const uint64 session, const CharacterSave& save)
	{
		std::vector<String> statements;
		AppendCharacterStatement(statements, characterId, save);
		AppendRealmBagSlotStatement(statements, characterId, save.realmBagSlots);

		statements.push_back(std::format("DELETE FROM `character_spells` WHERE `character`={0};", characterId));
		RowList spells;
		for (const uint32 spellId : save.spells)
		{
			spells.Add() << "(" << characterId << "," << spellId << ")";
		}
		spells.AppendTo(statements, "`character_spells` (`character`, `spell`)");

		statements.push_back(std::format("DELETE FROM `character_emotes` WHERE `character`={0};", characterId));
		RowList emotes;
		for (const uint32 emoteId : save.emotes)
		{
			emotes.Add() << "(" << characterId << "," << emoteId << ")";
		}
		emotes.AppendTo(statements, "`character_emotes` (`character`, `emote`)");

		AppendClassStatements(statements, characterId, save.classes);
		AppendAuraStatements(statements, characterId, save.auras);

		statements.push_back(std::format("DELETE FROM `character_skills` WHERE `character`={0};", characterId));
		RowList skills;
		for (const auto& skill : save.tradeSkills)
		{
			skills.Add() << "(" << characterId << "," << skill.skillId << "," << skill.value << "," << skill.max << ")";
		}
		skills.AppendTo(statements, "`character_skills` (`character`, `skill`, `value`, `max`)");

		statements.push_back(std::format("DELETE FROM `character_spell_cooldowns` WHERE `character_id`={0};", characterId));
		RowList cooldowns;
		for (const auto& [spellId, endTime] : save.cooldownEnds)
		{
			cooldowns.Add() << "(" << characterId << "," << spellId << "," << endTime << ")";
		}
		cooldowns.AppendTo(statements, "`character_spell_cooldowns` (`character_id`, `spell`, `end_time`)");

		return WriteWithLockRetry("save the character", characterId, session, statements, true);
	}

	std::optional<ActionButtons> MySQLDatabase::GetActionButtons(uint64 characterId, uint32 classId)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		mysql::Select select(m_connection,
			std::format("SELECT `button`, `action`, `type` FROM `character_actions` WHERE `character_id`={0} AND `class`={1} LIMIT {2}"
				, characterId, classId, MaxActionButtons));
		if (select.Success())
		{
			ActionButtons buttons;

			mysql::Row row(select);
			while (row)
			{
				uint8 slot = 0;
				row.GetField<uint8, uint16>(0, slot);

				// Rows of a build with more action bars than this one must not write past the array.
				if (slot >= buttons.size())
				{
					WLOG("Ignoring action button in unknown slot " << static_cast<uint32>(slot) << " of character " << characterId);
					row = mysql::Row::Next(select);
					continue;
				}

				ActionButton& button = buttons[slot];
				row.GetField(1, button.action);
				row.GetField<ActionButtonType, uint16>(2, button.type);

				// Next row
				row = mysql::Row::Next(select);
			}

			return buttons;
		}

		// There was an error
		PrintDatabaseError();
		return {};
	}

	SaveResult MySQLDatabase::SetCharacterActionButtons(const uint64 characterId, const uint64 session, const uint32 classId, const ActionButtons& buttons)
	{
		std::vector<String> statements{ std::format("DELETE FROM `character_actions` WHERE `character_id`={0} AND `class`={1}", characterId, classId) };

		RowList rows;
		for (size_t slot = 0; slot < buttons.size(); ++slot)
		{
			if (buttons[slot].type != action_button_type::None)
			{
				rows.Add() << "(" << characterId << "," << classId << "," << slot << "," << buttons[slot].action << "," << static_cast<uint32>(buttons[slot].type) << ")";
			}
		}
		rows.AppendTo(statements, "`character_actions` (`character_id`, `class`, `button`, `action`, `type`)");

		return WriteWithLockRetry("save the action bar", characterId, session, statements);
	}

	SaveResult MySQLDatabase::SetQuestData(const uint64 characterId, const uint64 session, const uint32 questId, const QuestStatusData& data)
	{
		// Was the quest abandoned?
		String query;
		if (data.status == quest_status::Available)
		{
			query = std::format(
				"DELETE FROM `character_quests` WHERE `character_id` = {0} AND `quest` = {1} LIMIT 1"
				, characterId
				, questId
			);
		}
		else
		{
			query = std::format(
				"INSERT INTO `character_quests` (`character_id`, `quest`, `status`, `explored`, `timer`, `unit_kills`) VALUES "
				"({0}, {1}, {2}, {3}, {4}, JSON_ARRAY({5}, {6}, {7}, {8})) "
				"ON DUPLICATE KEY UPDATE `status`={2}, `explored`={3}, `timer`={4}, `unit_kills`=JSON_ARRAY({5}, {6}, {7}, {8})"
				, characterId
				, questId
				, static_cast<uint32>(data.status)
				, (data.explored ? 1 : 0)
				, data.expiration
				, data.creatures[0]
				, data.creatures[1]
				, data.creatures[2]
				, data.creatures[3]
			);
		}

		return WriteWithLockRetry("save a quest", characterId, session, { query });
	}

	std::optional<uint64> MySQLDatabase::RaiseSessionNumber(const uint64 characterId, const uint64 played)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		// Waits for the writes that are being done with the old number.
		const ShortLockWait shortWait(m_connection);
		if (!shortWait.IsSet())
		{
			return std::nullopt;
		}
		const bool isRaised = m_connection.Execute(played == 0
			// MySQL assigns from left to right: the second one gets the new number.
			? std::format("UPDATE `characters` SET `session_number` = `session_number` + 1, `session_played` = `session_number`, `session_node` = 0 WHERE `id` = {0};", characterId)
			: std::format("UPDATE `characters` SET `session_number` = `session_number` + 1 WHERE `id` = {0} AND `session_played` = {1};", characterId, played));
		if (!isRaised)
		{
			PrintDatabaseError();
			return std::nullopt;
		}

		mysql::Select select(m_connection, std::format("SELECT `session_number`, `session_played` FROM `characters` WHERE `id` = {0};", characterId));
		if (!select.Success())
		{
			PrintDatabaseError();
			return std::nullopt;
		}

		const mysql::Row row(select);
		if (!row)
		{
			return 0;
		}

		uint64 session = 0;
		uint64 lastPlayed = 0;
		row.GetField(0, session);
		row.GetField(1, lastPlayed);
		return played == 0 || played == lastPlayed ? session : 0;
	}

	void MySQLDatabase::SetSessionNode(const uint64 characterId, const uint64 session, const uint64 node)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);
		ExecuteOrThrow(std::format("UPDATE `characters` SET `session_node` = {2} WHERE `id` = {0} AND `session_number` = {1};", characterId, session, node));
	}

	std::optional<uint64> MySQLDatabase::GetSessionNode(const uint64 characterId)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		mysql::Select select(m_connection, std::format("SELECT `session_node` FROM `characters` WHERE `id` = {0};", characterId));
		if (!select.Success())
		{
			PrintDatabaseError();
			return std::nullopt;
		}

		uint64 node = 0;
		if (const mysql::Row row(select); row)
		{
			row.GetField(0, node);
		}
		return node;
	}

	std::optional<CharacterLocationData> MySQLDatabase::GetCharacterLocationDataByName(String characterName)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		mysql::Select select(m_connection, std::format("SELECT id, map, x, y, z, o FROM characters WHERE name = '{0}' LIMIT 1",
			m_connection.EscapeString(characterName)));
		if (select.Success())
		{
			mysql::Row row(select);
			if (row)
			{
				// Create the structure and fill it with data
				CharacterLocationData data{};
				row.GetField(0, data.characterId);
				row.GetField(1, data.map);
				row.GetField(2, data.position.x);
				row.GetField(3, data.position.y);
				row.GetField(4, data.position.z);

				float facingRadianValue;
				row.GetField(5, facingRadianValue);
				data.facing = Radian(facingRadianValue);

				return std::optional<CharacterLocationData>(data);
			}
		}
		else
		{
			// There was an error
			PrintDatabaseError();
		}

		return {};
	}

	std::optional<DatabaseId> MySQLDatabase::GetCharacterIdByName(String characterName)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		mysql::Select select(m_connection, std::format("SELECT id FROM characters WHERE name = '{0}' LIMIT 1",
			m_connection.EscapeString(characterName)));
		if (select.Success())
		{
			mysql::Row row(select);
			if (row)
			{
				// Create the structure and fill it with data
				DatabaseId characterId;
				row.GetField(0, characterId);
				return characterId;
			}
		}
		else
		{
			// There was an error
			PrintDatabaseError();
		}

		return {};
	}

	void MySQLDatabase::TeleportCharacterByName(String characterName, uint32 map, Vector3 position, Radian orientation)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		if (!m_connection.Execute(std::format(
			"UPDATE `characters` SET map = '{0}', x = '{1}', y = '{2}', z = '{3}', o = '{4}' WHERE name = '{5}' LIMIT 1"
			, map
			, position.x
			, position.y
			, position.z
			, orientation.GetValueRadians()
			, m_connection.EscapeString(characterName)
		)))
		{
			PrintDatabaseError();
			throw mysql::Exception(m_connection.GetErrorMessage());
		}
	}

	void MySQLDatabase::CreateGroup(uint64 id, uint64 leaderGuid, uint8 lootMethod, uint8 lootThreshold)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		try
		{
			mysql::Transaction transaction(m_connection);

			if (!m_connection.Execute(std::format(
				"INSERT INTO `group` (`id`, `leader`, `loot_method`, `loot_treshold`) VALUES ('{0}', '{1}', '{2}', '{3}')"
				, id
				, leaderGuid
				, lootMethod
				, lootThreshold
			)))
			{
				PrintDatabaseError();
				throw mysql::Exception(m_connection.GetErrorMessage());
			}

			if (!m_connection.Execute(std::format(
				"INSERT INTO `group_members` (`group`, `guid`) VALUES ('{0}', '{1}')"
				, id
				, leaderGuid
			)))
			{
				PrintDatabaseError();
				throw mysql::Exception(m_connection.GetErrorMessage());
			}

			if (!m_connection.Execute(std::format(
				"UPDATE `characters` SET `last_group` = '{0}' WHERE `id` = '{1}' LIMIT 1"
				, id
				, leaderGuid
			)))
			{
				PrintDatabaseError();
				throw mysql::Exception(m_connection.GetErrorMessage());
			}

			transaction.Commit();
		}
		catch (const mysql::Exception& e)
		{
			ELOG("Could not create group: " << e.what());
			throw;
		}
	}

	void MySQLDatabase::SetGroupLootMethod(uint64 groupId, uint8 lootMethod, uint64 lootMaster, uint8 lootThreshold)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		if (!m_connection.Execute(std::format(
			"UPDATE `group` SET `loot_method` = '{0}', `loot_master` = {1}, `loot_treshold` = '{2}' WHERE `id` = '{3}' LIMIT 1"
			, lootMethod
			, lootMaster ? std::format("'{}'", lootMaster) : "NULL"
			, lootThreshold
			, groupId
		)))
		{
			PrintDatabaseError();
		}
	}

	void MySQLDatabase::SetGroupLeader(uint64 groupId, uint64 leaderGuid)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		if (!m_connection.Execute(std::format(
			"UPDATE `group` SET `leader` = '{0}' WHERE `id` = '{1}' LIMIT 1"
			, leaderGuid
			, groupId
		)))
		{
			PrintDatabaseError();
			throw mysql::Exception(m_connection.GetErrorMessage());
		}
	}

	void MySQLDatabase::AddGroupMember(uint64 groupId, uint64 memberGuid)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		try
		{
			mysql::Transaction transaction(m_connection);

			if (!m_connection.Execute(std::format(
				"INSERT INTO `group_members` (`group`, `guid`) VALUES ('{0}', '{1}')"
				, groupId
				, memberGuid
			)))
			{
				PrintDatabaseError();
				throw mysql::Exception(m_connection.GetErrorMessage());
			}

			if (!m_connection.Execute(std::format(
				"UPDATE `characters` SET `last_group` = '{0}' WHERE `id` = '{1}' LIMIT 1"
				, groupId
				, memberGuid
			)))
			{
				PrintDatabaseError();
				throw mysql::Exception(m_connection.GetErrorMessage());
			}

			transaction.Commit();
		}
		catch (const mysql::Exception& e)
		{
			ELOG("Could not add group member: " << e.what());
			throw;
		}
	}

	void MySQLDatabase::RemoveGroupMember(uint64 groupId, uint64 memberGuid)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		try
		{
			mysql::Transaction transaction(m_connection);

			if (!m_connection.Execute(std::format(
				"DELETE FROM `group_members` WHERE `group` = '{0}' AND `guid` = '{1}' LIMIT 1"
				, groupId
				, memberGuid
			)))
			{
				PrintDatabaseError();
				throw mysql::Exception(m_connection.GetErrorMessage());
			}

			if (!m_connection.Execute(std::format(
				"UPDATE `characters` SET `last_group` = NULL WHERE `id` = '{0}' AND `last_group` = '{1}' LIMIT 1"
				, memberGuid
				, groupId
			)))
			{
				PrintDatabaseError();
				throw mysql::Exception(m_connection.GetErrorMessage());
			}

			transaction.Commit();
		}
		catch (const mysql::Exception& e)
		{
			ELOG("Could not remove group member: " << e.what());
			throw;
		}
	}

	void MySQLDatabase::DisbandGroup(uint64 groupId)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		try
		{
			mysql::Transaction transaction(m_connection);

			if (!m_connection.Execute(std::format(
				"DELETE FROM `group` WHERE `id` = '{0}' LIMIT 1"
				, groupId
			)))
			{
				PrintDatabaseError();
				throw mysql::Exception(m_connection.GetErrorMessage());
			}

			if (!m_connection.Execute(std::format(
				"UPDATE `characters` SET `last_group` = NULL WHERE `last_group` = '{0}' LIMIT 40"
				, groupId
			)))
			{
				PrintDatabaseError();
				throw mysql::Exception(m_connection.GetErrorMessage());
			}

			transaction.Commit();
		}
		catch (const mysql::Exception& e)
		{
			ELOG("Could not create group: " << e.what());
			throw;
		}
	}

	std::optional<std::vector<GroupData>> MySQLDatabase::LoadGroups()
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		std::vector<GroupData> groups;
		std::unordered_map<uint64, size_t> positions;

		mysql::Select groupSelect(m_connection, "SELECT `id`, `leader`, `loot_method`, `loot_treshold`, COALESCE(`loot_master`, 0) FROM `group` ORDER BY `id`");
		if (!groupSelect.Success())
		{
			PrintDatabaseError();
			return {};
		}
		for (mysql::Row row(groupSelect); row; row = mysql::Row::Next(groupSelect))
		{
			GroupData group;
			row.GetField(0, group.id);
			row.GetField(1, group.leaderGuid);
			row.GetField<uint8, uint16>(2, group.lootMethod);
			row.GetField<uint8, uint16>(3, group.lootThreshold);
			row.GetField(4, group.lootMaster);
			positions[group.id] = groups.size();
			groups.push_back(std::move(group));
		}

		mysql::Select memberSelect(m_connection, "SELECT m.`group`, m.`guid`, c.`name` FROM `group_members` m JOIN `characters` c ON c.`id` = m.`guid` ORDER BY m.`group`, m.`guid`");
		if (!memberSelect.Success())
		{
			PrintDatabaseError();
			return {};
		}
		for (mysql::Row row(memberSelect); row; row = mysql::Row::Next(memberSelect))
		{
			uint64 groupId = 0;
			GroupMemberData member;
			row.GetField(0, groupId);
			row.GetField(1, member.guid);
			row.GetField(2, member.name);
			if (const auto it = positions.find(groupId); it != positions.end())
			{
				groups[it->second].members.push_back(std::move(member));
			}
		}

		return groups;
	}

	std::optional<String> MySQLDatabase::GetCharacterNameById(uint64 characterId)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		mysql::Select select(m_connection, std::format("SELECT `name` FROM `characters` WHERE `id` = '{0}' LIMIT 1", characterId));
		if (select.Success())
		{
			std::vector<uint64> result;
			mysql::Row row(select);
			if (row)
			{
				String name;
				row.GetField(0, name);
				return name;
			}
			else
			{
				return {};
			}
		}

		// There was an error
		PrintDatabaseError();
		return {};
	}


	void MySQLDatabase::CreateGuild(uint64 id, String name, uint64 leaderGuid, const std::vector<GuildRank>& ranks, const std::vector<GuildMember>& member)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		try
		{
			mysql::Transaction transaction(m_connection);

			if (!m_connection.Execute(std::format(
				"INSERT INTO `guilds` (`id`, `name`, `leader`) VALUES ('{0}', '{1}', '{2}')"
				, id
				, m_connection.EscapeString(name)
				, leaderGuid
			)))
			{
				PrintDatabaseError();
				throw mysql::Exception(m_connection.GetErrorMessage());
			}

			std::ostringstream rankQuery;
			rankQuery << "INSERT INTO `guild_ranks` (`guild_id`, `id`, `name`, `permissions`) VALUES";

			size_t index = 0;
			for (const auto& rank : ranks)
			{
				rankQuery << "('" << id << "', '" << index++ << "', '" << m_connection.EscapeString(rank.name) << "', '" << rank.permissions << "'),";
			}
			rankQuery.seekp(-1, std::ios_base::end);
			rankQuery << ";";

			if (!m_connection.Execute(rankQuery.str()))
			{
				PrintDatabaseError();
				throw mysql::Exception(m_connection.GetErrorMessage());
			}

			std::ostringstream memberQuery;
			memberQuery << "INSERT INTO `guild_members` (`guild_id`, `guid`, `rank`) VALUES";
			for (const auto& member : member)
			{
				memberQuery << "('" << id << "', '" << member.guid << "', '" << member.rank << "'),";
			}
			memberQuery.seekp(-1, std::ios_base::end);
			memberQuery << ";";

			if (!m_connection.Execute(memberQuery.str()))
			{
				PrintDatabaseError();
				throw mysql::Exception(m_connection.GetErrorMessage());
			}

			transaction.Commit();
		}
		catch (const mysql::Exception& e)
		{
			ELOG("Could not create guild: " << e.what());
			throw;
		}
	}

	void MySQLDatabase::AddGuildMember(uint64 guildId, uint64 memberGuid, uint32 rank)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		if (!m_connection.Execute(std::format(
			"INSERT INTO `guild_members` (`guild_id`, `guid`, `rank`) VALUES ('{0}', '{1}', '{2}')"
			, guildId
			, memberGuid
			, rank
		)))
		{
			PrintDatabaseError();
			throw mysql::Exception(m_connection.GetErrorMessage());
		}
	}

	void MySQLDatabase::RemoveGuildMember(uint64 guildId, uint64 memberGuid)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		if (!m_connection.Execute(std::format(
					"DELETE FROM `guild_members` WHERE `guild_id` = '{0}' AND `guid` = '{1}' LIMIT 1"
					, guildId
					, memberGuid
		)))
		{
			PrintDatabaseError();
			throw mysql::Exception(m_connection.GetErrorMessage());
		}
	}

	void MySQLDatabase::DisbandGuild(uint64 guildId)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		if (!m_connection.Execute(std::format(
			"DELETE FROM `guilds` WHERE `id` = '{0}' LIMIT 1"
			, guildId
		)))
		{
			PrintDatabaseError();
			throw mysql::Exception(m_connection.GetErrorMessage());
		}
	}

	void MySQLDatabase::SetGuildMemberRank(uint64 guildId, uint64 memberGuid, uint32 rank)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		if (!m_connection.Execute(std::format(
			"UPDATE `guild_members` SET `rank` = '{0}' WHERE `guild_id` = '{1}' AND `guid` = '{2}'"
			, rank
			, guildId
			, memberGuid
		)))
		{
			PrintDatabaseError();
			throw mysql::Exception(m_connection.GetErrorMessage());
		}
	}

	void MySQLDatabase::SetGuildMotd(const uint64 guildId, const String& motd)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		const auto escaped = m_connection.EscapeString(motd);
		if (!m_connection.Execute(
			"UPDATE `guilds` SET `motd` = '" + escaped + "' WHERE `id` = '" +
			std::to_string(guildId) + "'"))
		{
			PrintDatabaseError();
			ELOG("Failed to update guild MOTD for guild " << guildId);
		}
	}

	void MySQLDatabase::AddFriend(uint64 characterId, uint64 friendId)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		try
		{
			mysql::Transaction transaction(m_connection);

			// One-sided friendship: characterId adds friendId to their list
			// No automatic reciprocal friendship
			if (!m_connection.Execute(std::format(
				"INSERT INTO `friend_list` (`character_id`, `friend_id`) VALUES ('{0}', '{1}')"
				, characterId
				, friendId
			)))
			{
				PrintDatabaseError();
				throw mysql::Exception(m_connection.GetErrorMessage());
			}

			transaction.Commit();
		}
		catch (const mysql::Exception& e)
		{
			ELOG("Could not add friend: " << e.what());
			throw;
		}
	}

	void MySQLDatabase::RemoveFriend(uint64 characterId, uint64 friendId)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		try
		{
			mysql::Transaction transaction(m_connection);

			// One-sided friendship: only remove from characterId's list
			if (!m_connection.Execute(std::format(
				"DELETE FROM `friend_list` WHERE `character_id` = '{0}' AND `friend_id` = '{1}' LIMIT 1"
				, characterId
				, friendId
			)))
			{
				PrintDatabaseError();
				throw mysql::Exception(m_connection.GetErrorMessage());
			}

			transaction.Commit();
		}
		catch (const mysql::Exception& e)
		{
			ELOG("Could not remove friend: " << e.what());
			throw;
		}
	}

	std::optional<std::vector<FriendData>> MySQLDatabase::LoadFriendList(uint64 characterId)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		std::vector<FriendData> result;

		// One-sided friendship: only load friends where characterId is the owner
		mysql::Select select(m_connection, std::format(
			"SELECT c.`id`, c.`name`, c.`level`, c.`race`, c.`class` "
			"FROM `friend_list` fl "
			"JOIN `characters` c ON c.`id` = fl.`friend_id` "
			"WHERE fl.`character_id` = '{0}' "
			"ORDER BY c.`name` ASC"
			, characterId
		));

		if (select.Success())
		{
			mysql::Row row(select);
			while (row)
			{
				FriendData friendData;
				row.GetField(0, friendData.guid);
				row.GetField(1, friendData.name);
				row.GetField(2, friendData.level);
				row.GetField(3, friendData.raceId);
				row.GetField(4, friendData.classId);
				result.emplace_back(std::move(friendData));

				row = mysql::Row::Next(select);
			}
		}
		else
		{
			// There was an error
			PrintDatabaseError();
			return {};
		}

		return result;
	}

	std::optional<FriendData> MySQLDatabase::FindCharacterByName(String name)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		mysql::Select select(m_connection, std::format("SELECT `id`, `name`, `level`, `race`, `class` FROM `characters` WHERE `name` = '{0}' LIMIT 1",
			m_connection.EscapeString(name)));
		if (!select.Success())
		{
			PrintDatabaseError();
			throw mysql::Exception("Could not look up a character by its name");
		}

		mysql::Row row(select);
		if (!row)
		{
			return std::nullopt;
		}

		FriendData result;
		row.GetField(0, result.guid);
		row.GetField(1, result.name);
		row.GetField(2, result.level);
		row.GetField(3, result.raceId);
		row.GetField(4, result.classId);
		return result;
	}

	void MySQLDatabase::RemoveFromFriendLists(const uint64 characterId)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		if (!m_connection.Execute(std::format("DELETE FROM `friend_list` WHERE `friend_id` = '{0}'", characterId)))
		{
			PrintDatabaseError();
			throw mysql::Exception("Could not remove a character from the friend lists");
		}
	}

	std::optional<std::vector<CharacterChannelState>> MySQLDatabase::LoadCharacterChannelStates(uint64 characterId)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		std::vector<CharacterChannelState> result;

		mysql::Select select(m_connection, std::format(
			"SELECT `channel_id`, `status` FROM `character_chat_channels` WHERE `character_id` = '{0}'"
			, characterId
		));

		if (select.Success())
		{
			mysql::Row row(select);
			while (row)
			{
				CharacterChannelState state;
				row.GetField(0, state.channelId);
				uint32 status = 0;
				row.GetField(1, status);
				state.status = static_cast<uint8>(status);
				result.emplace_back(state);

				row = mysql::Row::Next(select);
			}
		}
		else
		{
			// There was an error
			PrintDatabaseError();
			return {};
		}

		return result;
	}

	void MySQLDatabase::SetCharacterGmFlags(const uint64 characterId, const uint8 flags)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		if (!m_connection.Execute(std::format(
			"UPDATE `characters` SET `gm_flags` = '{0}' WHERE `id` = '{1}' LIMIT 1"
			, static_cast<uint32>(flags)
			, characterId
		)))
		{
			PrintDatabaseError();
			throw mysql::Exception(m_connection.GetErrorMessage());
		}
	}

	void MySQLDatabase::SetCharacterChannelState(uint64 characterId, uint32 channelId, uint8 status)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		try
		{
			mysql::Transaction transaction(m_connection);

			// Upsert: a character has at most one membership row per channel.
			if (!m_connection.Execute(std::format(
				"INSERT INTO `character_chat_channels` (`character_id`, `channel_id`, `status`) VALUES ('{0}', '{1}', '{2}') "
				"ON DUPLICATE KEY UPDATE `status` = '{2}'"
				, characterId
				, channelId
				, static_cast<uint32>(status)
			)))
			{
				PrintDatabaseError();
				throw mysql::Exception(m_connection.GetErrorMessage());
			}

			transaction.Commit();
		}
		catch (const mysql::Exception& e)
		{
			ELOG("Could not set character chat channel state: " << e.what());
			throw;
		}
	}

	MailCreationResult MySQLDatabase::CreateMail(const MailDraft& draft)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		return WriteMail(draft, GetCharacterIdByName(draft.recipientName));
	}

	MailCreationResult MySQLDatabase::ReturnMail(const MailDraft& draft)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);
		return WriteMail(draft, draft.senderGuid);
	}

	bool MySQLDatabase::DeleteOldMailDrafts(const uint64 before)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);
		if (!m_connection.Execute(std::format("DELETE FROM `mail_drafts` WHERE `created_at` < {0};", before)))
		{
			PrintDatabaseError();
			return false;
		}
		return true;
	}

	MailCreationResult MySQLDatabase::WriteMail(const MailDraft& draft, const std::optional<uint64> recipientId)
	{
		constexpr int duplicateEntry = 1062;

		MailCreationResult creationResult;
		try
		{
			mysql::Transaction transaction(m_connection);

			// The number comes first: if somebody else is writing the same draft at the moment, this waits until that is decided. It has to be
			// asked before the recipient, who may be gone since the first time.
			const uint64 now = static_cast<uint64>(::time(nullptr));
			if (!m_connection.Execute(std::format("INSERT INTO `mail_drafts` (`sender`, `draft`, `created_at`) VALUES ({0}, {1}, {2});", draft.senderGuid, draft.id, now)))
			{
				if (m_connection.GetErrorCode() == duplicateEntry)
				{
					creationResult.result = mail_result::Ok;
					creationResult.recipientId = recipientId.value_or(0);
					return creationResult;
				}
				PrintDatabaseError();
				throw mysql::Exception(m_connection.GetErrorMessage());
			}

			if (!recipientId)
			{
				creationResult.result = mail_result::RecipientNotFound;
				return creationResult;
			}

			if (!m_connection.Execute(std::format(
				"INSERT INTO `mail` (`sender`, `sender_name`, `recipient`, `subject`, `body`, `money`, `cod`, `sent_at`, `expires_at`, `read_flag`) "
				"VALUES ({0}, '{1}', {2}, '{3}', '{4}', {5}, 0, {6}, {7}, 0)"
				, draft.senderGuid
				, m_connection.EscapeString(draft.senderName)
				, *recipientId
				, m_connection.EscapeString(draft.subject)
				, m_connection.EscapeString(draft.body)
				, draft.money
				, now
				, now + mail::ExpirySeconds
			)))
			{
				PrintDatabaseError();
				throw mysql::Exception(m_connection.GetErrorMessage());
			}

			const uint64 mailId = m_connection.GetLastInsertId();

			if (!draft.attachments.empty())
			{
				std::ostringstream strm;
				strm << "INSERT INTO `mail_items` (`mail_id`, `entry`, `count`, `durability`, `creator`, `flags`) VALUES ";
				bool isFirstItem = true;
				for (const auto& attachment : draft.attachments)
				{
					if (!isFirstItem) strm << ",";
					else
					{
						isFirstItem = false;
					}

					strm << "(" << mailId << "," << attachment.entry << "," << static_cast<uint32>(attachment.stackCount)
						 << "," << attachment.durability << "," << attachment.creator << "," << attachment.flags << ")";
				}
				strm << ";";

				if (!m_connection.Execute(strm.str()))
				{
					PrintDatabaseError();
					throw mysql::Exception(m_connection.GetErrorMessage());
				}
			}

			transaction.Commit();

			creationResult.result = mail_result::Ok;
			creationResult.mailId = mailId;
			creationResult.recipientId = *recipientId;
			return creationResult;
		}
		catch (const mysql::Exception& e)
		{
			ELOG("Could not create mail: " << e.what());
			creationResult.result = mail_result::InternalError;
			return creationResult;
		}
	}

	std::optional<std::vector<MailInfo>> MySQLDatabase::GetMailList(uint64 characterId)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		// Purge expired mail of this character first (attachments cascade)
		const uint64 now = static_cast<uint64>(::time(nullptr));
		if (!m_connection.Execute(std::format(
			"DELETE FROM `mail` WHERE `recipient` = {0} AND `expires_at` <= {1}"
			, characterId
			, now
		)))
		{
			PrintDatabaseError();
			return {};
		}

		std::vector<MailInfo> result;

		{
			mysql::Select select(m_connection, std::format(
				"SELECT `id`, `sender_name`, `subject`, `body`, `money`, `cod`, `sent_at`, `expires_at`, `read_flag` "
				"FROM `mail` WHERE `recipient` = {0} ORDER BY `sent_at` DESC"
				, characterId));
			if (!select.Success())
			{
				PrintDatabaseError();
				return {};
			}

			mysql::Row row(select);
			while (row)
			{
				MailInfo mail;
				uint16 readFlag = 0;

				uint32 index = 0;
				row.GetField(index++, mail.mailId);
				row.GetField(index++, mail.senderName);
				row.GetField(index++, mail.subject);
				row.GetField(index++, mail.body);
				row.GetField(index++, mail.money);
				row.GetField(index++, mail.codAmount);
				row.GetField(index++, mail.sentAt);
				row.GetField(index++, mail.expiresAt);
				row.GetField(index++, readFlag);
				mail.read = readFlag != 0;

				result.push_back(std::move(mail));
				row = mysql::Row::Next(select);
			}
		}

		for (auto& mail : result)
		{
			mysql::Select itemSelect(m_connection, std::format(
				"SELECT `id`, `entry`, `count`, `durability`, `creator`, `flags` FROM `mail_items` WHERE `mail_id` = {0} ORDER BY `id`"
				, mail.mailId));
			if (!itemSelect.Success())
			{
				PrintDatabaseError();
				return {};
			}

			mysql::Row itemRow(itemSelect);
			while (itemRow)
			{
				MailAttachment attachment;
				uint16 stackCount = 1;

				uint32 index = 0;
				itemRow.GetField(index++, attachment.id);
				itemRow.GetField(index++, attachment.entry);
				itemRow.GetField(index++, stackCount);
				itemRow.GetField(index++, attachment.durability);
				itemRow.GetField(index++, attachment.creator);
				itemRow.GetField(index++, attachment.flags);
				attachment.stackCount = static_cast<uint8>(stackCount);

				mail.attachments.push_back(attachment);
				itemRow = mysql::Row::Next(itemSelect);
			}
		}

		return result;
	}

	std::optional<uint32> MySQLDatabase::GetUnreadMailCount(uint64 characterId)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		const uint64 now = static_cast<uint64>(::time(nullptr));
		mysql::Select select(m_connection, std::format(
			"SELECT COUNT(*) FROM `mail` WHERE `recipient` = {0} AND `read_flag` = 0 AND `expires_at` > {1}"
			, characterId
			, now));
		if (!select.Success())
		{
			PrintDatabaseError();
			return {};
		}

		if (const mysql::Row row(select); row)
		{
			uint32 count = 0;
			row.GetField(0, count);
			return count;
		}

		return 0;
	}

	std::optional<uint32> MySQLDatabase::TakeMailMoney(uint64 characterId, uint64 mailId)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		try
		{
			mysql::Transaction transaction(m_connection);

			uint32 money = 0;
			{
				mysql::Select select(m_connection, std::format(
					"SELECT `money` FROM `mail` WHERE `id` = {0} AND `recipient` = {1} FOR UPDATE"
					, mailId
					, characterId));
				if (!select.Success())
				{
					PrintDatabaseError();
					throw mysql::Exception(m_connection.GetErrorMessage());
				}

				const mysql::Row row(select);
				if (!row)
				{
					return 0;
				}

				row.GetField(0, money);
			}

			if (money > 0)
			{
				if (!m_connection.Execute(std::format(
					"UPDATE `mail` SET `money` = 0 WHERE `id` = {0} AND `recipient` = {1}"
					, mailId
					, characterId)))
				{
					PrintDatabaseError();
					throw mysql::Exception(m_connection.GetErrorMessage());
				}
			}

			transaction.Commit();
			return money;
		}
		catch (const mysql::Exception& e)
		{
			ELOG("Could not take mail money: " << e.what());
			return {};
		}
	}

	std::optional<MailAttachment> MySQLDatabase::TakeMailItem(uint64 characterId, uint64 mailId, uint64 attachmentId)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		try
		{
			mysql::Transaction transaction(m_connection);

			MailAttachment attachment;
			{
				// Join against the mail table to ensure the attachment belongs to a mail of this character
				mysql::Select select(m_connection, std::format(
					"SELECT i.`id`, i.`entry`, i.`count`, i.`durability`, i.`creator`, i.`flags` FROM `mail_items` i "
					"INNER JOIN `mail` m ON m.`id` = i.`mail_id` "
					"WHERE i.`id` = {0} AND i.`mail_id` = {1} AND m.`recipient` = {2} FOR UPDATE"
					, attachmentId
					, mailId
					, characterId));
				if (!select.Success())
				{
					PrintDatabaseError();
					throw mysql::Exception(m_connection.GetErrorMessage());
				}

				const mysql::Row row(select);
				if (!row)
				{
					return {};
				}

				uint16 stackCount = 1;
				uint32 index = 0;
				row.GetField(index++, attachment.id);
				row.GetField(index++, attachment.entry);
				row.GetField(index++, stackCount);
				row.GetField(index++, attachment.durability);
				row.GetField(index++, attachment.creator);
				row.GetField(index++, attachment.flags);
				attachment.stackCount = static_cast<uint8>(stackCount);
			}

			if (!m_connection.Execute(std::format(
				"DELETE FROM `mail_items` WHERE `id` = {0}"
				, attachmentId)))
			{
				PrintDatabaseError();
				throw mysql::Exception(m_connection.GetErrorMessage());
			}

			transaction.Commit();
			return attachment;
		}
		catch (const mysql::Exception& e)
		{
			ELOG("Could not take mail item: " << e.what());
			return {};
		}
	}

	void MySQLDatabase::RestoreMailItem(uint64 mailId, const MailAttachment& attachment)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		if (!m_connection.Execute(std::format(
			"INSERT INTO `mail_items` (`mail_id`, `entry`, `count`, `durability`, `creator`, `flags`) "
			"VALUES ({0}, {1}, {2}, {3}, {4}, {5})"
			, mailId
			, attachment.entry
			, static_cast<uint32>(attachment.stackCount)
			, attachment.durability
			, attachment.creator
			, attachment.flags)))
		{
			PrintDatabaseError();
			throw mysql::Exception("Could not restore mail item!");
		}
	}

	bool MySQLDatabase::DeleteMail(uint64 characterId, uint64 mailId)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		try
		{
			mysql::Transaction transaction(m_connection);

			// Only mails without money and attachments may be deleted
			{
				mysql::Select select(m_connection, std::format(
					"SELECT m.`money`, COUNT(i.`id`) FROM `mail` m "
					"LEFT JOIN `mail_items` i ON i.`mail_id` = m.`id` "
					"WHERE m.`id` = {0} AND m.`recipient` = {1} GROUP BY m.`id`, m.`money` FOR UPDATE"
					, mailId
					, characterId));
				if (!select.Success())
				{
					PrintDatabaseError();
					throw mysql::Exception(m_connection.GetErrorMessage());
				}

				const mysql::Row row(select);
				if (!row)
				{
					return false;
				}

				uint32 money = 0;
				uint32 attachmentCount = 0;
				row.GetField(0, money);
				row.GetField(1, attachmentCount);
				if (money > 0 || attachmentCount > 0)
				{
					return false;
				}
			}

			if (!m_connection.Execute(std::format(
				"DELETE FROM `mail` WHERE `id` = {0} AND `recipient` = {1}"
				, mailId
				, characterId)))
			{
				PrintDatabaseError();
				throw mysql::Exception(m_connection.GetErrorMessage());
			}

			transaction.Commit();
			return true;
		}
		catch (const mysql::Exception& e)
		{
			ELOG("Could not delete mail: " << e.what());
			return false;
		}
	}

	void MySQLDatabase::MarkMailRead(uint64 characterId, uint64 mailId)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		if (!m_connection.Execute(std::format(
			"UPDATE `mail` SET `read_flag` = 1 WHERE `id` = {0} AND `recipient` = {1}"
			, mailId
			, characterId)))
		{
			PrintDatabaseError();
			throw mysql::Exception("Could not mark mail as read!");
		}
	}

	std::optional<String> MySQLDatabase::GetMessageOfTheDay()
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		mysql::Select select(m_connection, "SELECT `message` FROM `realm_motd` WHERE `id` = 1 LIMIT 1");
		if (select.Success())
		{
			mysql::Row row(select);
			if (row)
			{
				String message;
				row.GetField(0, message);
				return message;
			}
		}
		else
		{
			// There was an error
			PrintDatabaseError();
		}

		return std::nullopt;
	}

	void MySQLDatabase::SetMessageOfTheDay(const std::string& motd)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		if (!m_connection.Execute("UPDATE `realm_motd` SET `message` = '" + m_connection.EscapeString(motd) + "' WHERE id = 1 LIMIT 1"))
		{
			PrintDatabaseError();
			throw mysql::Exception(m_connection.GetErrorMessage());
		}
	}

	SaveResult MySQLDatabase::SaveInventoryItems(const uint64 characterId, const uint64 session, const std::vector<ItemData>& items)
	{
		// Everything is written anew, so that items that were sold or destroyed are gone.
		std::vector<String> statements{
			std::format("DELETE FROM `character_items` WHERE `owner` = {0};", characterId),
			std::format("DELETE FROM `character_extra_bag_items` WHERE `owner` = {0};", characterId),
			std::format("DELETE i FROM `account_bag_items` i JOIN `characters` c ON c.`account_id` = i.`account_id` WHERE c.`id` = {0};", characterId) };

		RowList characterRows;
		RowList extraBagRows;
		String realmBagRows;
		for (const auto& item : items)
		{
			// Don't save buyback slots into the database!
			if (InventorySlot::FromAbsolute(item.slot).IsBuyBack())
			{
				continue;
			}

			// Slot, entry, creator, count, durability and flags.
			const String values = std::format("{},{},{},{},{},{}", item.slot, item.entry, item.creator == 0 ? String("NULL") : std::to_string(item.creator)
				, static_cast<uint16>(item.stackCount), item.durability, item.flags);
			switch (GetItemStorage(item.slot))
			{
			case ItemStorage::Character:
				characterRows.Add() << "(" << characterId << "," << values << ")";
				break;
			case ItemStorage::ExtraBags:
				extraBagRows.Add() << "(" << characterId << "," << values << ")";
				break;
			case ItemStorage::RealmBags:
				// No rows for a character whose account was deleted.
				realmBagRows += std::format("{}SELECT `account_id`,{} FROM `characters` WHERE `id` = {} AND `account_id` IS NOT NULL"
					, realmBagRows.empty() ? "" : " UNION ALL ", values, characterId);
				break;
			}
		}
		characterRows.AppendTo(statements, "`character_items` (`owner`, `slot`, `entry`, `creator`, `count`, `durability`, `flags`)");
		extraBagRows.AppendTo(statements, "`character_extra_bag_items` (`owner`, `slot`, `entry`, `creator`, `count`, `durability`, `flags`)");
		if (!realmBagRows.empty())
		{
			statements.push_back("INSERT INTO `account_bag_items` (`account_id`, `slot`, `entry`, `creator`, `count`, `durability`, `flags`) " + realmBagRows + ";");
		}

		return WriteWithLockRetry("save inventory items", characterId, session, statements, true);
	}

	SaveResult MySQLDatabase::DeleteInventoryItems(const uint64 characterId, const uint64 session, const std::vector<uint16>& slots)
	{
		if (slots.empty())
		{
			return SaveResult::Written;
		}

		std::map<ItemStorage, String> slotLists;
		for (const uint16 slot : slots)
		{
			String& list = slotLists[GetItemStorage(slot)];
			list += (list.empty() ? "" : ",") + std::to_string(slot);
		}

		std::vector<String> statements;
		for (const auto& [storage, list] : slotLists)
		{
			switch (storage)
			{
			case ItemStorage::Character:
				statements.push_back(std::format("DELETE FROM `character_items` WHERE `owner` = {0} AND `slot` IN ({1});", characterId, list));
				break;
			case ItemStorage::ExtraBags:
				statements.push_back(std::format("DELETE FROM `character_extra_bag_items` WHERE `owner` = {0} AND `slot` IN ({1});", characterId, list));
				break;
			case ItemStorage::RealmBags:
				statements.push_back(std::format(
					"DELETE i FROM `account_bag_items` i JOIN `characters` c ON c.`account_id` = i.`account_id` WHERE c.`id` = {0} AND i.`slot` IN ({1});", characterId, list));
				break;
			}
		}

		return WriteWithLockRetry("delete inventory items", characterId, session, statements, true);
	}

	void MySQLDatabase::ExecuteTransactionWithLockRetry(const char* what, const uint64 characterId, const std::vector<String>& statements)
	{
		if (WriteWithLockRetry(what, characterId, std::nullopt, statements) != SaveResult::Written)
		{
			throw mysql::Exception(String("Could not ") + what + "!");
		}
	}

	std::optional<SaveResult> MySQLDatabase::CheckSession(const uint64 characterId, const uint64 session)
	{
		// Locked until the end of the transaction. Otherwise somebody else could get and load the character between this check and
		// the write.
		mysql::Select select(m_connection, std::format("SELECT `session_number` FROM `characters` WHERE `id` = {0} FOR UPDATE;", characterId));
		if (!select.Success())
		{
			PrintDatabaseError();
			return SaveResult::Failed;
		}

		uint64 current = 0;
		const mysql::Row row(select);
		if (row)
		{
			row.GetField(0, current);
		}
		if (!row || current != session)
		{
			ELOG("Nothing is written for session " << session << " of character " << characterId << ": "
				<< (row ? "session " + std::to_string(current) + " has it now" : String("it does not exist any more")));
			return SaveResult::Outdated;
		}
		return std::nullopt;
	}

	std::optional<SaveResult> MySQLDatabase::CheckRealmBags(const uint64 characterId)
	{
		// Locked until the end of the transaction, like the session. A character whose account was deleted has no realm bags.
		mysql::Select select(m_connection, std::format(
			"SELECT b.`holder` FROM `characters` c JOIN `account_bags` b ON b.`account_id` = c.`account_id` WHERE c.`id` = {0} FOR UPDATE;", characterId));
		if (!select.Success())
		{
			PrintDatabaseError();
			return SaveResult::Failed;
		}

		uint64 holder = 0;
		if (const mysql::Row row(select); row)
		{
			row.GetField(0, holder);
		}
		if (holder != 0 && holder != characterId)
		{
			ELOG("Nothing is written for character " << characterId << ": character " << holder << " has the realm bags of the account");
			return SaveResult::Outdated;
		}
		return std::nullopt;
	}

	SaveResult MySQLDatabase::WriteWithLockRetry(const char* what, const uint64 characterId, const std::optional<uint64> session, const std::vector<String>& statements, const bool checksRealmBags)
	{
		// InnoDB rolls a transaction back on deadlock (1213), and a lock wait timeout (1205) fails
		// the statement; both are contention with another connection, not a fault in the statement,
		// so running the whole transaction again is safe. Bounded, because 1205 already waited
		// innodb_lock_wait_timeout and this holds the character's pool slot meanwhile.
		constexpr int lockWaitTimeout = 1205;
		constexpr int lockDeadlock = 1213;
		constexpr int maxAttempts = 3;

		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		for (int attempt = 1; ; ++attempt)
		{
			// The error code is read before the transaction's destructor issues ROLLBACK, which would reset it.
			int errorCode = 0;
			const SaveResult result = [this, characterId, session, &statements, checksRealmBags, &errorCode]()
			{
				mysql::Transaction transaction(m_connection);
				if (session)
				{
					if (const std::optional<SaveResult> refused = CheckSession(characterId, *session))
					{
						errorCode = m_connection.GetErrorCode();
						return *refused;
					}
				}
				if (checksRealmBags)
				{
					if (const std::optional<SaveResult> refused = CheckRealmBags(characterId))
					{
						errorCode = m_connection.GetErrorCode();
						return *refused;
					}
				}

				for (const auto& statement : statements)
				{
					if (!m_connection.Execute(statement))
					{
						PrintDatabaseError();
						errorCode = m_connection.GetErrorCode();
						return SaveResult::Failed;
					}
				}

				transaction.Commit();
				return SaveResult::Written;
			}();

			if (result != SaveResult::Failed)
			{
				return result;
			}

			const bool isLockContention = errorCode == lockDeadlock || errorCode == lockWaitTimeout;
			if (!isLockContention || attempt >= maxAttempts)
			{
				ELOG("Failed to " << what << " for character " << characterId << " after " << attempt << " attempt(s), error " << errorCode);
				return SaveResult::Failed;
			}

			WLOG("Lock contention (error " << errorCode << ") trying to " << what << " for character " << characterId
				<< ", retrying (attempt " << (attempt + 1) << " of " << maxAttempts << ")");
		}
	}

	std::optional<std::vector<PersistentPetData>> MySQLDatabase::LoadCharacterPets(const uint64 characterId)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		std::vector<PersistentPetData> pets;

		mysql::Select select(m_connection, std::format(
			"SELECT `id`, `class_id`, `pet_entry`, `unit_entry`, `name`, `level`, `xp`, `health`, `power`, `is_dead`, `was_summoned` "
			"FROM `character_pets` WHERE `character_id` = {0} ORDER BY `id` ASC;"
			, characterId
		));
		if (!select.Success())
		{
			PrintDatabaseError();
			return std::nullopt;
		}

		for (mysql::Row row(select); row; row = mysql::Row::Next(select))
		{
			PersistentPetData pet;
			uint32 isDead = 0;
			uint32 wasSummoned = 0;
			row.GetField(0, pet.dbId);
			row.GetField(1, pet.classId);
			row.GetField(2, pet.petEntry);
			row.GetField(3, pet.unitEntry);
			row.GetField(4, pet.name);
			row.GetField(5, pet.level);
			row.GetField(6, pet.xp);
			row.GetField(7, pet.health);
			row.GetField(8, pet.power);
			row.GetField(9, isDead);
			row.GetField(10, wasSummoned);
			pet.isDead = isDead != 0;
			pet.wasSummoned = wasSummoned != 0;
			pets.push_back(std::move(pet));
		}

		if (pets.empty())
		{
			return pets;
		}

		mysql::Select spellSelect(m_connection, std::format(
			"SELECT s.`pet_id`, s.`spell_id` FROM `character_pet_spells` s "
			"JOIN `character_pets` p ON p.`id` = s.`pet_id` "
			"WHERE p.`character_id` = {0} ORDER BY s.`pet_id`, s.`spell_id`;"
			, characterId
		));
		if (!spellSelect.Success())
		{
			PrintDatabaseError();
			return std::nullopt;
		}

		for (mysql::Row row(spellSelect); row; row = mysql::Row::Next(spellSelect))
		{
			uint64 petId = 0;
			uint32 spellId = 0;
			row.GetField(0, petId);
			row.GetField(1, spellId);

			const auto it = std::find_if(pets.begin(), pets.end(), [petId](const PersistentPetData& pet) { return pet.dbId == petId; });
			if (it != pets.end())
			{
				it->spells.push_back(spellId);
			}
		}

		return pets;
	}

	namespace
	{
		/// The statements that replace the learned spells of a stored pet. Both only act if the pet
		/// belongs to the character, so a pet id of another character changes nothing.
		void AppendPetSpellStatements(std::vector<String>& statements, const uint64 characterId, const PersistentPetData& pet)
		{
			statements.push_back(std::format(
				"DELETE s FROM `character_pet_spells` s JOIN `character_pets` p ON p.`id` = s.`pet_id` "
				"WHERE s.`pet_id` = {0} AND p.`character_id` = {1};"
				, pet.dbId
				, characterId
			));

			if (pet.spells.empty())
			{
				return;
			}

			std::ostringstream strm;
			strm << "INSERT IGNORE INTO `character_pet_spells` (`pet_id`, `spell_id`) ";
			bool isFirst = true;
			for (const uint32 spellId : pet.spells)
			{
				if (!isFirst)
				{
					strm << " UNION ALL ";
				}
				isFirst = false;
				strm << "SELECT `id`, " << spellId << " FROM `character_pets` WHERE `id` = " << pet.dbId << " AND `character_id` = " << characterId;
			}
			strm << ";";
			statements.push_back(strm.str());
		}
	}

	SaveResult MySQLDatabase::SaveCharacterPets(const uint64 characterId, const uint64 session, const std::vector<PersistentPetData>& pets, const std::vector<uint64>& removedPetIds, const bool isComplete)
	{
		if (pets.empty() && removedPetIds.empty() && !isComplete)
		{
			return SaveResult::Written;
		}

		// Rows are updated by id, never deleted and reinserted: the id is part of the pet's guid.
		// Every statement is scoped to the character, so a pet id of another character changes nothing.
		std::vector<String> statements;
		for (const auto& pet : pets)
		{
			statements.push_back(std::format(
				"UPDATE `character_pets` SET `class_id` = {2}, `pet_entry` = {3}, `unit_entry` = {4}, `name` = '{5}', `level` = {6}, "
				"`xp` = {7}, `health` = {8}, `power` = {9}, `is_dead` = {10}, `was_summoned` = {11} "
				"WHERE `id` = {0} AND `character_id` = {1};"
				, pet.dbId
				, characterId
				, pet.classId
				, pet.petEntry
				, pet.unitEntry
				, m_connection.EscapeString(pet.name)
				, pet.level
				, pet.xp
				, pet.health
				, pet.power
				, pet.isDead ? 1 : 0
				, pet.wasSummoned ? 1 : 0
			));

			AppendPetSpellStatements(statements, characterId, pet);
		}

		for (const uint64 petId : removedPetIds)
		{
			statements.push_back(std::format(
				"DELETE s FROM `character_pet_spells` s JOIN `character_pets` p ON p.`id` = s.`pet_id` "
				"WHERE s.`pet_id` = {0} AND p.`character_id` = {1};"
				, petId
				, characterId
			));
			statements.push_back(std::format(
				"DELETE FROM `character_pets` WHERE `id` = {0} AND `character_id` = {1};"
				, petId
				, characterId
			));
		}

		if (isComplete)
		{
			String others = std::format("p.`character_id` = {0}", characterId);
			for (const auto& pet : pets)
			{
				others += std::format(" AND p.`id` <> {0}", pet.dbId);
			}
			statements.push_back(std::format("DELETE s FROM `character_pet_spells` s JOIN `character_pets` p ON p.`id` = s.`pet_id` WHERE {0};", others));
			statements.push_back(std::format("DELETE p FROM `character_pets` p WHERE {0};", others));
		}

		return WriteWithLockRetry("save stored pets", characterId, session, statements);
	}

	uint64 MySQLDatabase::CreateCharacterPet(const uint64 characterId, const uint64 session, const PersistentPetData& pet)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		// Reports failure as 0 instead of throwing: the world node waits for an answer, and a request
		// that throws gets none.
		mysql::Transaction transaction(m_connection);
		if (CheckSession(characterId, session))
		{
			return 0;
		}

		if (!m_connection.Execute(std::format(
			"INSERT INTO `character_pets` (`character_id`, `class_id`, `pet_entry`, `unit_entry`, `name`, `level`, `xp`, `health`, `power`, `is_dead`, `was_summoned`) "
			"VALUES ({0}, {1}, {2}, {3}, '{4}', {5}, {6}, {7}, {8}, {9}, 0);"
			, characterId
			, pet.classId
			, pet.petEntry
			, pet.unitEntry
			, m_connection.EscapeString(pet.name)
			, pet.level
			, pet.xp
			, pet.health
			, pet.power
			, pet.isDead ? 1 : 0
		)))
		{
			PrintDatabaseError();
			return 0;
		}

		PersistentPetData created = pet;
		created.dbId = m_connection.GetLastInsertId();

		std::vector<String> spellStatements;
		AppendPetSpellStatements(spellStatements, characterId, created);
		for (const auto& statement : spellStatements)
		{
			if (!m_connection.Execute(statement))
			{
				PrintDatabaseError();
				return 0;
			}
		}

		transaction.Commit();
		return created.dbId;
	}

	void MySQLDatabase::DeleteCharacterPets(const uint64 characterId)
	{
		ExecuteTransactionWithLockRetry("delete stored pets", characterId, {
			std::format(
				"DELETE s FROM `character_pet_spells` s JOIN `character_pets` p ON p.`id` = s.`pet_id` WHERE p.`character_id` = {0};"
				, characterId),
			std::format(
				"DELETE FROM `character_pets` WHERE `character_id` = {0};"
				, characterId),
		});
	}

	std::optional<TutorialAccountData> MySQLDatabase::LoadTutorial(const uint64 accountId)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		TutorialAccountData result;

		mysql::Select accountSelect(m_connection, std::format(
			"SELECT `enabled` FROM `account_tutorial` WHERE `account_id` = {0};"
			, accountId
		));
		if (!accountSelect.Success())
		{
			PrintDatabaseError();
			return std::nullopt;
		}

		if (const mysql::Row row(accountSelect); row)
		{
			uint32 enabled = 1;
			row.GetField(0, enabled);
			result.enabled = enabled != 0;
		}

		mysql::Select lessonSelect(m_connection, std::format(
			"SELECT `lesson_id` FROM `account_tutorial_lessons` WHERE `account_id` = {0} ORDER BY `lesson_id`;"
			, accountId
		));
		if (!lessonSelect.Success())
		{
			PrintDatabaseError();
			return std::nullopt;
		}

		for (mysql::Row row(lessonSelect); row; row = mysql::Row::Next(lessonSelect))
		{
			uint32 lessonId = 0;
			row.GetField(0, lessonId);
			result.completedLessons.push_back(static_cast<uint16>(lessonId));
		}

		return result;
	}

	void MySQLDatabase::SetTutorialEnabled(const uint64 accountId, const bool enabled)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		if (!m_connection.Execute(std::format(
			"INSERT INTO `account_tutorial` (`account_id`, `enabled`) VALUES ({0}, {1}) ON DUPLICATE KEY UPDATE `enabled` = {1};"
			, accountId
			, enabled ? 1 : 0
		)))
		{
			PrintDatabaseError();
			throw mysql::Exception(m_connection.GetErrorMessage());
		}
	}

	void MySQLDatabase::AddTutorialLesson(const uint64 accountId, const uint16 lessonId)
	{
		std::lock_guard<std::recursive_mutex> dbLock(m_databaseMutex);

		if (!m_connection.Execute(std::format(
			"INSERT IGNORE INTO `account_tutorial_lessons` (`account_id`, `lesson_id`) VALUES ({0}, {1});"
			, accountId
			, lessonId
		)))
		{
			PrintDatabaseError();
			throw mysql::Exception(m_connection.GetErrorMessage());
		}
	}

	void MySQLDatabase::ResetTutorial(const uint64 accountId)
	{
		ExecuteTransactionWithLockRetry("reset tutorial", accountId, {
			std::format(
				"DELETE FROM `account_tutorial_lessons` WHERE `account_id` = {0};"
				, accountId),
			std::format(
				"INSERT INTO `account_tutorial` (`account_id`, `enabled`) VALUES ({0}, 1) ON DUPLICATE KEY UPDATE `enabled` = 1;"
				, accountId),
		});
	}

	void MySQLDatabase::ExecuteOrThrow(const String& query)
	{
		ThrowUnless(m_connection.Execute(query));
	}

	void MySQLDatabase::ThrowUnless(const bool success)
	{
		if (!success)
		{
			PrintDatabaseError();
			throw mysql::Exception("Database query failed");
		}
	}

	void MySQLDatabase::PrintDatabaseError()
	{
		ELOG("Realm database error: " << m_connection.GetErrorCode() << " - " << m_connection.GetErrorMessage());
	}
}
