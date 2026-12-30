// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "character_claims.h"

#include "base/non_copyable.h"

#include <functional>
#include <memory>
#include <optional>

namespace mmo
{
	/// Gives a character of an account to a player, together with the realm bags, which all characters of the account share. The
	/// character that had them last has to be written before, wherever it was: the bags are loaded and saved with the character.
	///
	/// It never has two characters at once, so two logins cannot block each other. The holder only changes in the hands of
	/// somebody who has the character that is the holder. So whoever has a character and finds it to be the holder can rely on it.
	class RealmBagHandover final : public NonCopyable
	{
	public:
		/// Asks who has the realm bags of an account: 0 if nobody or a character that no longer exists, nothing if the database failed.
		/// Must not answer during the call.
		using FindHolder = std::function<void(uint64 account, std::function<void(std::optional<uint64>)>)>;

		/// Makes `next` the holder if `previous`, nobody or a character that no longer exists is. Answers with who is it now. Must not
		/// answer during the call.
		/// @param session The session number `previous` was claimed with. If it is no longer the last one, nothing is changed and the answer
		///        is nothing: the hub may have given this worker up and the character to somebody else. Ignored if `previous` is 0.
		using ChangeHolder = std::function<void(uint64 account, uint64 previous, uint64 session, uint64 next, std::function<void(std::optional<uint64>)>)>;

		/// @param claims Have to live as long as this.
		explicit RealmBagHandover(CharacterClaims& claims, FindHolder findHolder, ChangeHolder changeHolder);

	public:
		/// Asks for a character to play it. If it is granted, it has the realm bags until it is given back.
		/// @param completed As for CharacterClaims::Claim. Called once, never during the call.
		void Claim(uint64 account, uint64 character, CharacterClaims::Completed completed);

	private:
		struct Request;
		using RequestPtr = std::shared_ptr<Request>;

		/// Starts from the beginning, unless that was done too often.
		void Try(const RequestPtr& request);

		/// Waits for the character that has the bags, and makes the new one the holder.
		void TakeOver(const RequestPtr& request, uint64 previous);

		/// Takes the new character, and checks that it still is the holder.
		void TakeCharacter(const RequestPtr& request);

	private:
		CharacterClaims& m_claims;
		FindHolder m_findHolder;
		ChangeHolder m_changeHolder;
	};
}
