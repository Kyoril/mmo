// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "whisper.h"

#include "services/directory/directory_messages.h"

namespace mmo
{
	void SendWhisper(MessageBus& bus, const Endpoint worker, const uint64 sender, const String& targetName, String text, std::function<void(WhisperResult)> completed)
	{
		bus.Request(worker, Endpoint::Service(ServiceId::Directory), FindCharacter{ targetName },
			[&bus, worker, sender, text = std::move(text), completed = std::move(completed)](const std::optional<CharacterFound>& target)
			{
				if (!target)
				{
					completed(WhisperResult::Unavailable);
					return;
				}

				if (!target->isOnline)
				{
					completed(WhisperResult::NotOnline);
					return;
				}

				bus.Request(worker, Endpoint::Worker(target->worker), DeliverWhisper{ target->character, sender, text },
					[completed](const std::optional<WhisperDelivered>& delivered)
					{
						completed(!delivered ? WhisperResult::Unavailable : delivered->isShown ? WhisperResult::Sent : WhisperResult::NotOnline);
					});
			});
	}
}
