// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "asio/io_service.hpp"
#include "asio/ip/tcp.hpp"
#include "asio/post.hpp"
#include "asio/write.hpp"
#include "auth_protocol/auth_connection.h"
#include "base/clock.h"
#include "base/constants.h"
#include "base/sha1.h"
#include "realm_link/kept_saves.h"
#include "realm_link/link_login.h"
#include "realm_link/realm_links.h"

#include <array>
#include <chrono>
#include <memory>
#include <vector>

namespace mmo
{
	inline const asio::ip::address Loopback = asio::ip::address_v4::loopback();

	inline SHA1Hash HashOf(const String& name, const String& password)
	{
		const String text = name + ":" + password;
		return sha1(text.data(), text.size());
	}

	/// Gets what the hub stores about somebody.
	inline LinkCredentials MakeCredentials(const uint64 id, const String& name, const String& password)
	{
		const SHA1Hash hash = HashOf(name, password);
		BigNumber s;
		s.setRand(32 * 8);
		HashGeneratorSha1 generator;
		generator.update(reinterpret_cast<const char*>(s.asByteArray().data()), s.getNumBytes());
		generator.update(reinterpret_cast<const char*>(hash.data()), hash.size());
		const SHA1Hash xHash = generator.finalize();
		BigNumber x;
		x.setBinary(xHash.data(), xHash.size());
		return { id, name, s.asHexStr(), constants::srp::g.modExp(x, constants::srp::N).asHexStr() };
	}

	/// Tells the hub that a node has lost a worker, and what it keeps for it.
	inline void ReportLostWorker(RealmLinks& node, const WorkerId worker, const uint64 link, std::vector<std::pair<uint64, CharacterStay>> kept = {})
	{
		node.SendToHub([report = WorkerLinkReport{ worker, link, std::move(kept) }](auth::OutgoingPacket& packet)
		{
			packet.Start(auth::world_realm_packet::WorkerLinkLost);
			report.Write(packet);
			packet.Finish();
		});
	}

	/// Stands between a worker and the hub, and can break the connection in every way a network does.
	class Wire
	{
	public:
		Wire(asio::io_service& io, const uint16 target)
			: m_io(io)
			, m_acceptor(io, asio::ip::tcp::endpoint(Loopback, 0))
			, m_target(Loopback, target)
		{
			Accept();
		}

		~Wire() { Stop(); }

		[[nodiscard]] uint16 GetPort() const { return m_port; }

		/// Breaks every connection. New ones are possible.
		void Cut()
		{
			for (const auto& pair : m_pairs)
			{
				Close(*pair);
			}
			m_pairs.clear();
		}

		/// Breaks every connection in a way that only the worker notices.
		void CutForWorker()
		{
			for (const auto& pair : m_pairs)
			{
				pair->isHalfOpen = true;
				asio::error_code error;
				pair->client.close(error);
			}
		}

		/// Refuses or allows new connections.
		void SetBroken(const bool isBroken)
		{
			m_isBroken = isBroken;
			if (isBroken)
			{
				Cut();
			}
		}

		/// Refuses new connections without touching the others.
		void RefuseNew() { m_isBroken = true; }

		/// Swallows everything from now on, while the connections stay open.
		void Freeze()
		{
			for (const auto& pair : m_pairs)
			{
				pair->isFrozen = true;
			}
		}

		void Stop()
		{
			Cut();
			m_acceptor.close();
		}

		/// Sets where new connections go.
		void SetTarget(const uint16 port) { m_target.port(port); }

		/// How many connections there were.
		uint32 connections = 0;

		/// How many were tried, including those that were refused.
		uint32 attempts = 0;

	private:
		struct Pair
		{
			explicit Pair(asio::io_service& io) : client(io), server(io) {}
			asio::ip::tcp::socket client;
			asio::ip::tcp::socket server;
			std::array<char, 4096> up{};
			std::array<char, 4096> down{};
			bool isFrozen = false;
			bool isHalfOpen = false;
		};

		static void Close(Pair& pair)
		{
			asio::error_code error;
			pair.client.close(error);
			pair.server.close(error);
		}

		void Accept()
		{
			auto pair = std::make_shared<Pair>(m_io);
			m_acceptor.async_accept(pair->client, [this, pair](const asio::error_code& error)
			{
				if (error)
				{
					return;
				}

				++attempts;
				if (!m_isBroken)
				{
					++connections;
					asio::error_code connectError;
					pair->server.connect(m_target, connectError);
					if (!connectError)
					{
						// Like the real connections. Otherwise Linux holds small packets back for 40 ms, many seconds of the test's clock.
						pair->client.set_option(asio::ip::tcp::no_delay(true));
						pair->server.set_option(asio::ip::tcp::no_delay(true));
						m_pairs.push_back(pair);
						Forward(pair, pair->client, pair->server, pair->up);
						Forward(pair, pair->server, pair->client, pair->down);
					}
				}
				Accept();
			});
		}

		void Forward(const std::shared_ptr<Pair>& pair, asio::ip::tcp::socket& from, asio::ip::tcp::socket& to, std::array<char, 4096>& buffer)
		{
			from.async_read_some(asio::buffer(buffer), [this, pair, &from, &to, &buffer](const asio::error_code& error, const size_t size)
			{
				if (error)
				{
					if (!pair->isHalfOpen)
					{
						Close(*pair);
					}
					return;
				}

				if (pair->isFrozen)
				{
					Forward(pair, from, to, buffer);
					return;
				}

				asio::async_write(to, asio::buffer(buffer.data(), size), [this, pair, &from, &to, &buffer](const asio::error_code& writeError, size_t)
				{
					if (!writeError)
					{
						Forward(pair, from, to, buffer);
					}
				});
			});
		}

	private:
		asio::io_service& m_io;
		asio::ip::tcp::acceptor m_acceptor;
		asio::ip::tcp::endpoint m_target;
		uint16 m_port = m_acceptor.local_endpoint().port();
		std::vector<std::shared_ptr<Pair>> m_pairs;
		bool m_isBroken = false;
	};

	/// A message loop and a clock that the test drives. The functions that wait look at their condition after every single
	/// handler. So a test that waits for one side and then expects something of the other fails always, not on a busy computer only.
	struct LinkTestLoop
	{
		asio::io_service io;
		GameTime now = 1000000;

		virtual ~LinkTestLoop() = default;

		/// Calls everything that has to be called several times a second.
		virtual void Update() = 0;

		/// Runs the loop until the condition holds. The clock stands still.
		template<class Condition>
		[[nodiscard]] bool RunUntil(Condition condition)
		{
			const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(20);
			while (!condition())
			{
				if (std::chrono::steady_clock::now() > end)
				{
					return false;
				}
				io.run_one_for(std::chrono::milliseconds(1));
				io.restart();
			}
			return true;
		}

		/// Runs what is there, for things that must not happen.
		void RunIdle()
		{
			for (int32 i = 0; i < 20; ++i)
			{
				io.run_for(std::chrono::milliseconds(1));
				io.restart();
			}
		}

		/// Lets time pass in small steps, with everything that happens meanwhile.
		void Pass(const GameTime duration)
		{
			for (GameTime passed = 0; passed < duration; passed += 250)
			{
				now += 250;
				Update();
				for (int32 i = 0; i < 3; ++i)
				{
					io.poll();
					io.restart();
				}
			}
			RunIdle();
		}

		/// Lets seconds pass, slowly enough for a real connection to come and go in each.
		void PassSeconds(const int32 seconds)
		{
			for (int32 i = 0; i < seconds; ++i)
			{
				Pass(constants::OneSecond);
			}
		}

		/// Lets time pass until the condition holds. The clock stands still while there is something to do. Otherwise a
		/// login would take many seconds of it on a busy computer.
		template<class Condition>
		[[nodiscard]] bool PassUntil(Condition condition)
		{
			for (int32 i = 0; i < 400 && !condition(); ++i)
			{
				now += 250;
				Update();
				while (!condition() && io.run_one_for(std::chrono::milliseconds(3)) > 0)
				{
					io.restart();
				}
				io.restart();
			}
			return condition();
		}

		/// Lets one second pass, enough for the next attempt to connect, and then stops the clock until the condition holds.
		/// For who has to be back in time: on a busy computer PassUntil can use up that time before the login is through.
		template<class Condition>
		[[nodiscard]] bool ReconnectUntil(Condition condition)
		{
			Pass(constants::OneSecond);
			return RunUntil([this, &condition]()
			{
				Update();
				return condition();
			});
		}
	};
}
