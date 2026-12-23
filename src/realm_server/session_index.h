// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/non_copyable.h"
#include "base/typedefs.h"

#include <algorithm>
#include <unordered_map>
#include <utility>
#include <vector>

namespace mmo
{
	/// Finds sessions by account and character without searching. Several sessions can have the same key for a moment,
	/// when somebody logs in again; they are kept in the order in which they got it. Names compare exactly.
	/// @tparam T The session. The index does not own it: it has to be removed before it goes.
	template<typename T>
	class SessionIndex final : public NonCopyable
	{
	public:
		/// Sets the account of a session. Replaces an earlier one.
		void SetAccount(T& session, const uint64 id, const String& name)
		{
			Keys& keys = m_keys[&session];
			ForgetAccount(session, keys);
			keys.hasAccount = true;
			keys.accountId = id;
			keys.accountName = name;
			m_byAccount[id].push_back(&session);
			m_byAccountName[name].push_back(&session);
		}

		/// Sets the character of a session. Replaces an earlier one.
		void SetCharacter(T& session, const uint64 guid, const String& name)
		{
			Keys& keys = m_keys[&session];
			ForgetCharacter(session, keys);
			keys.hasCharacter = true;
			keys.characterGuid = guid;
			keys.characterName = name;
			m_byCharacter[guid].push_back(&session);
			m_byCharacterName[name].push_back(&session);
		}

		/// The session no longer has a character.
		void ClearCharacter(T& session)
		{
			if (const auto it = m_keys.find(&session); it != m_keys.end())
			{
				ForgetCharacter(session, it->second);
			}
		}

		/// Forgets a session.
		void Remove(T& session)
		{
			const auto it = m_keys.find(&session);
			if (it == m_keys.end())
			{
				return;
			}

			ForgetAccount(session, it->second);
			ForgetCharacter(session, it->second);
			m_keys.erase(it);
		}

		/// Finds the first session with a character, or nullptr.
		[[nodiscard]] T* FindByCharacter(const uint64 guid) const { return First(m_byCharacter, guid); }

		/// Finds the first session with a character, or nullptr.
		[[nodiscard]] T* FindByCharacterName(const String& name) const { return First(m_byCharacterName, name); }

		/// Finds the first session of an account, or nullptr.
		[[nodiscard]] T* FindByAccountName(const String& name) const { return First(m_byAccountName, name); }

		/// Gets all sessions of an account.
		[[nodiscard]] std::vector<T*> GetByAccount(const uint64 id) const
		{
			const auto it = m_byAccount.find(id);
			return it != m_byAccount.end() ? it->second : std::vector<T*>();
		}

	private:
		template<typename Key>
		using Map = std::unordered_map<Key, std::vector<T*>>;

		/// What a session is listed under.
		struct Keys
		{
			bool hasAccount = false;
			uint64 accountId = 0;
			String accountName;
			bool hasCharacter = false;
			uint64 characterGuid = 0;
			String characterName;
		};

	private:
		template<typename Key>
		static T* First(const Map<Key>& map, const Key& key)
		{
			const auto it = map.find(key);
			return it != map.end() ? it->second.front() : nullptr;
		}

		template<typename Key>
		static void Erase(Map<Key>& map, const Key& key, T& session)
		{
			const auto it = map.find(key);
			std::erase(it->second, &session);
			if (it->second.empty())
			{
				map.erase(it);
			}
		}

		void ForgetAccount(T& session, Keys& keys)
		{
			if (std::exchange(keys.hasAccount, false))
			{
				Erase(m_byAccount, keys.accountId, session);
				Erase(m_byAccountName, keys.accountName, session);
			}
		}

		void ForgetCharacter(T& session, Keys& keys)
		{
			if (std::exchange(keys.hasCharacter, false))
			{
				Erase(m_byCharacter, keys.characterGuid, session);
				Erase(m_byCharacterName, keys.characterName, session);
			}
		}

	private:
		std::unordered_map<T*, Keys> m_keys;
		Map<uint64> m_byAccount;
		Map<String> m_byAccountName;
		Map<uint64> m_byCharacter;
		Map<String> m_byCharacterName;
	};
}
