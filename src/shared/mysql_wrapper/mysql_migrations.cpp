// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "mysql_migrations.h"

#include "mysql_connection.h"
#include "mysql_exception.h"
#include "mysql_row.h"
#include "mysql_select.h"

#include "log/default_log_levels.h"
#include "virtual_dir/file_system_reader.h"

#include <iterator>

namespace mmo
{
	namespace mysql
	{
		namespace
		{
			/// Logs the current error of the connection as the reason why an update failed.
			void LogFailure(Connection& connection, const String& fileName, const std::size_t statement)
			{
				ELOG("Database update " << fileName << " failed in statement " << statement << ": "
					<< connection.GetErrorCode() << " - " << connection.GetErrorMessage());
			}

			/// Runs all statements of an update. The server skips the rest after an error, and only the result of the
			/// statement concerned tells about it, so every result has to be looked at.
			bool RunStatements(Connection& connection, const String& fileName, const String& statements)
			{
				std::size_t statement = 1;
				if (!connection.Execute(statements))
				{
					LogFailure(connection, fileName, statement);
					return false;
				}

				while (true)
				{
					if (auto* result = connection.StoreResult())
					{
						::mysql_free_result(result);
					}
					else if (connection.GetErrorCode() != 0)
					{
						LogFailure(connection, fileName, statement);
						return false;
					}

					// 0: there is another result, -1: that was the last one, above 0: the next statement failed.
					const int next = ::mysql_next_result(connection.GetHandle());
					if (next < 0)
					{
						return true;
					}

					++statement;
					if (next > 0)
					{
						LogFailure(connection, fileName, statement);
						return false;
					}
				}
			}

			/// Runs one update and enters it into the history.
			bool ApplyUpdate(Connection& connection, virtual_dir::FileSystemReader& reader, const String& fileName, const String& updateName)
			{
				const auto stream = reader.readFile(fileName, true);
				if (!stream)
				{
					ELOG("Database update " << fileName << " could not be read");
					return false;
				}

				String statements{ std::istreambuf_iterator<char>(*stream), std::istreambuf_iterator<char>() };
				statements += "\nINSERT INTO `history` (`id`) VALUES ('" + connection.EscapeString(updateName) + "');";

				try
				{
					Transaction transaction(connection);
					if (!RunStatements(connection, fileName, statements))
					{
						return false;
					}
					transaction.Commit();
				}
				catch (const Exception& exception)
				{
					ELOG("Database update " << fileName << " failed: " << exception.what());
					return false;
				}

				return true;
			}
		}

		bool ApplyMigrations(Connection& connection, const String& updatePath)
		{
			ILOG("Checking for database updates...");

			virtual_dir::FileSystemReader reader(updatePath);
			for (const auto& fileName : reader.queryEntries(""))
			{
				if (!fileName.ends_with(".sql"))
				{
					continue;
				}

				const String updateName = fileName.substr(0, fileName.size() - 4);

				bool isApplied = false;
				{
					Select select(connection, "SELECT 1 FROM `history` WHERE `id` = '" + connection.EscapeString(updateName) + "' LIMIT 1;");
					if (!select.Success())
					{
						ELOG("Could not check for database update " << fileName << ": " << connection.GetErrorCode() << " - " << connection.GetErrorMessage());
						return false;
					}
					isApplied = static_cast<bool>(Row(select));
				}

				if (isApplied)
				{
					continue;
				}

				ILOG("Applying database update " << updateName << "...");
				if (!ApplyUpdate(connection, reader, fileName, updateName))
				{
					// MySQL commits every change of a table at once, whatever the transaction says.
					ELOG("The server does not start on an incomplete database. Table changes made by " << fileName
						<< " before the error stay, the update runs again from its first statement on the next start");
					return false;
				}
			}

			return true;
		}
	}
}
