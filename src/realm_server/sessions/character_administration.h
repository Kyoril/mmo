// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "character_claims.h"
#include "database.h"
#include "messaging/message_bus.h"
#include "services/administration/administration_messages.h"

#include "base/non_copyable.h"

#include <functional>
#include <memory>

namespace mmo
{
	/// Deletes, restores, renames and purges characters, for their players as well as for admins. Answers ChangeCharacter.
	///
	/// Whoever plays the character is kicked. The character is changed only once it is claimed, which means its world
	/// node has saved it.
	class CharacterAdministration final : public NonCopyable
	{
	public:
		/// Has to go before the claims and the database, but the bus has to be stopped before.
		explicit CharacterAdministration(MessageBus& bus, CharacterClaims& claims, AsyncCharacterAdminDatabase& database);

	private:
		using Order = std::shared_ptr<const ChangeCharacter>;
		using Finish = std::function<void(CharacterChangeResult result)>;

	private:
		void Start(const Order& order, const Finish& finish);

		/// Reads the character and checks whether the order fits it.
		/// @param next Called if it does, instead of @p finish.
		void Look(const Order& order, const Finish& finish, std::function<void(const AdminCharacter& character)> next);

		void Claim(const Order& order, const Finish& finish);
		void Change(const Order& order, const AdminCharacter& character, const Finish& finish);

		/// Writes the change and tells the directory.
		/// @param name The name the character gets, if the order gives it one.
		void Store(const Order& order, const String& name, const Finish& finish);

	private:
		MessageBus& m_bus;
		CharacterClaims& m_claims;
		AsyncCharacterAdminDatabase& m_database;
	};
}
