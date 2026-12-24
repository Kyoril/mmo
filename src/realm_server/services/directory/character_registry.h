// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/non_copyable.h"
#include "messaging/endpoint.h"

#include <deque>
#include <functional>
#include <unordered_map>

namespace mmo
{
	/// Gives every character to one user at a time: a session that plays it, or somebody who changes it while it is
	/// offline. A world node saves a character while removing it, and whoever loaded it before that would see old data.
	class CharacterRegistry final : public NonCopyable
	{
	public:
		/// @param isGranted false if the claim was released while it waited.
		using Answer = std::function<void(bool isGranted)>;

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
		};

	private:
		/// By character, never empty. The first one has the character, the others wait.
		std::unordered_map<uint64, std::deque<Claimant>> m_claims;
	};
}
