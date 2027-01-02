// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "connection_meters.h"
#include "enter_node.h"
#include "game_connector.h"

#include "base/big_number.h"

#include "asio/io_service.hpp"
#include "asio/steady_timer.hpp"

#include <chrono>
#include <deque>
#include <memory>
#include <optional>

namespace mmo
{
	namespace game
	{
		/// The connection of a player to the realm, together with the second connection to the world
		/// node the character is on. Game client and test bot share it.
		///
		/// Users send and receive as if there were one connection: the opcode decides where a packet
		/// goes, and packets of both servers end in HandlePlayerPacket. The realm names the route with
		/// EnterNode. See docs/world-shards.md.
		class PlayerConnector : public Connector
		{
		public:
			explicit PlayerConnector(asio::io_service& ioService);
			~PlayerConnector() override;

		public:
			/// Sends a packet to the server its opcode belongs to. Hides the version of the connection.
			/// Packets for the world node are dropped while there is no connection to it.
			template<class F>
			void sendSinglePacket(F generator)
			{
				Buffer buffer;
				io::StringSink sink(buffer);
				OutgoingPacket packet(sink);
				generator(packet);
				SendPlayerPacket(packet.GetId(), buffer);
			}

			/// Whether the client talks to the world node over its own connection.
			[[nodiscard]] bool IsDirect() const { return m_isDirect; }

			/// Whether the connection to the world node is up and both sides have proven themselves.
			[[nodiscard]] bool IsNodeConnected() const;

			/// Starts or stops measuring latency and traffic. It costs a small packet to each server every
			/// other second while the character is in the world, so it is off unless somebody looks.
			void SetMeasuring(bool enabled);

			/// Distance between two pings. Tests shorten it.
			void SetPingInterval(const std::chrono::milliseconds interval) { m_pingInterval = interval; }

			/// Round trip to the realm in milliseconds, nothing if it is not known (yet).
			[[nodiscard]] std::optional<float> GetRealmLatency() const;

			/// Round trip to the world node in milliseconds, through the realm if there is no direct
			/// connection. Nothing if it is not known (yet).
			[[nodiscard]] std::optional<float> GetNodeLatency() const;

			/// Traffic of both connections together, averaged over a few seconds.
			[[nodiscard]] const TrafficMeter& GetTraffic() const { return m_trafficMeter; }

			/// Whether the client waits at a second node its character may go to (see PrepareNode).
			[[nodiscard]] bool IsWaitingNodeConnected() const;

			/// Whether the old node has given the character away and the new one has not shown it yet.
			/// Packets for a world node are dropped meanwhile.
			[[nodiscard]] bool IsSwitchingNode() const { return m_isSwitching; }

			/// Test aid: delays what arrives on one of the two connections, to find code that relies on
			/// an order between them.
			void SetArtificialDelay(std::chrono::milliseconds realmDelay, std::chrono::milliseconds nodeDelay);

			/// While it is on, packets of world nodes wait for ProcessPacedPackets, so the caller can spread
			/// them over several frames. Turning it off lets those that already wait keep their place.
			void SetPacing(const bool enabled) { m_isPacing = enabled; }

			/// Handles waiting packets in the order they came, until the time is up or none is left. At
			/// least one per call.
			void ProcessPacedPackets(std::chrono::microseconds budget);

			/// Length of one step of the internal clock, a second by default. Tests shorten it.
			void SetTickInterval(const std::chrono::milliseconds interval) { m_tickInterval = interval; }

			/// Test aid: cuts the connection to the world node without a word to anybody.
			void CutNodeConnection();

			/// Test aid: the same for the connection to the node the client waits at.
			void CutWaitingNodeConnection();

			/// The port of the world node the client is connected to, 0 without such a connection.
			[[nodiscard]] uint16 GetNodePort() const;

			/// Test aid: connects to this port instead of the one the realm names. 0 turns it off.
			void SetNodePortOverride(const uint16 port) { m_nodePortOverride = port; }

			/// Test aid: the same for the next nodes the client is to wait at.
			void SetWaitingNodePortOverride(const uint16 port) { m_waitingNodePortOverride = port; }

		protected:
			/// Handles a packet of either server.
			virtual PacketParseResult HandlePlayerPacket(IncomingPacket& packet) = 0;

			/// Whether the player's own character is in the world the client knows. Until then packets of
			/// the realm wait, because they may refer to it.
			[[nodiscard]] virtual bool HasOwnCharacter() const = 0;

			/// The character changes from one node to another without leaving the world. HasOwnCharacter
			/// has to be false from now on until the new node has shown it.
			virtual void OnNodeSwitched() { }

			/// Called with the number of bytes sent to the world node.
			virtual void OnNodeDataSent(std::size_t size) { }

			/// To be called once the realm accepted the login.
			void StartPlayerSession(const BigNumber& sessionKey);

			/// To be called first when the realm connection is gone.
			void EndPlayerSession();

			/// To be called with every packet of the realm.
			PacketParseResult ReceiveFromRealm(IncomingPacket& packet);

		private:
			class NodeLink;

			/// A packet that is handled later.
			struct StoredPacket
			{
				Buffer data;

				/// The node it came from, if it came from one.
				std::shared_ptr<NodeLink> link;
				std::chrono::steady_clock::time_point due;

				/// Not a packet, but the end of the connection to the node.
				bool isLoss { false };
			};

			/// Packets of one connection waiting for their artificial delay.
			struct DelayLine
			{
				explicit DelayLine(asio::io_service& ioService) : timer(ioService) { }

				std::chrono::milliseconds delay { 0 };
				std::deque<StoredPacket> packets;
				asio::steady_timer timer;
			};

			void SendPlayerPacket(uint16 opCode, const Buffer& buffer);
			void SendToRealm(const Buffer& buffer);

			PacketParseResult ProcessRealmPacket(IncomingPacket& packet);
			PacketParseResult ProcessNodePacket(IncomingPacket& packet);
			PacketParseResult OnEnterNode(IncomingPacket& packet);
			PacketParseResult OnPrepareNode(IncomingPacket& packet);
			PacketParseResult OnCancelNode(IncomingPacket& packet);

			/// The node the client waits at becomes the one its character is on.
			void SwitchNode();

			/// Connects to a node.
			std::shared_ptr<NodeLink> OpenNodeLink(EnterNodeData data, uint16 portOverride);

			/// Handles what the realm sent while the character was entering.
			PacketParseResult ReleaseHeldPackets();

			/// Whether what a node sends has to wait for ProcessPacedPackets.
			[[nodiscard]] bool IsPacing() const { return m_isPacing || !m_pacedPackets.empty(); }

			/// Handles a packet of a node, or keeps it for later.
			PacketParseResult ReceiveFromNode(IncomingPacket& packet);

			/// Copies a packet nobody has read from yet, header included.
			static Buffer PackPacket(const IncomingPacket& packet);

			PacketParseResult Replay(const StoredPacket& stored, PacketParseResult (PlayerConnector::*process)(IncomingPacket&));

			void Delay(DelayLine& line, const IncomingPacket& packet, std::shared_ptr<NodeLink> link, PacketParseResult (PlayerConnector::*process)(IncomingPacket&));
			void Append(DelayLine& line, StoredPacket stored, PacketParseResult (PlayerConnector::*process)(IncomingPacket&));
			void ScheduleDelayed(DelayLine& line, PacketParseResult (PlayerConnector::*process)(IncomingPacket&));
			void DrainDelayed(DelayLine& line, bool all, PacketParseResult (PlayerConnector::*process)(IncomingPacket&));

			/// Called by the link when the connection to the node is gone.
			void OnNodeLost(const std::shared_ptr<NodeLink>& link);

			/// The same, after everything the node had sent before. Waits behind paced packets.
			void ReceiveNodeLoss(const std::shared_ptr<NodeLink>& link);

			/// The same, when it is its turn.
			void HandleNodeLoss(const NodeLink& link);

			/// Closes the connections to the character's node and to the one the client waits at.
			void CloseNodeLinks();
			void CloseWaitingNode();

			void ScheduleTick();

			void ScheduleMeasuring();
			void OnMeasure();
			void ResetMeters();

			/// Reads the answer to a ping.
			PacketParseResult OnPong(IncomingPacket& packet);
			void OnTick();

		private:
			asio::io_service& m_playerIoService;
			BigNumber m_ticketSessionKey;
			std::shared_ptr<NodeLink> m_node;

			/// The node the character may go to soon.
			std::shared_ptr<NodeLink> m_waitingNode;

			/// Where the packet comes from that is being handled by ProcessNodePacket.
			std::shared_ptr<NodeLink> m_packetLink;

			bool m_isSwitching { false };
			bool m_isDirect { false };
			uint16 m_nodePortOverride { 0 };
			uint16 m_waitingNodePortOverride { 0 };

			/// Packets of the realm wait until the own character has appeared.
			bool m_isHolding { false };
			std::deque<StoredPacket> m_heldPackets;

			bool m_isPacing { false };
			std::deque<StoredPacket> m_pacedPackets;

			DelayLine m_realmDelay;
			DelayLine m_nodeDelay;

			asio::steady_timer m_tickTimer;
			std::chrono::milliseconds m_tickInterval { 1000 };
			bool m_isSessionActive { false };
			uint32 m_ticks { 0 };

			/// Ticks left for the servers to say how it goes on after the node connection ended. 0 if
			/// nobody waits. Counted in ticks, so a client busy loading a map does not give up early.
			uint32 m_reactionTicksLeft { 0 };

			bool m_isMeasuring { false };
			asio::steady_timer m_measureTimer;
			std::chrono::milliseconds m_pingInterval { 2000 };
			std::chrono::steady_clock::time_point m_lastMeasure;
			uint32 m_pingSequence { 0 };
			LatencyMeter m_realmLatency;
			LatencyMeter m_nodeLatency;
			std::shared_ptr<TrafficCounter> m_trafficCounter;
			TrafficMeter m_trafficMeter;
		};
	}
}
