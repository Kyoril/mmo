// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "join_callback_registry.h"

namespace mmo
{
	void JoinCallbackRegistry::Register(const uint64 characterGuid, JoinWorldCallback callback)
	{
		if (!callback)
		{
			return;
		}

		std::scoped_lock lock{ m_mutex };
		m_callbacks.insert_or_assign(characterGuid, std::move(callback));
	}

	bool JoinCallbackRegistry::Answer(const uint64 characterGuid, const InstanceId& instanceId, const JoinAnswer answer)
	{
		JoinWorldCallback callback;

		{
			std::scoped_lock lock{ m_mutex };

			const auto it = m_callbacks.find(characterGuid);
			if (it == m_callbacks.end())
			{
				return false;
			}

			callback = it->second;
			if (answer != JoinAnswer::Prepared)
			{
				m_callbacks.erase(it);
			}
		}

		// Invoked outside the lock: the callback may start another join for the same character.
		callback(instanceId, answer);
		return true;
	}

	void JoinCallbackRegistry::Forget(const uint64 characterGuid)
	{
		std::scoped_lock lock{ m_mutex };
		m_callbacks.erase(characterGuid);
	}

	size_t JoinCallbackRegistry::FailAll()
	{
		std::map<uint64, JoinWorldCallback> callbacks;

		{
			std::scoped_lock lock{ m_mutex };
			callbacks.swap(m_callbacks);
		}

		for (const auto& [characterGuid, callback] : callbacks)
		{
			callback(InstanceId(), JoinAnswer::Failed);
		}

		return callbacks.size();
	}
}
