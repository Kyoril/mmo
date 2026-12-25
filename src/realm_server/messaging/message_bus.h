// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "endpoint.h"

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
#include <utility>
#include <vector>

namespace mmo
{
	/// Numbers of the messages. Every service has a block of 100, which contains what it receives and what
	/// it sends.
	enum class MessageId : uint16
	{
		CharacterEntered = 100,
		CharacterLeft,
		CharacterOnline,
		CharacterOffline,
		FindCharacter,
		CharacterFound,
		DeliverWhisper,
		CharacterReachedWorld,
		CharacterInWorld,
		CharacterLeveled,
		CharacterLevelChanged,
		DeleteCharacter,
		CharacterDeleted,
		OpenSession,
		SessionOpened,
		CloseSession,
		KickAccount,
		KickSession,
		ClaimCharacter,
		CharacterClaimed,
		ReleaseCharacter,
		NotifyMail,
		NameCharacters,
		CharactersNamed,

		EnterChannels = 200,
		JoinChannel,
		LeaveChannel,
		SayInChannel,
		ChannelsEntered,
		ChannelChanged,
		ChannelTexts,

		OpenFriendList = 300,
		FriendListOpened,
		CloseFriendList,
		AddFriend,
		RemoveFriend,
		AskFriendList,
		FriendList,
		FriendResult,
		FriendStatus,
		FriendsKnown,

		GuildChanged = 400,
		InviteToGuild,
		AcceptGuildInvitation,
		DeclineGuildInvitation,
		RemoveFromGuild,
		ChangeGuildRank,
		LeaveGuild,
		DisbandGuild,
		SetGuildMotd,
		SayInGuild,
		CreateGuild,
		AskGuildRoster,
		GuildFound,
		FindGuild,
		GuildMembership,
		GuildWorkers,
		GuildResult,
		GuildInvitation,
		GuildInvitationDeclined,
		GuildEventOccurred,
		GuildText,
		RemovedFromGuild,
		GuildRoster,

		OpenGroup = 500,
		GroupRoster,
		CloseGroup,
		InviteToGroup,
		AcceptGroupInvitation,
		DeclineGroupInvitation,
		RemoveFromGroup,
		LeaveGroup,
		DisbandGroup,
		SetGroupLoot,
		GroupInvitation,
		GroupInvitationDeclined,
		GroupResult,
		GroupDisbanded,
		GroupChanged,

		PlaceCharacter = 600,
		CharacterPlaced,
		CharacterArrived,
		PlacementFailed,
		LeavePlacement,
		LeaveQueue,
		QueueMoved,
		ResetInstances,
		InstancesReset,
		MoveCharacter,
		CancelMove,
		MoveEnded,
		TakeReservedPlace,
		OrderMove,
		MoveOrdered,
		SwitchNow,
		ShardClosing,
		FindShard,
		ShardFound,
		ListShards,
		ShardList,
		ListNodes,
		NodeList,
		CloseShard,
		DrainShard,
		RetireNode,
		KeepNode,
		OrderResult,
		DescribeCluster,
		ClusterDescription,

		AskRealmState = 700,
		RealmStateKnown,
		SetMotd,
		MotdStored,
		ChangeTimeOfDay,
		ScheduleShutdown,
		CancelRealmShutdown,
		ShutdownOrdered,
		SwitchSubsystem,
		SubsystemSwitchedDone,
		MotdChanged,
		TimeOfDayChanged,
		ShutdownAnnounced,
		SubsystemSwitched,
		StopSessions,
		SessionsStopped,

		// Between workers
		FindGuildPositions = 900,
		GuildPositions,
		GroupMemberStats,
		GroupText,
		GroupPing,
		MailArrived,
		AskWhereabouts,
		Whereabouts,
		SummonCharacter,
		FollowCharacter,
		FollowedPlace,
		FollowedLeft
	};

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
		explicit MessageBus(Post post, std::function<GameTime()> now, bool writesPackets);

		~MessageBus() override;

	public:
		/// Registers who takes the orders of type T sent to @p receiver. There can be only one.
		template<BusMessage T>
		void Handle(const Endpoint receiver, std::function<void(Endpoint sender, const T& message)> handler)
		{
			AddHandler(receiver, T::Id, [handler = std::move(handler)](const Endpoint sender, const void* message, uint64)
			{
				handler(sender, *static_cast<const T*>(message));
			});
		}

		/// Registers who answers the requests of type T sent to @p receiver. There can be only one. The answer
		/// may be given during the call or later; only the first one counts.
		template<BusRequest T>
		void Answer(const Endpoint receiver, std::function<void(Endpoint sender, const T& request, std::function<void(typename T::Answer)> answer)> handler)
		{
			AddHandler(receiver, T::Id, [this, isRunning = m_isRunning, handler = std::move(handler)](const Endpoint sender, const void* message, const uint64 requestId)
			{
				handler(sender, *static_cast<const T*>(message), [this, isRunning, requestId](typename T::Answer answer)
				{
					if (!*isRunning)
					{
						return;
					}

					if (const auto passed = Pack(std::move(answer)))
					{
						PostWork([this, requestId, passed]() { CompleteRequest(requestId, passed.get()); });
					}
				});
			});
		}

		/// Registers @p receiver for the events of type T.
		template<BusMessage T>
		void Subscribe(const Endpoint receiver, std::function<void(const T& event)> handler)
		{
			AddSubscriber(receiver, T::Id, [handler = std::move(handler)](Endpoint, const void* message, uint64)
			{
				handler(*static_cast<const T*>(message));
			});
		}

		/// Sends an order.
		template<BusMessage T>
		void Send(const Endpoint sender, const Endpoint receiver, T message)
		{
			if (*m_isRunning)
			{
				if (const auto passed = Pack(std::move(message)))
				{
					PostWork([this, sender, receiver, passed]() { Deliver(sender, receiver, T::Id, passed.get()); });
				}
			}
		}

		/// Tells every subscriber that something happened.
		template<BusMessage T>
		void Publish(const Endpoint sender, T event)
		{
			if (*m_isRunning)
			{
				if (const auto passed = Pack(std::move(event)))
				{
					PublishPacked(sender, T::Id, passed);
				}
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

			const uint64 requestId = OpenRequest(limit, [completed = std::move(completed)](const void* answer)
			{
				completed(answer ? std::optional(*static_cast<const typename T::Answer*>(answer)) : std::nullopt);
			});

			if (const auto passed = Pack(std::move(request)))
			{
				PostWork([this, sender, receiver, requestId, passed]() { DeliverRequest(sender, receiver, T::Id, passed.get(), requestId); });
			}
		}

		/// Ends the requests whose time is up. To be called regularly.
		void Update();

		/// Drops everything that is queued and every open request, without calling anybody. Nothing can be sent
		/// afterwards.
		void Stop();

	private:
		/// @param message The message, whose type belongs to the id the handler was registered for.
		/// @param requestId Identifies the request to answer, 0 for anything else.
		using Handler = std::function<void(Endpoint sender, const void* message, uint64 requestId)>;

		struct OpenedRequest
		{
			GameTime deadline = 0;
			std::function<void(const void* answer)> completed;
		};

		struct Subscriber
		{
			Endpoint receiver;
			std::shared_ptr<const Handler> handler;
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

			std::vector<char> buffer;
			io::VectorSink sink{ buffer };
			io::Writer writer{ sink };
			message.Write(writer);

			io::MemorySource source{ buffer.data(), buffer.data() + buffer.size() };
			io::Reader reader{ source };
			auto copy = std::make_shared<T>();
			if (!copy->Read(reader) || source.getRest() != 0)
			{
				ReportUnreadable(T::Id, buffer.size(), source.getRest());
				return nullptr;
			}

			return copy;
		}

		void AddHandler(Endpoint receiver, MessageId id, Handler handler);
		void AddSubscriber(Endpoint receiver, MessageId id, Handler handler);

		/// Queues work that is skipped if the bus was stopped or destroyed meanwhile.
		void PostWork(std::function<void()> work);

		void Deliver(Endpoint sender, Endpoint receiver, MessageId id, const void* message) const;
		void DeliverRequest(Endpoint sender, Endpoint receiver, MessageId id, const void* message, uint64 requestId);
		void PublishPacked(Endpoint sender, MessageId id, const std::shared_ptr<const void>& event);

		[[nodiscard]] uint64 OpenRequest(GameTime limit, std::function<void(const void*)> completed);
		void CompleteRequest(uint64 requestId, const void* answer);
		static void ReportUnreadable(MessageId id, size_t size, size_t rest);

	private:
		Post m_post;
		std::function<GameTime()> m_now;
		bool m_writesPackets;

		/// Shared with everything that is queued, which may run after the bus is gone.
		std::shared_ptr<bool> m_isRunning = std::make_shared<bool>(true);

		std::map<std::pair<Endpoint, MessageId>, Handler> m_handlers;
		std::map<MessageId, std::vector<Subscriber>> m_subscribers;
		std::map<uint64, OpenedRequest> m_requests;
		uint64 m_nextRequestId = 1;
	};
}
