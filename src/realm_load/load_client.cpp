// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "load_client.h"
#include "load_identity.h"

#include "version.h"

#include "game/character_view.h"
#include "game/chat_type.h"
#include "base/localization.h"
#include "game_protocol/game_connector.h"
#include "game_protocol/game_protocol.h"

#include <charconv>

namespace mmo
{
	namespace
	{
		constexpr const char* WhisperPrefix = "load ";
	}

	/// One connection of a client. A new login gets a new one, so nothing of the old one is left.
	class LoadClient::Link final
		: public game::Connector
		, public game::IConnectorListener
	{
	public:
		explicit Link(asio::io_service& ioService, LoadClient& client)
			: game::Connector(std::make_unique<asio::ip::tcp::socket>(ioService), nullptr)
			, m_client(&client)
		{
		}

	public:
		/// The client no longer wants to hear from this connection.
		void Abandon()
		{
			m_client = nullptr;
			close();
		}

		bool connectionEstablished(const bool success) override
		{
			if (!m_client)
			{
				return true;
			}
			if (!success)
			{
				End("could not connect");
				return true;
			}

			m_client->m_state = State::Authenticating;
			return true;
		}

		void connectionLost() override
		{
			End("the realm closed the connection");
		}

		void connectionMalformedPacket() override
		{
			End("received a malformed packet");
		}

		PacketParseResult connectionPacketReceived(game::IncomingPacket& packet) override
		{
			if (!m_client)
			{
				return PacketParseResult::Pass;
			}

			++m_client->m_packetsReceived;
			switch (packet.GetId())
			{
			case game::realm_client_packet::AuthChallenge: return OnAuthChallenge(packet);
			case game::realm_client_packet::AuthSessionResponse: return OnAuthSessionResponse(packet);
			case game::realm_client_packet::CharEnum: return OnCharacterList(packet);
			case game::realm_client_packet::CharCreateResponse: return OnCharacterCreated(packet);
			case game::realm_client_packet::LoginVerifyWorld: return OnWorldVerified();
			case game::realm_client_packet::EnterWorldFailed: return OnEnterWorldFailed(packet);
			case game::realm_client_packet::TransferPending: return OnTransferPending();
			case game::realm_client_packet::NewWorld: return OnNewWorld();
			case game::realm_client_packet::SubsystemStatus: return OnSubsystemStatus();
			case game::realm_client_packet::ChatMessage: return OnChatMessage(packet);
			case game::realm_client_packet::ChannelList: return OnChannelList(packet);
			case game::realm_client_packet::GroupInvite: return OnGroupInvite();
			case game::realm_client_packet::KickReason: return OnKickReason(packet);
			default: return PacketParseResult::Pass;
			}
		}

	private:
		void End(const String& reason)
		{
			if (LoadClient* const client = std::exchange(m_client, nullptr))
			{
				client->OnEnded(m_kickReason.empty() ? reason : m_kickReason);
			}
		}

		void SendEmpty(const uint16 opCode)
		{
			sendSinglePacket([opCode](game::OutgoingPacket& packet)
				{
					packet.Start(opCode);
					packet.Finish();
				});
		}

		PacketParseResult OnAuthChallenge(game::IncomingPacket& packet)
		{
			uint32 serverSeed = 0;
			if (!(packet >> io::read<uint32>(serverSeed)))
			{
				return PacketParseResult::Disconnect;
			}

			const uint32 clientSeed = m_client->m_index;
			const String account = load_identity::GetAccountName(m_client->m_index);
			HashGeneratorSha1 generator;
			generator.update(account.data(), account.size());
			generator.update(reinterpret_cast<const char*>(&clientSeed), sizeof(clientSeed));
			generator.update(reinterpret_cast<const char*>(&serverSeed), sizeof(serverSeed));
			Sha1_Add_BigNumbers(generator, { m_client->m_sessionKey });
			const SHA1Hash hash = generator.finalize();

			sendSinglePacket([&](game::OutgoingPacket& outPacket)
				{
					outPacket.Start(game::client_realm_packet::AuthSession);
					outPacket
						<< io::write<uint32>(mmo::Revision)
						<< io::write_dynamic_range<uint8>(account)
						<< io::write<uint32>(clientSeed)
						<< io::write_range(hash)
						<< io::write<uint32>(LocaleFourCC(LocaleIndex::enUS));
					outPacket.Finish();
				});
			return PacketParseResult::Pass;
		}

		PacketParseResult OnAuthSessionResponse(game::IncomingPacket& packet)
		{
			uint8 result = 0;
			if (!(packet >> io::read<uint8>(result)))
			{
				return PacketParseResult::Disconnect;
			}
			if (result != game::auth_result::Success)
			{
				m_kickReason = "login refused with code " + std::to_string(result);
				return PacketParseResult::Disconnect;
			}

			HMACHash key;
			game::Crypt::GenerateKey(key, m_client->m_sessionKey);
			GetCrypt().SetKey(key.data(), key.size());
			GetCrypt().Init();

			m_client->m_state = State::CharacterList;
			SendEmpty(game::client_realm_packet::CharEnum);
			return PacketParseResult::Pass;
		}

		PacketParseResult OnCharacterList(game::IncomingPacket& packet)
		{
			std::vector<CharacterView> characters;
			if (!(packet >> io::read_container<uint8>(characters)))
			{
				return PacketParseResult::Disconnect;
			}

			if (!characters.empty())
			{
				m_client->m_characterGuid = characters.front().GetGuid();
				if (m_client->m_createsCharacter)
				{
					m_client->characterCreated();
					return PacketParseResult::Pass;
				}

				m_client->m_state = State::Entering;
				const uint64 guid = m_client->m_characterGuid;
				sendSinglePacket([guid](game::OutgoingPacket& outPacket)
					{
						outPacket.Start(game::client_realm_packet::EnterWorld);
						outPacket << io::write<uint64>(guid);
						outPacket.Finish();
					});
				return PacketParseResult::Pass;
			}

			if (!m_client->m_createsCharacter)
			{
				m_kickReason = "the account has no character";
				return PacketParseResult::Disconnect;
			}

			const String name = load_identity::GetCharacterName(m_client->m_index);
			sendSinglePacket([&name](game::OutgoingPacket& outPacket)
				{
					outPacket.Start(game::client_realm_packet::CreateChar);
					outPacket << io::write_dynamic_range<uint8>(name) << io::write<uint8>(0) << io::write<uint8>(0) << io::write<uint8>(0) << AvatarConfiguration();
					outPacket.Finish();
				});
			return PacketParseResult::Pass;
		}

		PacketParseResult OnCharacterCreated(game::IncomingPacket& packet)
		{
			uint8 result = 0;
			if (!(packet >> io::read<uint8>(result)))
			{
				return PacketParseResult::Disconnect;
			}

			// Success is not announced but shown by a new character list.
			if (result != game::char_create_result::Unknown)
			{
				m_kickReason = "the character was not created, code " + std::to_string(result);
				return PacketParseResult::Disconnect;
			}
			SendEmpty(game::client_realm_packet::CharEnum);
			return PacketParseResult::Pass;
		}

		PacketParseResult OnWorldVerified()
		{
			m_client->m_state = State::InWorld;
			m_client->enteredWorld();
			return PacketParseResult::Pass;
		}

		PacketParseResult OnEnterWorldFailed(game::IncomingPacket& packet)
		{
			uint8 response = 0;
			packet >> io::read<uint8>(response);
			m_kickReason = "entering the world failed with code " + std::to_string(response);
			return PacketParseResult::Disconnect;
		}

		PacketParseResult OnTransferPending()
		{
			m_client->m_state = State::ChangingMap;
			return PacketParseResult::Pass;
		}

		PacketParseResult OnNewWorld()
		{
			m_client->m_state = State::ChangingMap;
			m_awaitsArrival = true;
			SendEmpty(game::client_realm_packet::MoveWorldPortAck);
			return PacketParseResult::Pass;
		}

		/// The first the realm sends once the node of the new map has the character.
		PacketParseResult OnSubsystemStatus()
		{
			return std::exchange(m_awaitsArrival, false) ? OnWorldVerified() : PacketParseResult::Pass;
		}

		PacketParseResult OnChatMessage(game::IncomingPacket& packet)
		{
			uint64 sender = 0;
			uint8 type = 0;
			String message;
			if (!(packet >> io::read_packed_guid(sender) >> io::read<uint8>(type)))
			{
				return PacketParseResult::Disconnect;
			}
			if (static_cast<ChatType>(type) != ChatType::Whisper)
			{
				return PacketParseResult::Pass;
			}
			if (!(packet >> io::read_limited_string<512>(message)))
			{
				return PacketParseResult::Disconnect;
			}

			const std::string_view text = message;
			const std::string_view prefix = WhisperPrefix;
			uint64 stamp = 0;
			if (text.substr(0, prefix.size()) == prefix && std::from_chars(text.data() + prefix.size(), text.data() + text.size(), stamp).ec == std::errc())
			{
				m_client->whisperReceived(stamp);
			}
			return PacketParseResult::Pass;
		}

		PacketParseResult OnChannelList(game::IncomingPacket& packet)
		{
			uint8 count = 0;
			if (!(packet >> io::read<uint8>(count)))
			{
				return PacketParseResult::Disconnect;
			}

			m_client->m_channelId = 0;
			if (count > 0)
			{
				packet >> io::read<uint32>(m_client->m_channelId);
			}
			return PacketParseResult::Pass;
		}

		PacketParseResult OnGroupInvite()
		{
			SendEmpty(game::client_realm_packet::GroupAccept);
			return PacketParseResult::Pass;
		}

		PacketParseResult OnKickReason(game::IncomingPacket& packet)
		{
			uint8 reason = 0;
			packet >> io::read<uint8>(reason);
			m_kickReason = "kicked with code " + std::to_string(reason);
			return PacketParseResult::Pass;
		}

	private:
		LoadClient* m_client;
		String m_kickReason;

		/// The realm is told that the client has loaded the new map, but the character is not there yet.
		bool m_awaitsArrival = false;
	};

	LoadClient::LoadClient(asio::io_service& ioService, const uint32 index, const BigNumber& sessionKey)
		: m_ioService(ioService)
		, m_index(index)
		, m_sessionKey(sessionKey)
	{
	}

	LoadClient::~LoadClient()
	{
		Leave();
	}

	void LoadClient::Connect(const String& host, const uint16 port)
	{
		Leave();

		m_state = State::Connecting;
		m_link = std::make_shared<Link>(m_ioService, *this);
		m_link->connect(host, port, *m_link, m_ioService);
	}

	void LoadClient::Leave()
	{
		m_state = State::Closed;
		m_channelId = 0;
		if (const std::shared_ptr<Link> link = std::exchange(m_link, nullptr))
		{
			link->Abandon();
		}
	}

	void LoadClient::OnEnded(const String& reason)
	{
		// The connection may be in the middle of handling a packet, so it is released later.
		asio::post(m_ioService, [link = std::move(m_link)]() { link->Abandon(); });
		m_link = nullptr;
		m_state = State::Closed;
		m_channelId = 0;
		closed(reason);
	}

	void LoadClient::SendChat(const uint8 type, const String& message, const String& target)
	{
		if (!m_link)
		{
			return;
		}

		m_link->sendSinglePacket([type, &message, &target](game::OutgoingPacket& packet)
			{
				packet.Start(game::client_realm_packet::ChatMessage);
				packet << io::write<uint8>(type) << io::write_range(message) << io::write<uint8>(0);
				if (!target.empty())
				{
					packet << io::write_dynamic_range<uint8>(target);
				}
				packet.Finish();
			});
	}

	void LoadClient::Whisper(const String& target, const uint64 stamp)
	{
		SendChat(static_cast<uint8>(ChatType::Whisper), WhisperPrefix + std::to_string(stamp), target);
	}

	void LoadClient::SendGroupChat()
	{
		SendChat(static_cast<uint8>(ChatType::Group), "Pull the next one, please", {});
	}

	void LoadClient::SendChannelChat()
	{
		SendChat(static_cast<uint8>(ChatType::Channel), "Looking for more", std::to_string(m_channelId));
	}

	void LoadClient::InviteToGroup(const String& target)
	{
		if (!m_link)
		{
			return;
		}

		m_link->sendSinglePacket([&target](game::OutgoingPacket& packet)
			{
				packet.Start(game::client_realm_packet::GroupInvite);
				packet << io::write_dynamic_range<uint8>(target);
				packet.Finish();
			});
	}
}
