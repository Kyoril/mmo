// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "character_administration.h"

#include "character_name.h"
#include "services/directory/directory_messages.h"

#include "log/default_log_levels.h"

#include <optional>
#include <utility>

namespace mmo
{
	namespace
	{
		constexpr Endpoint Directory = Endpoint::Service(ServiceId::Directory);

		/// Checks whether an order fits the character.
		/// @returns The result if nothing is left to do, otherwise nothing.
		std::optional<CharacterChangeResult> Check(const ChangeCharacter& order, const AdminCharacter& character)
		{
			const bool isDeleted = !character.account;
			switch (order.action)
			{
			case CharacterAction::Delete:
				return isDeleted ? std::optional(CharacterChangeResult::AlreadyDeleted) : std::nullopt;

			case CharacterAction::Purge:
				return isDeleted || order.isForced != 0 ? std::nullopt : std::optional(CharacterChangeResult::NotDeleted);

			case CharacterAction::Rename:
				if (isDeleted)
				{
					return CharacterChangeResult::AlreadyDeleted;
				}
				if (order.name == character.name)
				{
					return CharacterChangeResult::Done;
				}
				if (!IsValidCharacterName(order.name))
				{
					return CharacterChangeResult::InvalidName;
				}
				break;

			case CharacterAction::Restore:
				if (!isDeleted)
				{
					return CharacterChangeResult::NotDeleted;
				}
				if (!IsValidCharacterName(order.name.empty() ? character.deletedName : order.name))
				{
					return CharacterChangeResult::InvalidName;
				}
				break;
			}
			return character.isNameInUse ? std::optional(CharacterChangeResult::NameInUse) : std::nullopt;
		}
	}

	CharacterAdministration::CharacterAdministration(MessageBus& bus, CharacterClaims& claims, AsyncCharacterAdminDatabase& database)
		: m_bus(bus)
		, m_claims(claims)
		, m_database(database)
	{
		bus.Answer<ChangeCharacter>(bus.GetWorker(), [this](Endpoint, const ChangeCharacter& request, const std::function<void(CharacterChanged)>& answer)
		{
			Start(std::make_shared<const ChangeCharacter>(request), [answer](const CharacterChangeResult result) { answer({ result }); });
		});
	}

	void CharacterAdministration::Start(const Order& order, const Finish& finish)
	{
		Look(order, finish, [this, order, finish](const AdminCharacter& character)
		{
			m_bus.Request(m_bus.GetWorker(), Directory, NameCharacters{ { order->character } }, [this, order, finish, account = character.account](const std::optional<CharactersNamed>& online)
			{
				if (!online)
				{
					finish(CharacterChangeResult::Failed);
					return;
				}

				if (account && !online->names.empty() && !online->names.front().empty())
				{
					m_bus.Send(m_bus.GetWorker(), Directory, KickAccount{ *account, true, auth::session_kick_reason::CharacterChanged });
				}

				// At once, so that a player who comes back quickly waits behind this.
				Claim(order, finish);
			});
		});
	}

	void CharacterAdministration::Look(const Order& order, const Finish& finish, std::function<void(const AdminCharacter& character)> next)
	{
		const auto found = [order, finish, next = std::move(next)](const std::optional<AdminCharacter>& character)
		{
			if (!character)
			{
				finish(CharacterChangeResult::NotFound);
			}
			else if (const std::optional<CharacterChangeResult> result = Check(*order, *character))
			{
				finish(*result);
			}
			else
			{
				next(*character);
			}
		};
		m_database.asyncRequestKeyedOrFail(order->character, found, [finish]() { finish(CharacterChangeResult::Failed); },
			&ICharacterAdminDatabase::FindCharacter, order->character, order->name);
	}

	void CharacterAdministration::Claim(const Order& order, const Finish& finish)
	{
		m_claims.Claim(order->character, [this, order, finish](const std::optional<uint64> claim)
		{
			if (!claim)
			{
				finish(CharacterChangeResult::Busy);
				return;
			}

			const Finish release = [this, order, finish, claim = *claim](const CharacterChangeResult result)
			{
				m_claims.EndUse(order->character, claim);
				finish(result);
			};

			// Somebody else may have changed it meanwhile.
			Look(order, release, [this, order, release](const AdminCharacter& character) { Change(order, character, release); });
		});
	}

	void CharacterAdministration::Change(const Order& order, const AdminCharacter& character, const Finish& finish)
	{
		if (order->action == CharacterAction::Purge && character.account)
		{
			// The database removes the group and the guild it leads along with it, so the services have to go first. They
			// have heard of it when the directory answers what it is asked afterwards.
			m_bus.Send(m_bus.GetWorker(), Directory, DeleteCharacter{ order->character });
			m_bus.Request(m_bus.GetWorker(), Directory, NameCharacters{}, [this, order, finish](const std::optional<CharactersNamed>& answer)
			{
				if (answer)
				{
					Store(order, String(), finish);
				}
				else
				{
					finish(CharacterChangeResult::Failed);
				}
			});
			return;
		}

		Store(order, order->name.empty() ? character.deletedName : order->name, finish);
	}

	void CharacterAdministration::Store(const Order& order, const String& name, const Finish& finish)
	{
		m_database.asyncRequestKeyed<CharacterChangeResult>(order->character,
			[order, name](ICharacterAdminDatabase* const database)
			{
				try
				{
					bool isNameFree = true;
					switch (order->action)
					{
					case CharacterAction::Delete:
						database->SoftDeleteCharacter(order->character);
						break;
					case CharacterAction::Restore:
						isNameFree = database->RestoreCharacter(order->character, name);
						break;
					case CharacterAction::Rename:
						isNameFree = database->RenameCharacter(order->character, name);
						break;
					case CharacterAction::Purge:
						database->PurgeCharacter(order->character);
						break;
					}
					return isNameFree ? CharacterChangeResult::Done : CharacterChangeResult::NameInUse;
				}
				catch (const std::exception& error)
				{
					defaultLogException(error);
					return CharacterChangeResult::Failed;
				}
			},
			[this, order, name, finish](const CharacterChangeResult result)
			{
				if (result == CharacterChangeResult::Done)
				{
					ILOG("Character " << order->character << " was changed (action " << static_cast<uint32>(order->action) << ")");
					if (order->action == CharacterAction::Delete)
					{
						m_bus.Send(m_bus.GetWorker(), Directory, DeleteCharacter{ order->character });
					}
					else if (order->action == CharacterAction::Rename)
					{
						m_bus.Send(m_bus.GetWorker(), Directory, RenameCharacter{ order->character, name });
					}
				}
				finish(result);
			});
	}
}
