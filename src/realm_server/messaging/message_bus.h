// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "bus_route.h"
#include "endpoint.h"
#include "message_ids.h"

#include "base/clock.h"
#include "base/non_copyable.h"
#include "base/typedefs.h"
#include "binary_io/memory_source.h"
#include "binary_io/reader.h"
#include "binary_io/vector_sink.h"
#include "binary_io/writer.h"

#include <concepts>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <utility>
#include <vector>

namespace mmo
{
	/// A message: a plain struct that can be written to a packet and read back.
	template<class T>
	concept BusMessage = std::default_initializable<T> && std::copyable<T> && requires(const T& message, T& target, io::Writer& writer, io::Reader& reader)
	{
		{ T::Id } -> std::convertible_to<MessageId>;
		message.Write(writer);
		{ target.Read(reader) } -> std::same_as<bool>;
	};

	/// A message that expects an answer.
	template<class T>
	concept BusRequest = BusMessage<T> && BusMessage<typename T::Answer>;

	/// How long a request waits for its answer.
	constexpr GameTime DefaultRequestLimit = 5 * constants::OneSecond;

	/// Carries messages between the services and the workers of a realm.
	///
	/// Messages are always delivered through the message loop, never during the call that sends them, and
	/// they arrive in the order they were sent. So a sender never has to expect that a message has already
	/// had an effect, whether the receiver is in this process or in another one.
	///
	/// What goes to an endpoint of another process takes the route to it. Without routes, and between endpoints
	/// of this process, nothing is written to a packet.
	///
	/// Main thread only.
	class MessageBus final : public NonCopyable
	{
	public:
		/// Queues work for the message loop. Work has to run in the order it was queued.
		using Post = std::function<void(std::function<void()>)>;

		/// @param post Queues work for the message loop.
		/// @param now Gets the current time.
		/// @param writesPackets Whether every message is written to a packet and read back, as it is between
		///        processes. For tests: it finds messages that lose something on the way.
		/// @param worker The worker of this process.
		explicit MessageBus(Post post, std::function<GameTime()> now, bool writesPackets, WorkerId worker = LocalWorker);

		~MessageBus() override;

	public:
		/// Gets the worker of this process. Only if it has one.
		[[nodiscard]] Endpoint GetWorker() const;

		/// Gets every worker that can be reached: the one of this process, if it has one, and those with a route.
		[[nodiscard]] std::vector<WorkerId> GetWorkers() const;

		/// Sets the worker of this process. Only before anything is registered for it.
		void SetWorker(WorkerId worker);

		/// This process has no worker.
		void SetHub();

		/// Sets the way to a worker in another process. It has to stay until it is removed.
		void AddWorkerRoute(WorkerId worker, IBusRoute& route);

		/// Sets the way to the services and the REST API, if they are in another process. It has to stay until
		/// it is removed, and even then they are not in this process. The hub is told at once which events this process wants.
		void SetHubRoute(IBusRoute& route);

		/// A worker cannot be reached any more. The open requests to it end without an answer, and its
		/// subscriptions are forgotten.
		void RemoveWorkerRoute(WorkerId worker);

		/// The services cannot be reached any more. The open requests to them end without an answer.
		void RemoveHubRoute();

		/// Sets whether the services at the hub know enough to answer. They do not at first, with every new way to them.
		void SetServicesOpen(const bool isOpen) { m_areServicesOpen = isOpen; }

		/// Whether an order to a service arrives now and it can carry it out. Always true where the services are in this process.
		/// What is sent otherwise may still arrive.
		[[nodiscard]] bool AreServicesReachable() const { return m_hasServices || (m_areServicesOpen && m_hubRoute && m_hubRoute->IsConnected()); }

		/// Takes a message from another process. It is delivered through the message loop.
		void Receive(RemoteMessage message);

		/// Registers who takes the orders of type T sent to @p receiver. There can be only one.
		template<BusMessage T>
		void Handle(const Endpoint receiver, std::function<void(Endpoint sender, const T& message)> handler)
		{
			AddHandler(receiver, T::Id, [handler = std::move(handler)](const Endpoint sender, const void* message, const Origin&)
			{
				handler(sender, *static_cast<const T*>(message));
			}, &ReadMessage<T>);
		}

		/// Registers who answers the requests of type T sent to @p receiver. There can be only one. The answer
		/// may be given during the call or later; only the first one counts.
		template<BusRequest T>
		void Answer(const Endpoint receiver, std::function<void(Endpoint sender, const T& request, std::function<void(typename T::Answer)> answer)> handler)
		{
			AddHandler(receiver, T::Id, [this, isRunning = m_isRunning, receiver, handler = std::move(handler)](const Endpoint sender, const void* message, const Origin& origin)
			{
				handler(sender, *static_cast<const T*>(message), [this, isRunning, receiver, sender, origin](typename T::Answer answer)
				{
					if (!*isRunning)
					{
						return;
					}

					if (origin.isRemote)
					{
						SendRemote({ MessageKind::Answer, receiver, sender, T::Id, origin.request, WriteMessage(answer) });
						return;
					}

					if (const auto passed = Pack(std::move(answer)))
					{
						PostWork([this, request = origin.request, passed]() { CompleteRequest(request, passed.get()); });
					}
				});
			}, &ReadMessage<T>);
		}

		/// Registers @p receiver for the events of type T.
		template<BusMessage T>
		void Subscribe(const Endpoint receiver, std::function<void(const T& event)> handler)
		{
			AddSubscriber(receiver, T::Id, [handler = std::move(handler)](Endpoint, const void* message, const Origin&)
			{
				handler(*static_cast<const T*>(message));
			}, &ReadMessage<T>);
		}

		/// Sends an order. Without a way to its receiver it is dropped.
		template<BusMessage T>
		void Send(const Endpoint sender, const Endpoint receiver, T message)
		{
			if (!*m_isRunning)
			{
				return;
			}

			if (!IsLocal(receiver))
			{
				SendRemote({ MessageKind::Order, sender, receiver, T::Id, 0, WriteMessage(message) });
				return;
			}

			if (const auto passed = Pack(std::move(message)))
			{
				PostWork([this, sender, receiver, passed]() { Deliver(sender, receiver, T::Id, passed.get()); });
			}
		}

		/// Tells every subscriber that something happened.
		template<BusMessage T>
		void Publish(const Endpoint sender, T event)
		{
			if (!*m_isRunning)
			{
				return;
			}

			if (const std::vector<WorkerId> workers = GetRemoteSubscribers(T::Id); !workers.empty())
			{
				RemoteMessage message{ MessageKind::Event, sender, sender, T::Id, 0, WriteMessage(event) };
				for (const WorkerId worker : workers)
				{
					message.receiver = Endpoint::Worker(worker);
					SendRemote(message);
				}
			}

			if (const auto passed = Pack(std::move(event)))
			{
				PublishPacked(sender, T::Id, passed);
			}
		}

		/// Sends a request.
		/// @param completed Called once with the answer, or with nothing if there was none within @p limit.
		///        Not called at all if the bus is stopped before.
		template<BusRequest T>
		void Request(const Endpoint sender, const Endpoint receiver, T request,
			std::function<void(std::optional<typename T::Answer> answer)> completed, const GameTime limit = DefaultRequestLimit)
		{
			if (!*m_isRunning)
			{
				return;
			}

			const bool isRemote = !IsLocal(receiver);
			const uint64 requestId = OpenRequest(receiver, isRemote, limit, [completed = std::move(completed)](const void* answer)
			{
				completed(answer ? std::optional(*static_cast<const typename T::Answer*>(answer)) : std::nullopt);
			}, &ReadMessage<typename T::Answer>);

			if (isRemote)
			{
				if (!SendRemote({ MessageKind::Request, sender, receiver, T::Id, requestId, WriteMessage(request) }))
				{
					PostWork([this, requestId]() { CompleteRequest(requestId, nullptr); });
				}
				return;
			}

			if (const auto passed = Pack(std::move(request)))
			{
				PostWork([this, sender, receiver, requestId, passed]() { DeliverRequest(sender, receiver, T::Id, passed.get(), requestId); });
			}
		}

		/// Gets the current time.
		[[nodiscard]] GameTime GetNow() const { return m_now(); }

		/// Ends the requests whose time is up, and logs how much was dropped. To be called once a second.
		void Update();

		/// Drops everything that is queued and every open request, without calling anybody. Nothing can be sent
		/// afterwards.
		void Stop();

	private:
		/// Where the answer to a request belongs.
		struct Origin
		{
			/// The number of the request at the one who asks, 0 for anything but a request.
			uint64 request = 0;

			/// Whether the one who asks is in another process.
			bool isRemote = false;
		};

		/// @param message The message, whose type belongs to the id the handler was registered for.
		using Handler = std::function<void(Endpoint sender, const void* message, const Origin& origin)>;

		/// Reads a message of one type from a packet.
		/// @returns nullptr if it is cut off or too long.
		using ReadFunction = std::shared_ptr<const void>(*)(const std::vector<char>& packet);

		struct Receiver
		{
			Handler handler;
			ReadFunction read = nullptr;
		};

		struct OpenedRequest
		{
			Endpoint receiver;
			bool isRemote = false;
			GameTime deadline = 0;
			std::function<void(const void* answer)> completed;
			ReadFunction readAnswer = nullptr;
		};

		struct Subscriber
		{
			Endpoint receiver;
			std::shared_ptr<const Handler> handler;
			ReadFunction read = nullptr;
		};

	private:
		/// Makes a message ready to be delivered later.
		/// @returns nullptr if it could not be read back.
		template<BusMessage T>
		[[nodiscard]] std::shared_ptr<const T> Pack(T message) const
		{
			if (!m_writesPackets)
			{
				return std::make_shared<const T>(std::move(message));
			}

			const std::vector<char> packet = WriteMessage(message);
			return std::static_pointer_cast<const T>(ReadMessage<T>(packet));
		}

		/// Writes a message to a packet.
		template<BusMessage T>
		[[nodiscard]] static std::vector<char> WriteMessage(const T& message)
		{
			std::vector<char> packet;
			io::VectorSink sink{ packet };
			io::Writer writer{ sink };
			message.Write(writer);
			return packet;
		}

		/// Reads a message from a packet.
		/// @returns nullptr if it is cut off or too long.
		template<BusMessage T>
		[[nodiscard]] static std::shared_ptr<const void> ReadMessage(const std::vector<char>& packet)
		{
			io::MemorySource source{ packet.data(), packet.data() + packet.size() };
			io::Reader reader{ source };
			auto message = std::make_shared<T>();
			if (!message->Read(reader) || source.getRest() != 0)
			{
				ReportUnreadable(T::Id, packet.size(), source.getRest());
				return nullptr;
			}

			return message;
		}

		void AddHandler(Endpoint receiver, MessageId id, Handler handler, ReadFunction read);
		void AddSubscriber(Endpoint receiver, MessageId id, Handler handler, ReadFunction read);

		/// Whether an endpoint is in this process. A worker is if it takes messages here.
		[[nodiscard]] bool IsLocal(const Endpoint receiver) const
		{
			return receiver.IsWorker() ? receiver.GetWorker() == m_worker || m_localWorkers.contains(receiver) : m_hasServices;
		}

		/// Finds the way to an endpoint in another process.
		/// @returns nullptr if it cannot be reached.
		[[nodiscard]] IBusRoute* FindRoute(Endpoint receiver) const;

		/// Sends a message to another process.
		/// @returns false if the way there is gone. The message is dropped and counted then.
		bool SendRemote(const RemoteMessage& message);

		void LogDropped();

		/// Gets the workers in other processes that subscribed to an event.
		[[nodiscard]] std::vector<WorkerId> GetRemoteSubscribers(MessageId id) const;

		/// Tells the hub that this process wants an event.
		void SendSubscription(MessageId id) const;

		void DeliverRemote(const RemoteMessage& message);
		void DeliverRemoteAnswer(const RemoteMessage& message);
		void DeliverRemoteEvent(const RemoteMessage& message) const;

		/// Ends the open requests to other processes for whose receiver the function returns true.
		void AbandonRequests(const std::function<bool(Endpoint)>& isGone);

		/// Queues work that is skipped if the bus was stopped or destroyed meanwhile.
		void PostWork(std::function<void()> work);

		void Deliver(Endpoint sender, Endpoint receiver, MessageId id, const void* message) const;
		void DeliverRequest(Endpoint sender, Endpoint receiver, MessageId id, const void* message, uint64 requestId);
		void PublishPacked(Endpoint sender, MessageId id, const std::shared_ptr<const void>& event);

		[[nodiscard]] uint64 OpenRequest(Endpoint receiver, bool isRemote, GameTime limit, std::function<void(const void*)> completed, ReadFunction readAnswer);
		void CompleteRequest(uint64 requestId, const void* answer);
		static void ReportUnreadable(MessageId id, size_t size, size_t rest);

	private:
		Post m_post;
		std::function<GameTime()> m_now;
		bool m_writesPackets;

		/// Shared with everything that is queued, which may run after the bus is gone.
		std::shared_ptr<bool> m_isRunning = std::make_shared<bool>(true);

		/// The worker of this process, if it has one.
		std::optional<WorkerId> m_worker;

		/// The workers that have registered for messages here.
		std::set<Endpoint> m_localWorkers;

		/// Whether the services and the REST API are in this process.
		bool m_hasServices = true;
		bool m_areServicesOpen = false;
		IBusRoute* m_hubRoute = nullptr;
		std::map<WorkerId, IBusRoute*> m_workerRoutes;

		/// The events that workers in other processes want.
		std::map<WorkerId, std::set<MessageId>> m_remoteSubscriptions;

		/// How many messages were dropped since the last log line because there is no way to their receiver.
		std::map<Endpoint, uint32> m_dropped;

		std::map<std::pair<Endpoint, MessageId>, Receiver> m_handlers;
		std::map<MessageId, std::vector<Subscriber>> m_subscribers;
		std::map<uint64, OpenedRequest> m_requests;
		uint64 m_nextRequestId = 1;
	};
}
