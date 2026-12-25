// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "messaging/message_bus.h"

#include <functional>

namespace mmo
{
	/// What became of a whisper.
	enum class WhisperResult : uint8
	{
		/// The recipient got it.
		Sent,

		/// Nobody is online under this name.
		NotOnline,

		/// Nobody could say who is online, or the worker of the recipient did not answer.
		Unavailable
	};

	/// Sends a whisper to whoever is online under a name.
	/// @param worker The worker of the sender.
	/// @param sender The character that whispers.
	/// @param completed Called once, never during this call.
	void SendWhisper(MessageBus& bus, Endpoint worker, uint64 sender, const String& targetName, String text, std::function<void(WhisperResult)> completed);
}
