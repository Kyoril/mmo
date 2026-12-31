// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "realm_bag_handover.h"

#include "base/utilities.h"
#include "log/default_log_levels.h"

#include <utility>

namespace mmo
{
	namespace
	{
		/// There is another attempt only if another login of the account got ahead. Everything else that fails ends the request at once.
		constexpr uint32 MaxAttempts = 3;
	}

	struct RealmBagHandover::Request
	{
		uint64 account = 0;
		uint64 character = 0;
		CharacterClaims::Completed completed;
		uint32 attempts = 0;
	};

	RealmBagHandover::RealmBagHandover(CharacterClaims& claims, FindHolder findHolder, ChangeHolder changeHolder)
		: m_claims(claims)
		, m_findHolder(std::move(findHolder))
		, m_changeHolder(std::move(changeHolder))
	{
	}

	void RealmBagHandover::Claim(const uint64 account, const uint64 character, CharacterClaims::Completed completed)
	{
		Try(std::make_shared<Request>(Request{ account, character, std::move(completed) }));
	}

	void RealmBagHandover::Try(const RequestPtr& request)
	{
		if (request->attempts == MaxAttempts)
		{
			WLOG("Character " << log_hex_digit(request->character) << " does not get the realm bags of account " << request->account);
			request->completed(std::nullopt);
			return;
		}
		++request->attempts;

		m_findHolder(request->account, [this, request](const std::optional<uint64> holder)
		{
			if (!holder)
			{
				request->completed(std::nullopt);
			}
			else if (*holder == 0 || *holder == request->character)
			{
				TakeCharacter(request);
			}
			else
			{
				TakeOver(request, *holder);
			}
		});
	}

	void RealmBagHandover::TakeOver(const RequestPtr& request, const uint64 previous)
	{
		// Granted when everything of it is written.
		m_claims.Claim(previous, [this, request, previous](const std::optional<uint64> claim)
		{
			if (!claim)
			{
				request->completed(std::nullopt);
				return;
			}

			m_changeHolder(request->account, previous, m_claims.GetSession(previous).value_or(0), request->character, [this, request, previous, claim = *claim](const std::optional<uint64> holder)
			{
				m_claims.EndUse(previous, claim);
				if (!holder)
				{
					request->completed(std::nullopt);
				}
				else if (*holder == request->character)
				{
					TakeCharacter(request);
				}
				else
				{
					Try(request);
				}
			});
		});
	}

	void RealmBagHandover::TakeCharacter(const RequestPtr& request)
	{
		m_claims.Claim(request->character, [this, request](const std::optional<uint64> claim)
		{
			if (!claim)
			{
				request->completed(std::nullopt);
				return;
			}

			// While nobody had the character, another login may have taken the bags away again. This also stores the first holder.
			m_changeHolder(request->account, 0, 0, request->character, [this, request, claim = *claim](const std::optional<uint64> holder)
			{
				if (holder == request->character)
				{
					request->completed(claim);
					return;
				}

				m_claims.EndUse(request->character, claim);
				if (holder)
				{
					Try(request);
				}
				else
				{
					request->completed(std::nullopt);
				}
			});
		});
	}
}
