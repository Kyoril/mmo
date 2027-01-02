// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "player_connector.h"
#include "client_opcodes.h"
#include "node_ticket.h"
#include "ping.h"

#include "log/default_log_levels.h"

#include <utility>

namespace mmo
{
	namespace game
	{
		namespace
		{
			/// Both in ticks, which are seconds outside of tests.
			constexpr uint32 KeepAliveTicks = 30;
			constexpr uint32 ReactionTicks = 10;

			/// How often the meters are looked after, and from which gap on the client counts as having stood
			/// still: what arrived meanwhile was not read at once, so it cannot be measured.
			constexpr std::chrono::milliseconds MeasureInterval { 100 };
			constexpr std::chrono::milliseconds StallTime { 500 };
		}

		/// The connection to one world node for one ticket. A new ticket always gets a new link, so
		/// nothing that is still under way on an old one can be mistaken for the current one.
		class PlayerConnector::NodeLink final
			: public IConnectorListener
			, public std::enable_shared_from_this<NodeLink>
		{
		public:
			explicit NodeLink(PlayerConnector& owner, EnterNodeData data, const NodeKey& ticketKey)
				: m_owner(&owner)
				, m_data(std::move(data))
				, m_ticketKey(ticketKey)
				, m_connection(std::make_shared<Connector>(std::make_unique<asio::ip::tcp::socket>(owner.m_playerIoService), nullptr))
			{
				m_connection->SetTrafficCounter(owner.m_trafficCounter);
			}

			void Connect(asio::io_service& ioService)
			{
				m_connection->connect(m_data.address, m_data.port, *this, ioService);
			}

			/// Ends the connection. The owner hears nothing about it any more.
			void Close()
			{
				m_owner = nullptr;
				m_isReady = false;
				m_connection->resetListener();
				m_connection->Abort();
			}

			/// Closes the socket as if the network had failed.
			void Cut() const
			{
				m_connection->Abort();
			}

			void Send(const Buffer& buffer) const
			{
				m_connection->sendSinglePacket([&buffer](OutgoingPacket& packet)
				{
					packet.Sink().Write(buffer.data(), buffer.size());
				});
			}

			void SendKeepAlive() const
			{
				m_connection->sendSinglePacket([](OutgoingPacket& packet)
				{
					packet.Start(client_realm_packet::KeepAlive);
					packet.Finish();
				});
			}

			void SendPing(const uint32 sequence) const
			{
				m_connection->sendSinglePacket([sequence](OutgoingPacket& packet)
				{
					WritePing(packet, client_realm_packet::Ping, sequence);
				});
			}

			[[nodiscard]] bool IsReady() const { return m_isReady; }
			[[nodiscard]] uint16 GetPort() const { return m_data.port; }
			[[nodiscard]] bool HasSaidFarewell() const { return m_hasSaidFarewell; }
			void SetFarewell() { m_hasSaidFarewell = true; }
			[[nodiscard]] uint64 GetTicketId() const { return m_data.ticketId; }

		public:
			bool connectionEstablished(const bool success) override
			{
				if (!success)
				{
					WLOG("Could not connect to the world node at " << m_data.address << ":" << m_data.port);
					Lost();
				}
				return success;
			}

			void connectionLost() override
			{
				Lost();
			}

			void connectionMalformedPacket() override
			{
				ELOG("The connection to the world node ended because of a packet that could not be handled");
				Lost();
			}

			void connectionDataSent(const std::size_t size) override
			{
				if (m_owner)
				{
					m_owner->OnNodeDataSent(size);
				}
			}

			PacketParseResult connectionPacketReceived(IncomingPacket& packet) override
			{
				// Handling the packet may end this link.
				const std::shared_ptr<NodeLink> strongThis = shared_from_this();
				if (!m_owner)
				{
					return PacketParseResult::Pass;
				}

				if (!m_isReady)
				{
					return OnHandshakePacket(packet);
				}

				if (m_owner->m_nodeDelay.delay.count() > 0 || !m_owner->m_nodeDelay.packets.empty())
				{
					m_owner->Delay(m_owner->m_nodeDelay, packet, strongThis, &PlayerConnector::ReceiveFromNode);
					return PacketParseResult::Pass;
				}
				m_owner->m_packetLink = strongThis;
				return m_owner->ReceiveFromNode(packet);
			}

		private:
			PacketParseResult OnHandshakePacket(IncomingPacket& packet)
			{
				if (packet.GetId() == realm_client_packet::NodeChallenge && !m_hasProven)
				{
					if (!(packet >> io::read_range(m_nodeNonce)) || !GenerateNonce(m_clientNonce))
					{
						return PacketParseResult::Disconnect;
					}

					m_hasProven = true;
					const NodeKey proof = ComputeClientProof(m_ticketKey, m_nodeNonce, m_clientNonce);
					m_connection->sendSinglePacket([this, &proof](OutgoingPacket& outPacket)
					{
						outPacket.Start(client_realm_packet::NodeProof);
						outPacket
							<< io::write<uint64>(m_data.ticketId)
							<< io::write_range(m_clientNonce)
							<< io::write_range(proof);
						outPacket.Finish();
					});
					return PacketParseResult::Pass;
				}

				if (packet.GetId() == realm_client_packet::NodeProof && m_hasProven)
				{
					NodeKey proof;
					if (!(packet >> io::read_range(proof)) ||
						!ConstantTimeEquals(proof, ComputeNodeProof(m_ticketKey, m_nodeNonce, m_clientNonce)))
					{
						ELOG("The world node could not prove its identity");
						return PacketParseResult::Disconnect;
					}

					NodeKey cipherKey = DeriveCipherKey(m_ticketKey, m_nodeNonce, m_clientNonce);
					m_connection->GetCrypt().SetKey(cipherKey.data(), cipherKey.size());
					m_connection->GetCrypt().Init();
					m_isReady = true;
					return PacketParseResult::Pass;
				}

				ELOG("Unexpected packet " << packet.GetId() << " during the handshake with the world node");
				return PacketParseResult::Disconnect;
			}

			void Lost()
			{
				const std::shared_ptr<NodeLink> strongThis = shared_from_this();
				m_isReady = false;
				if (PlayerConnector* const owner = std::exchange(m_owner, nullptr))
				{
					owner->OnNodeLost(strongThis);
				}
			}

		private:
			PlayerConnector* m_owner;
			EnterNodeData m_data;
			NodeKey m_ticketKey;
			NodeNonce m_nodeNonce{};
			NodeNonce m_clientNonce{};
			std::shared_ptr<Connector> m_connection;
			bool m_hasProven { false };
			bool m_isReady { false };
			bool m_hasSaidFarewell { false };
		};

		PlayerConnector::PlayerConnector(asio::io_service& ioService)
			: Connector(std::make_unique<asio::ip::tcp::socket>(ioService), nullptr)
			, m_playerIoService(ioService)
			, m_realmDelay(ioService)
			, m_nodeDelay(ioService)
			, m_tickTimer(ioService)
			, m_measureTimer(ioService)
			, m_trafficCounter(std::make_shared<TrafficCounter>())
		{
			SetTrafficCounter(m_trafficCounter);
		}

		PlayerConnector::~PlayerConnector()
		{
			if (m_node)
			{
				m_node->Close();
			}
			if (m_waitingNode)
			{
				m_waitingNode->Close();
			}
		}

		uint16 PlayerConnector::GetNodePort() const
		{
			return IsNodeConnected() ? m_node->GetPort() : 0;
		}

		bool PlayerConnector::IsNodeConnected() const
		{
			return m_node && m_node->IsReady();
		}

		bool PlayerConnector::IsWaitingNodeConnected() const
		{
			return m_waitingNode && m_waitingNode->IsReady();
		}

		void PlayerConnector::SetArtificialDelay(const std::chrono::milliseconds realmDelay, const std::chrono::milliseconds nodeDelay)
		{
			m_realmDelay.delay = realmDelay;
			m_nodeDelay.delay = nodeDelay;
		}

		void PlayerConnector::CutNodeConnection()
		{
			if (m_node)
			{
				m_node->Cut();
			}
		}

		void PlayerConnector::CutWaitingNodeConnection()
		{
			if (m_waitingNode)
			{
				m_waitingNode->Cut();
			}
		}

		void PlayerConnector::StartPlayerSession(const BigNumber& sessionKey)
		{
			m_ticketSessionKey = sessionKey;
			m_isSessionActive = true;
			m_ticks = 0;
			ScheduleTick();

			ResetMeters();
			if (m_isMeasuring)
			{
				ScheduleMeasuring();
			}
		}

		void PlayerConnector::EndPlayerSession()
		{
			// The realm may have said why right before it closed the connection.
			DrainDelayed(m_realmDelay, true, &PlayerConnector::ProcessRealmPacket);

			CloseNodeLinks();
			m_isDirect = false;
			m_isHolding = false;
			m_isSwitching = false;
			m_heldPackets.clear();
			m_reactionTicksLeft = 0;
			m_isSessionActive = false;
			m_tickTimer.cancel();
			m_measureTimer.cancel();
			ResetMeters();
		}

		void PlayerConnector::SendPlayerPacket(const uint16 opCode, const Buffer& buffer)
		{
			if (!m_isDirect || !IsNodeOpcode(opCode))
			{
				SendToRealm(buffer);
			}
			else if (IsNodeConnected() && (!m_isSwitching || HasOwnCharacter()))
			{
				m_node->Send(buffer);
			}
		}

		void PlayerConnector::SendToRealm(const Buffer& buffer)
		{
			Connector::sendSinglePacket([&buffer](OutgoingPacket& packet)
			{
				packet.Sink().Write(buffer.data(), buffer.size());
			});
		}

		PacketParseResult PlayerConnector::ReceiveFromRealm(IncomingPacket& packet)
		{
			// The login itself is not delayed: it switches the cipher on between two packets.
			if (m_isSessionActive && (m_realmDelay.delay.count() > 0 || !m_realmDelay.packets.empty()))
			{
				Delay(m_realmDelay, packet, nullptr, &PlayerConnector::ProcessRealmPacket);
				return PacketParseResult::Pass;
			}
			return ProcessRealmPacket(packet);
		}

		PacketParseResult PlayerConnector::ProcessRealmPacket(IncomingPacket& packet)
		{
			switch (packet.GetId())
			{
			case realm_client_packet::Pong:
				return OnPong(packet);

			case realm_client_packet::EnterNode:
				return OnEnterNode(packet);

			case realm_client_packet::PrepareNode:
				return OnPrepareNode(packet);

			case realm_client_packet::CancelNode:
				return OnCancelNode(packet);

			case realm_client_packet::EnterWorldFailed:
			case realm_client_packet::LogoutResponse:
				// The character is out of the world, and what waited for it is of no use any more.
				CloseNodeLinks();
				m_isDirect = false;
				m_isHolding = false;
				m_isSwitching = false;
				m_heldPackets.clear();
				m_reactionTicksLeft = 0;
				return HandlePlayerPacket(packet);

			case realm_client_packet::NewWorld:
			case realm_client_packet::KickReason:
				// The node's last packets may still be under way. They concern a world that is gone.
				CloseNodeLinks();
				m_isSwitching = false;
				m_reactionTicksLeft = 0;
				return HandlePlayerPacket(packet);

			default:
				break;
			}

			if (m_isSwitching && packet.GetId() == realm_client_packet::TransferPending)
			{
				// The new node did not take the character. It goes on with an ordinary change of the map.
				return HandlePlayerPacket(packet);
			}

			if (m_isHolding)
			{
				StoredPacket stored;
				stored.data = PackPacket(packet);
				m_heldPackets.push_back(std::move(stored));
				return PacketParseResult::Pass;
			}
			return HandlePlayerPacket(packet);
		}

		PacketParseResult PlayerConnector::OnEnterNode(IncomingPacket& packet)
		{
			EnterNodeData data;
			if (!(packet >> data))
			{
				ELOG("Failed to read EnterNode packet");
				return PacketParseResult::Disconnect;
			}

			CloseNodeLinks();
			m_reactionTicksLeft = 0;
			m_isDirect = data.isDirect;
			if (!data.isDirect)
			{
				// Everything comes over this connection, in the order the realm sent it.
				return ReleaseHeldPackets();
			}

			m_isHolding = true;
			m_node = OpenNodeLink(std::move(data), m_nodePortOverride);
			return PacketParseResult::Pass;
		}

		PacketParseResult PlayerConnector::OnPrepareNode(IncomingPacket& packet)
		{
			EnterNodeData data;
			if (!(packet >> data) || !data.isDirect)
			{
				ELOG("Failed to read PrepareNode packet");
				return PacketParseResult::Disconnect;
			}

			CloseWaitingNode();
			m_waitingNode = OpenNodeLink(std::move(data), m_waitingNodePortOverride);
			return PacketParseResult::Pass;
		}

		PacketParseResult PlayerConnector::OnCancelNode(IncomingPacket& packet)
		{
			uint64 ticketId = 0;
			if (!(packet >> io::read<uint64>(ticketId)))
			{
				ELOG("Failed to read CancelNode packet");
				return PacketParseResult::Disconnect;
			}

			if (m_waitingNode && m_waitingNode->GetTicketId() == ticketId)
			{
				CloseWaitingNode();
			}
			return PacketParseResult::Pass;
		}

		std::shared_ptr<PlayerConnector::NodeLink> PlayerConnector::OpenNodeLink(EnterNodeData data, const uint16 portOverride)
		{
			if (portOverride != 0)
			{
				data.port = portOverride;
			}

			const NodeKey ticketKey = DeriveTicketKey(m_ticketSessionKey, data.ticketId, data.characterId);
			auto link = std::make_shared<NodeLink>(*this, std::move(data), ticketKey);
			link->Connect(m_playerIoService);
			return link;
		}

		void PlayerConnector::SwitchNode()
		{
			if (m_node)
			{
				m_node->Close();
			}

			m_node = std::exchange(m_waitingNode, nullptr);
			m_nodeLatency.Reset();
			m_isSwitching = true;
			m_isHolding = true;
			m_reactionTicksLeft = m_node ? 0 : ReactionTicks;
			OnNodeSwitched();
		}

		PacketParseResult PlayerConnector::ReceiveFromNode(IncomingPacket& packet)
		{
			if (packet.GetId() == realm_client_packet::Pong)
			{
				// Before the pacing, which is not the fault of the server.
				m_packetLink.reset();
				return OnPong(packet);
			}

			if (!IsPacing())
			{
				return ProcessNodePacket(packet);
			}

			StoredPacket stored;
			stored.data = PackPacket(packet);
			stored.link = std::exchange(m_packetLink, nullptr);
			m_pacedPackets.push_back(std::move(stored));
			return PacketParseResult::Pass;
		}

		void PlayerConnector::ProcessPacedPackets(const std::chrono::microseconds budget)
		{
			const auto end = std::chrono::steady_clock::now() + budget;
			while (!m_pacedPackets.empty())
			{
				const StoredPacket stored = std::move(m_pacedPackets.front());
				m_pacedPackets.pop_front();
				if (stored.isLoss)
				{
					HandleNodeLoss(*stored.link);
				}
				else
				{
					m_packetLink = stored.link;
					if (Replay(stored, &PlayerConnector::ProcessNodePacket) == PacketParseResult::Disconnect)
					{
						m_pacedPackets.clear();
						CutNodeConnection();
						return;
					}
				}

				if (std::chrono::steady_clock::now() >= end)
				{
					return;
				}
			}
		}

		PacketParseResult PlayerConnector::ProcessNodePacket(IncomingPacket& packet)
		{
			const std::shared_ptr<NodeLink> link = std::exchange(m_packetLink, nullptr);
			const bool isFarewell = packet.GetId() == realm_client_packet::NodeFarewell;
			if (link == m_waitingNode && link && !isFarewell)
			{
				// Only the node that has the character sends anything, so the old one has given it away.
				// Its SwitchNode is still under way, or lost.
				SwitchNode();
			}
			if (!link || link != m_node)
			{
				return PacketParseResult::Pass;
			}

			if (isFarewell)
			{
				m_node->SetFarewell();
				return PacketParseResult::Pass;
			}

			if (packet.GetId() == realm_client_packet::SwitchNode)
			{
				uint64 ticketId = 0;
				if (!(packet >> io::read<uint64>(ticketId)))
				{
					ELOG("Failed to read SwitchNode packet");
					return PacketParseResult::Disconnect;
				}

				if (m_waitingNode && m_waitingNode->GetTicketId() != ticketId)
				{
					CloseWaitingNode();
				}
				SwitchNode();
				return PacketParseResult::Pass;
			}

			const PacketParseResult result = HandlePlayerPacket(packet);
			if (result == PacketParseResult::Pass && m_isHolding && m_node && HasOwnCharacter())
			{
				return ReleaseHeldPackets();
			}
			return result;
		}

		PacketParseResult PlayerConnector::ReleaseHeldPackets()
		{
			m_isHolding = false;
			m_isSwitching = false;
			std::deque<StoredPacket> packets = std::exchange(m_heldPackets, {});
			for (const StoredPacket& stored : packets)
			{
				if (Replay(stored, &PlayerConnector::HandlePlayerPacket) == PacketParseResult::Disconnect)
				{
					return PacketParseResult::Disconnect;
				}
			}
			return PacketParseResult::Pass;
		}

		void PlayerConnector::OnNodeLost(const std::shared_ptr<NodeLink>& link)
		{
			if (m_nodeDelay.packets.empty())
			{
				ReceiveNodeLoss(link);
				return;
			}

			// Its last packets still wait for their artificial delay, the farewell perhaps among them.
			StoredPacket stored;
			stored.link = link;
			stored.isLoss = true;
			Append(m_nodeDelay, std::move(stored), &PlayerConnector::ReceiveFromNode);
		}

		void PlayerConnector::ReceiveNodeLoss(const std::shared_ptr<NodeLink>& link)
		{
			if (!IsPacing())
			{
				HandleNodeLoss(*link);
				return;
			}

			StoredPacket stored;
			stored.link = link;
			stored.isLoss = true;
			m_pacedPackets.push_back(std::move(stored));
		}

		void PlayerConnector::HandleNodeLoss(const NodeLink& link)
		{
			if (m_waitingNode.get() == &link)
			{
				// The character is not there. That node tells the realm.
				m_waitingNode.reset();
				return;
			}
			if (m_node.get() != &link)
			{
				return;
			}

			m_node.reset();
			m_nodeLatency.Reset();
			m_reactionTicksLeft = ReactionTicks;
			if (link.HasSaidFarewell())
			{
				return;
			}

			WLOG("Lost the connection to the world node");
			Connector::sendSinglePacket([&link](OutgoingPacket& packet)
			{
				packet.Start(client_realm_packet::NodeConnectionLost);
				packet << io::write<uint64>(link.GetTicketId());
				packet.Finish();
			});
		}

		void PlayerConnector::CloseNodeLinks()
		{
			m_nodeDelay.packets.clear();
			m_pacedPackets.clear();
			m_nodeLatency.Reset();
			if (const std::shared_ptr<NodeLink> node = std::exchange(m_node, nullptr))
			{
				node->Close();
			}
			CloseWaitingNode();
		}

		void PlayerConnector::CloseWaitingNode()
		{
			if (const std::shared_ptr<NodeLink> node = std::exchange(m_waitingNode, nullptr))
			{
				node->Close();
			}
		}

		void PlayerConnector::ScheduleTick()
		{
			m_tickTimer.expires_after(m_tickInterval);
			m_tickTimer.async_wait([weakThis = weak_from_this()](const asio::error_code& error)
			{
				const auto strongThis = std::static_pointer_cast<PlayerConnector>(weakThis.lock());
				if (!error && strongThis && strongThis->m_isSessionActive)
				{
					strongThis->OnTick();
				}
			});
		}

		void PlayerConnector::OnTick()
		{
			if (m_reactionTicksLeft > 0 && --m_reactionTicksLeft == 0)
			{
				ELOG("Neither server reacted after the connection to the world node ended, giving up");
				Abort();
				return;
			}

			if (++m_ticks % KeepAliveTicks == 0)
			{
				Connector::sendSinglePacket([](OutgoingPacket& packet)
				{
					packet.Start(client_realm_packet::KeepAlive);
					packet.Finish();
				});
				if (IsNodeConnected())
				{
					m_node->SendKeepAlive();
				}
				if (IsWaitingNodeConnected())
				{
					m_waitingNode->SendKeepAlive();
				}
			}

			ScheduleTick();
		}

		void PlayerConnector::SetMeasuring(const bool enabled)
		{
			if (m_isMeasuring == enabled)
			{
				return;
			}

			m_isMeasuring = enabled;
			m_measureTimer.cancel();
			ResetMeters();
			if (enabled && m_isSessionActive)
			{
				ScheduleMeasuring();
			}
		}

		std::optional<float> PlayerConnector::GetRealmLatency() const
		{
			return m_realmLatency.GetLatency(std::chrono::steady_clock::now());
		}

		std::optional<float> PlayerConnector::GetNodeLatency() const
		{
			return m_nodeLatency.GetLatency(std::chrono::steady_clock::now());
		}

		void PlayerConnector::ResetMeters()
		{
			m_realmLatency.Reset();
			m_nodeLatency.Reset();
			m_trafficMeter.Reset();
			m_lastMeasure = std::chrono::steady_clock::now();
		}

		void PlayerConnector::ScheduleMeasuring()
		{
			m_measureTimer.expires_after(MeasureInterval);
			m_measureTimer.async_wait([weakThis = weak_from_this()](const asio::error_code& error)
			{
				const auto strongThis = std::static_pointer_cast<PlayerConnector>(weakThis.lock());
				if (!error && strongThis && strongThis->m_isSessionActive && strongThis->m_isMeasuring)
				{
					strongThis->OnMeasure();
				}
			});
		}

		void PlayerConnector::OnMeasure()
		{
			const auto now = std::chrono::steady_clock::now();
			if (now - m_lastMeasure > StallTime)
			{
				m_realmLatency.OnStall(now);
				m_nodeLatency.OnStall(now);
			}
			m_lastMeasure = now;
			m_trafficMeter.Update(*m_trafficCounter, now);

			if (HasOwnCharacter())
			{
				if (m_realmLatency.IsPingDue(now, m_pingInterval))
				{
					const uint32 sequence = ++m_pingSequence;
					m_realmLatency.OnPing(sequence, now);
					Connector::sendSinglePacket([sequence](OutgoingPacket& packet)
					{
						WritePing(packet, client_realm_packet::Ping, sequence);
					});
				}

				if ((!m_isDirect || IsNodeConnected()) && m_nodeLatency.IsPingDue(now, m_pingInterval))
				{
					const uint32 sequence = ++m_pingSequence;
					m_nodeLatency.OnPing(sequence, now);
					if (m_isDirect)
					{
						m_node->SendPing(sequence);
					}
					else
					{
						Connector::sendSinglePacket([sequence](OutgoingPacket& packet)
						{
							WritePing(packet, client_realm_packet::PingNode, sequence);
						});
					}
				}
			}

			ScheduleMeasuring();
		}

		PacketParseResult PlayerConnector::OnPong(IncomingPacket& packet)
		{
			uint32 sequence = 0;
			if (!(packet >> io::read<uint32>(sequence)))
			{
				ELOG("Failed to read Pong packet");
				return PacketParseResult::Disconnect;
			}

			const auto now = std::chrono::steady_clock::now();
			if (now - m_lastMeasure > StallTime)
			{
				m_realmLatency.OnStall(now);
				m_nodeLatency.OnStall(now);
			}

			// The sequence tells the two servers apart, no number is used twice.
			m_realmLatency.OnPong(sequence, now);
			m_nodeLatency.OnPong(sequence, now);
			return PacketParseResult::Pass;
		}

		Buffer PlayerConnector::PackPacket(const IncomingPacket& packet)
		{
			const uint16 id = packet.GetId();
			const uint32 size = packet.GetSize();

			Buffer data;
			io::StringSink sink(data);
			io::Writer writer(sink);
			writer << io::write<uint16>(id) << io::write<uint32>(size);
			data.append(static_cast<const io::MemorySource*>(packet.getSource())->getPosition(), size);
			return data;
		}

		PacketParseResult PlayerConnector::Replay(const StoredPacket& stored, PacketParseResult (PlayerConnector::*process)(IncomingPacket&))
		{
			io::MemorySource source(stored.data.data(), stored.data.data() + stored.data.size());
			IncomingPacket packet;
			if (IncomingPacket::Start(packet, source) != receive_state::Complete)
			{
				return PacketParseResult::Disconnect;
			}
			return (this->*process)(packet);
		}

		void PlayerConnector::Delay(DelayLine& line, const IncomingPacket& packet, std::shared_ptr<NodeLink> link, PacketParseResult (PlayerConnector::*process)(IncomingPacket&))
		{
			StoredPacket stored;
			stored.data = PackPacket(packet);
			stored.link = std::move(link);
			Append(line, std::move(stored), process);
		}

		void PlayerConnector::Append(DelayLine& line, StoredPacket stored, PacketParseResult (PlayerConnector::*process)(IncomingPacket&))
		{
			stored.due = std::chrono::steady_clock::now() + line.delay;
			line.packets.push_back(std::move(stored));
			if (line.packets.size() == 1)
			{
				ScheduleDelayed(line, process);
			}
		}

		void PlayerConnector::ScheduleDelayed(DelayLine& line, PacketParseResult (PlayerConnector::*process)(IncomingPacket&))
		{
			line.timer.expires_at(line.packets.front().due);
			line.timer.async_wait([weakThis = weak_from_this(), &line, process](const asio::error_code& error)
			{
				const auto strongThis = std::static_pointer_cast<PlayerConnector>(weakThis.lock());
				if (!error && strongThis)
				{
					strongThis->DrainDelayed(line, false, process);
				}
			});
		}

		void PlayerConnector::DrainDelayed(DelayLine& line, const bool all, PacketParseResult (PlayerConnector::*process)(IncomingPacket&))
		{
			while (!line.packets.empty() && (all || line.packets.front().due <= std::chrono::steady_clock::now()))
			{
				const StoredPacket stored = std::move(line.packets.front());
				line.packets.pop_front();
				if (stored.isLoss)
				{
					ReceiveNodeLoss(stored.link);
					continue;
				}

				m_packetLink = stored.link;
				if (Replay(stored, process) == PacketParseResult::Disconnect)
				{
					line.packets.clear();
					if (&line == &m_realmDelay)
					{
						Abort();
					}
					else
					{
						CutNodeConnection();
					}
					return;
				}
			}

			if (!line.packets.empty())
			{
				ScheduleDelayed(line, process);
			}
		}
	}
}
