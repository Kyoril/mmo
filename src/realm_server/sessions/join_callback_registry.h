// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "game/game.h"

#include <functional>
#include <map>
#include <mutex>

namespace mmo
{
	/// How a world node answered a character join request.
	enum class JoinAnswer : uint8
	{
		Failed,

		/// The node has the character and waits for its client. Another answer follows.
		Prepared,

		/// The character is in the world.
		Joined
	};

	/// Called when a world node answered a character join request. The instance is only valid if the
	/// request did not fail.
	typedef std::function<void(InstanceId instanceId, JoinAnswer answer)> JoinWorldCallback;

	/// Keeps the pending join request per character until the world node answers it.
	///
	/// There is at most one pending request per character. A world node can answer a character
	/// more than once (the client timed out on a slow instance creation and asked again), so an
	/// answer without a pending request is expected and must be ignored, never invoked.
	class JoinCallbackRegistry final
	{
	public:
		/// Stores the callback for the character's join request. A request still pending for the
		/// same character is replaced: it belongs to an attempt the client has given up on.
		/// @param characterGuid The joining character.
		/// @param callback Called with the world node's answer. An empty callback is not stored.
		void Register(uint64 characterGuid, JoinWorldCallback callback);

		/// Hands the world node's answer to the character's pending request. The request is forgotten
		/// unless the character was only prepared.
		/// @returns true if a pending request received the answer, false if there was none.
		bool Answer(uint64 characterGuid, const InstanceId& instanceId, JoinAnswer answer);

		/// Drops the character's pending request without an answer: the node gave the character back.
		void Forget(uint64 characterGuid);

		/// Answers every pending request with a failure, because the world node is gone and will
		/// never answer. Requests registered by the callbacks themselves stay pending.
		/// @returns The number of requests that were answered.
		size_t FailAll();

	private:
		std::mutex m_mutex;
		std::map<uint64, JoinWorldCallback> m_callbacks;
	};
}
