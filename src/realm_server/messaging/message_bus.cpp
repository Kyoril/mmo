// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "message_bus.h"

#include "base/macros.h"
#include "log/default_log_levels.h"

#include <utility>

namespace mmo
{
	MessageBus::MessageBus(Post post, std::function<GameTime()> now, const bool writesPackets, const WorkerId worker)
		: m_post(std::move(post))
		, m_now(std::move(now))
		, m_writesPackets(writesPackets)
		, m_worker(worker)
	{
	}

	MessageBus::~MessageBus()
	{
		Stop();
	}

	Endpoint MessageBus::GetWorker() const
	{
		ASSERT(m_worker);
		return Endpoint::Worker(*m_worker);
	}

	std::vector<WorkerId> MessageBus::GetWorkers() const
	{
		std::set<WorkerId> workers;
		if (m_worker)
		{
			workers.insert(*m_worker);
		}
		for (const auto& [worker, route] : m_workerRoutes)
		{
			workers.insert(worker);
		}
		return { workers.begin(), workers.end() };
	}

	void MessageBus::SetWorker(const WorkerId worker)
	{
		m_worker = worker;
	}

	void MessageBus::SetHub()
	{
		m_worker.reset();
	}

	void MessageBus::AddWorkerRoute(const WorkerId worker, IBusRoute& route)
	{
		ASSERT(worker != m_worker);
		m_workerRoutes[worker] = &route;
	}

	void MessageBus::SetHubRoute(IBusRoute& route)
	{
		m_hubRoute = &route;
		m_hasServices = false;
		m_areServicesOpen = false;
		for (const auto& [id, subscribers] : m_subscribers)
		{
			SendSubscription(id);
		}
	}

	void MessageBus::RemoveWorkerRoute(const WorkerId worker)
	{
		m_workerRoutes.erase(worker);
		m_remoteSubscriptions.erase(worker);
		AbandonRequests([worker](const Endpoint receiver) { return receiver == Endpoint::Worker(worker); });
	}

	void MessageBus::RemoveHubRoute()
	{
		m_hubRoute = nullptr;
		AbandonRequests([](const Endpoint receiver) { return !receiver.IsWorker(); });
	}

	void MessageBus::Receive(RemoteMessage message)
	{
		if (*m_isRunning)
		{
			PostWork([this, message = std::move(message)]() { DeliverRemote(message); });
		}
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
		LogDropped();
	}

	void MessageBus::LogDropped()
	{
		// A lost worker is written to thousands of times a second.
		for (const auto& [receiver, count] : std::exchange(m_dropped, {}))
		{
			WLOG(count << " messages to " << receiver << " were dropped: there is no way to it");
		}
	}

	void MessageBus::Stop()
	{
		*m_isRunning = false;
		m_requests.clear();
	}

	void MessageBus::AddHandler(const Endpoint receiver, const MessageId id, Handler handler, const ReadFunction read)
	{
		const bool isNew = m_handlers.emplace(std::pair(receiver, id), Receiver{ std::move(handler), read }).second;
		VERIFY(isNew);
		if (receiver.IsWorker())
		{
			m_localWorkers.insert(receiver);
		}
	}

	void MessageBus::AddSubscriber(const Endpoint receiver, const MessageId id, Handler handler, const ReadFunction read)
	{
		std::vector<Subscriber>& subscribers = m_subscribers[id];
		subscribers.push_back({ receiver, std::make_shared<const Handler>(std::move(handler)), read });
		if (subscribers.size() == 1 && m_hubRoute)
		{
			SendSubscription(id);
		}
	}

	void MessageBus::SendSubscription(const MessageId id) const
	{
		if (*m_isRunning)
		{
			m_hubRoute->Send({ MessageKind::Subscription, GetWorker(), Endpoint::Service(ServiceId::Directory), id, 0, {} });
		}
	}

	IBusRoute* MessageBus::FindRoute(const Endpoint receiver) const
	{
		if (!receiver.IsWorker())
		{
			return m_hubRoute;
		}

		const auto it = m_workerRoutes.find(receiver.GetWorker());
		return it != m_workerRoutes.end() ? it->second : nullptr;
	}

	bool MessageBus::SendRemote(const RemoteMessage& message)
	{
		if (IBusRoute* const route = FindRoute(message.receiver))
		{
			route->Send(message);
			return true;
		}

		++m_dropped[message.receiver];
		return false;
	}

	std::vector<WorkerId> MessageBus::GetRemoteSubscribers(const MessageId id) const
	{
		std::vector<WorkerId> workers;
		for (const auto& [worker, events] : m_remoteSubscriptions)
		{
			if (events.contains(id))
			{
				workers.push_back(worker);
			}
		}
		return workers;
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

		it->second.handler(sender, message, {});
	}

	void MessageBus::DeliverRemote(const RemoteMessage& message)
	{
		if (message.sender.IsWorker() && !m_workerRoutes.contains(message.sender.GetWorker()))
		{
			// Lost since it sent this, and whoever cleans up after it has done so.
			WLOG("Message " << static_cast<uint16>(message.id) << " was dropped: " << message.sender << " is gone");
			return;
		}

		switch (message.kind)
		{
		case MessageKind::Answer:
		case MessageKind::NoAnswer:
			DeliverRemoteAnswer(message);
			return;
		case MessageKind::Event:
			DeliverRemoteEvent(message);
			return;
		case MessageKind::Subscription:
			if (message.sender.IsWorker())
			{
				m_remoteSubscriptions[message.sender.GetWorker()].insert(message.id);
			}
			return;
		default:
			break;
		}

		const auto it = m_handlers.find(std::pair(message.receiver, message.id));
		if (it == m_handlers.end())
		{
			ELOG("Message " << static_cast<uint16>(message.id) << " from " << message.sender << " was dropped: " << message.receiver << " does not take it");
		}
		else if (const std::shared_ptr<const void> content = it->second.read(message.payload))
		{
			it->second.handler(message.sender, content.get(), { message.request, true });
			return;
		}

		if (message.kind == MessageKind::Request)
		{
			SendRemote({ MessageKind::NoAnswer, message.receiver, message.sender, message.id, message.request, {} });
		}
	}

	void MessageBus::DeliverRemoteAnswer(const RemoteMessage& message)
	{
		// Already ended, or not asked.
		const auto it = m_requests.find(message.request);
		if (it == m_requests.end() || !it->second.isRemote || it->second.receiver != message.sender)
		{
			return;
		}

		const std::shared_ptr<const void> answer = message.kind == MessageKind::Answer ? it->second.readAnswer(message.payload) : nullptr;
		CompleteRequest(message.request, answer.get());
	}

	void MessageBus::DeliverRemoteEvent(const RemoteMessage& message) const
	{
		const auto it = m_subscribers.find(message.id);
		if (it == m_subscribers.end())
		{
			return;
		}

		// A copy, because a subscriber may bring others.
		const std::vector<Subscriber> subscribers = it->second;
		const std::shared_ptr<const void> event = subscribers.front().read(message.payload);
		if (!event)
		{
			return;
		}

		for (const Subscriber& subscriber : subscribers)
		{
			if (*m_isRunning)
			{
				(*subscriber.handler)(message.sender, event.get(), {});
			}
		}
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

		it->second.handler(sender, message, { requestId, false });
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
			PostWork([sender, handler = subscriber.handler, event]() { (*handler)(sender, event.get(), {}); });
		}
	}

	uint64 MessageBus::OpenRequest(const Endpoint receiver, const bool isRemote, const GameTime limit, std::function<void(const void*)> completed,
		const ReadFunction readAnswer)
	{
		const uint64 requestId = m_nextRequestId++;
		m_requests.emplace(requestId, OpenedRequest{ receiver, isRemote, m_now() + limit, std::move(completed), readAnswer });
		return requestId;
	}

	void MessageBus::AbandonRequests(const std::function<bool(Endpoint)>& isGone)
	{
		for (const auto& [requestId, request] : m_requests)
		{
			if (request.isRemote && isGone(request.receiver))
			{
				PostWork([this, requestId]() { CompleteRequest(requestId, nullptr); });
			}
		}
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
