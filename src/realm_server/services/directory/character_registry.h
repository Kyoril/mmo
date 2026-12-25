// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/non_copyable.h"
#include "messaging/endpoint.h"

#include <deque>
#include <functional>
#include <optional>
#include <unordered_map>

namespace mmo
{
	/// Gives every character to one user at a time: a session that plays it, or somebody who changes it while it is
	/// offline. A world node saves a character while removing it, and whoever loaded it before that would see old data.
	class CharacterRegistry final : public NonCopyable
	{
	public:
		/// @param session The session number of the character from now on. Nothing if the claim was released while it waited, or
		///        if the number could not be stored.
		using Answer = std::function<void(std::optional<uint64> session)>;

		/// Raises the session number of a character in the database.
		/// @param raised To be called once, now or later, with the new number or nothing if that failed.
		using Raise = std::function<void(uint64 character, std::function<void(std::optional<uint64> session)> raised)>;

		explicit CharacterRegistry(Raise raise);

	public:
		/// Asks for a character.
		/// @param claim Number of the claim, which its worker never uses twice.
		/// @param answer Called once, as soon as everybody who asked before has released the character.
		void Claim(uint64 character, WorkerId worker, uint64 claim, Answer answer);

		/// Ends a claim, whether it was granted or still waits. Ignored if it is not known.
		void Release(uint64 character, WorkerId worker, uint64 claim);

	private:
		struct Claimant
		{
			WorkerId worker = 0;
			uint64 claim = 0;

			/// Empty once it was called.
			Answer answer;

			/// Whether the number for it is being stored. It has to stay the first one until that is done.
			bool isRaising = false;
			bool isReleased = false;
		};

	private:
		/// Gives a character to the first one who waits for it.
		void Grant(uint64 character);
		void OnRaised(uint64 character, std::optional<uint64> session);

		/// The first claim is over.
		void RemoveFirst(uint64 character);

	private:
		Raise m_raise;

		/// By character, never empty. The first one has the character, the others wait.
		std::unordered_map<uint64, std::deque<Claimant>> m_claims;
	};
}
