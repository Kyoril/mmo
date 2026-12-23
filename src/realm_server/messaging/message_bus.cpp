// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "message_bus.h"

#include "base/macros.h"
#include "log/default_log_levels.h"

namespace mmo
{
	MessageBus::MessageBus(Post post, std::function<GameTime()> now, const bool writesPackets)
		: m_post(std::move(post))
		, m_now(std::move(now))
		, m_writesPackets(writesPackets)
	{
	}

	MessageBus::~MessageBus()
	{
		Stop();
	}

	void MessageBus::Update()
	{
		std::vector<uint64> expired;
		const GameTime now = m_now();
		for (const auto& [requestId, request] : m_requests)
		{
			if (request.deadline <= now)
			{
				expired.push_back(requestId);
			}
		}

		for (const uint64 requestId : expired)
		{
			WLOG("Request " << requestId << " was not answered in time");
			CompleteRequest(requestId, nullptr);
		}
	}

	void MessageBus::Stop()
	{
		*m_isRunning = false;
		m_requests.clear();
	}

	void MessageBus::AddHandler(const Endpoint receiver, const MessageId id, Handler handler)
	{
		const bool isNew = m_handlers.emplace(std::pair(receiver, id), std::move(handler)).second;
		VERIFY(isNew);
	}

	void MessageBus::AddSubscriber(const Endpoint receiver, const MessageId id, Handler handler)
	{
		m_subscribers[id].push_back({ receiver, std::make_shared<const Handler>(std::move(handler)) });
	}

	void MessageBus::PostWork(std::function<void()> work)
	{
		m_post([isRunning = m_isRunning, work = std::move(work)]()
		{
			if (*isRunning)
			{
				work();
			}
		});
	}

	void MessageBus::Deliver(const Endpoint sender, const Endpoint receiver, const MessageId id, const void* message) const
	{
		const auto it = m_handlers.find(std::pair(receiver, id));
		if (it == m_handlers.end())
		{
			ELOG("Message " << static_cast<uint16>(id) << " from " << sender << " was dropped: " << receiver << " does not take it");
			return;
		}

		it->second(sender, message, 0);
	}

	void MessageBus::DeliverRequest(const Endpoint sender, const Endpoint receiver, const MessageId id, const void* message, const uint64 requestId)
	{
		const auto it = m_handlers.find(std::pair(receiver, id));
		if (it == m_handlers.end())
		{
			ELOG("Request " << static_cast<uint16>(id) << " from " << sender << " was dropped: " << receiver << " does not answer it");
			CompleteRequest(requestId, nullptr);
			return;
		}

		it->second(sender, message, requestId);
	}

	void MessageBus::PublishPacked(const Endpoint sender, const MessageId id, const std::shared_ptr<const void>& event)
	{
		const auto it = m_subscribers.find(id);
		if (it == m_subscribers.end())
		{
			return;
		}

		for (const Subscriber& subscriber : it->second)
		{
			PostWork([sender, handler = subscriber.handler, event]() { (*handler)(sender, event.get(), 0); });
		}
	}

	uint64 MessageBus::OpenRequest(const GameTime limit, std::function<void(const void*)> completed)
	{
		const uint64 requestId = m_nextRequestId++;
		m_requests.emplace(requestId, OpenedRequest{ m_now() + limit, std::move(completed) });
		return requestId;
	}

	void MessageBus::CompleteRequest(const uint64 requestId, const void* answer)
	{
		// Already answered, or its time was up.
		const auto it = m_requests.find(requestId);
		if (it == m_requests.end())
		{
			return;
		}

		// Taken out first: whoever is called may send the next request.
		const auto completed = std::move(it->second.completed);
		m_requests.erase(it);
		completed(answer);
	}

	void MessageBus::ReportUnreadable(const MessageId id, const size_t size, const size_t rest)
	{
		ELOG("Message " << static_cast<uint16>(id) << " was dropped: it could not be read back (" << size << " bytes, " << rest << " left over)");
	}
}
