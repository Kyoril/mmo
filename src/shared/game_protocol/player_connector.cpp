// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "player_connector.h"
#include "client_opcodes.h"
#include "node_ticket.h"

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

			[[nodiscard]] bool IsReady() const { return m_isReady; }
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

				if (m_owner->m_nodeDelay.delay.count() > 0)
				{
					m_owner->Delay(m_owner->m_nodeDelay, packet, &PlayerConnector::ProcessNodePacket);
					return PacketParseResult::Pass;
				}
				return m_owner->ProcessNodePacket(packet);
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
					owner->OnNodeLost(*this);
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
		{
		}

		PlayerConnector::~PlayerConnector()
		{
			if (m_node)
			{
				m_node->Close();
			}
		}

		bool PlayerConnector::IsNodeConnected() const
		{
			return m_node && m_node->IsReady();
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

		void PlayerConnector::StartPlayerSession(const BigNumber& sessionKey)
		{
			m_ticketSessionKey = sessionKey;
			m_isSessionActive = true;
			m_ticks = 0;
			ScheduleTick();
		}

		void PlayerConnector::EndPlayerSession()
		{
			// The realm may have said why right before it closed the connection.
			DrainDelayed(m_realmDelay, true, &PlayerConnector::ProcessRealmPacket);

			CloseNodeLink();
			m_isDirect = false;
			m_isHolding = false;
			m_heldPackets.clear();
			m_reactionTicksLeft = 0;
			m_isSessionActive = false;
			m_tickTimer.cancel();
		}

		void PlayerConnector::SendPlayerPacket(const uint16 opCode, const Buffer& buffer)
		{
			if (!m_isDirect || !IsNodeOpcode(opCode))
			{
				SendToRealm(buffer);
			}
			else if (IsNodeConnected())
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
			if (m_isSessionActive && m_realmDelay.delay.count() > 0)
			{
				Delay(m_realmDelay, packet, &PlayerConnector::ProcessRealmPacket);
				return PacketParseResult::Pass;
			}
			return ProcessRealmPacket(packet);
		}

		PacketParseResult PlayerConnector::ProcessRealmPacket(IncomingPacket& packet)
		{
			switch (packet.GetId())
			{
			case realm_client_packet::EnterNode:
				return OnEnterNode(packet);

			case realm_client_packet::EnterWorldFailed:
			case realm_client_packet::LogoutResponse:
				// The character is out of the world, and what waited for it is of no use any more.
				CloseNodeLink();
				m_isDirect = false;
				m_isHolding = false;
				m_heldPackets.clear();
				m_reactionTicksLeft = 0;
				return HandlePlayerPacket(packet);

			case realm_client_packet::NewWorld:
			case realm_client_packet::KickReason:
				// The node's last packets may still be under way. They concern a world that is gone.
				CloseNodeLink();
				m_reactionTicksLeft = 0;
				return HandlePlayerPacket(packet);

			default:
				break;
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

			CloseNodeLink();
			m_reactionTicksLeft = 0;
			m_isDirect = data.isDirect;
			if (!data.isDirect)
			{
				// Everything comes over this connection, in the order the realm sent it.
				return ReleaseHeldPackets();
			}

			if (m_nodePortOverride != 0)
			{
				data.port = m_nodePortOverride;
			}

			m_isHolding = true;
			const NodeKey ticketKey = DeriveTicketKey(m_ticketSessionKey, data.ticketId, data.characterId);
			m_node = std::make_shared<NodeLink>(*this, std::move(data), ticketKey);
			m_node->Connect(m_playerIoService);
			return PacketParseResult::Pass;
		}

		PacketParseResult PlayerConnector::ProcessNodePacket(IncomingPacket& packet)
		{
			if (packet.GetId() == realm_client_packet::NodeFarewell)
			{
				if (m_node)
				{
					m_node->SetFarewell();
				}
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

		void PlayerConnector::OnNodeLost(const NodeLink& link)
		{
			if (m_node.get() != &link)
			{
				return;
			}

			// Its last packets may still wait for their artificial delay, the farewell among them.
			DrainDelayed(m_nodeDelay, true, &PlayerConnector::ProcessNodePacket);
			if (m_node.get() != &link)
			{
				return;
			}

			m_node.reset();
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

		void PlayerConnector::CloseNodeLink()
		{
			m_nodeDelay.packets.clear();
			if (const std::shared_ptr<NodeLink> node = std::exchange(m_node, nullptr))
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
			}

			ScheduleTick();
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

		void PlayerConnector::Delay(DelayLine& line, const IncomingPacket& packet, PacketParseResult (PlayerConnector::*process)(IncomingPacket&))
		{
			StoredPacket stored;
			stored.data = PackPacket(packet);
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
