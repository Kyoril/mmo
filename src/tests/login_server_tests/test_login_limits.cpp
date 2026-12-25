// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

// What keeps strangers out of accounts and the login server alive: the limit on wrong passwords, the
// limit on connections without a login, and the check of the session when a client enters a realm.

#include "catch.hpp"

#include "login_server/login_attempt_limiter.h"
#include "login_server/player.h"
#include "login_server/player_manager.h"
#include "login_server/realm_manager.h"
#include "login_server/session_check.h"
#include "auth_protocol/auth_connection.h"
#include "base/clock.h"
#include "mock_database.h"
#include "network/peer_address.h"

#include <functional>
#include <memory>

using namespace mmo;

namespace
{
	constexpr GameTime Start = 1'000'000;

	void Fail(LoginAttemptLimiter& limiter, const String& address, const String& account, const uint32 count, const GameTime now = Start)
	{
		for (uint32 i = 0; i < count; ++i)
		{
			limiter.OnFailed(address, account, now);
		}
	}

	/// Connection of a session that is only looked at.
	class IdleConnection final : public AbstractConnection<auth::Protocol>
	{
	public:
		void setListener(Listener&) override {}
		void resetListener() override {}
		asio::ip::address getRemoteAddress() const override { return asio::ip::address_v4::loopback(); }
		void startReceiving() override {}
		void resumeParsing() override {}
		void flush() override {}
		void close() override {}
		Buffer& getSendBuffer() override { return m_buffer; }
		void SetMaxReceiveBufferSize(std::size_t) override {}
		void Post(std::function<void()> work) override { work(); }

	private:
		Buffer m_buffer;
	};

	struct SessionFixture
	{
		void Connect(const std::string& address)
		{
			players.AddPlayer(std::make_shared<Player>(players, realms, database, std::make_shared<IdleConnection>(), address));
		}

		[[nodiscard]] bool Accepts(const char* address) { return players.CanAcceptFrom(asio::ip::make_address(address)); }

		AsyncDatabase database{
			[](uint64, std::function<void(IDatabase&)>) {},
			[](std::function<void()>) {} };
		PlayerManager players{ 10'000 };
		RealmManager realms{ 16 };
	};
}

TEST_CASE("Guessing the password of an account is stopped", "[login_limits]")
{
	LoginAttemptLimiter limiter;
	const String attacker = "203.0.113.7";

	Fail(limiter, attacker, "VICTIM", LoginAttemptLimiter::MaxPerAccount - 1);
	CHECK(limiter.IsAllowed(attacker, "VICTIM", Start));
	Fail(limiter, attacker, "VICTIM", 1);
	CHECK_FALSE(limiter.IsAllowed(attacker, "VICTIM", Start));

	// The owner of the account is not locked out, and other accounts are not affected
	CHECK(limiter.IsAllowed("198.51.100.1", "VICTIM", Start));
	CHECK(limiter.IsAllowed(attacker, "OTHER", Start));

	// It is over after a while
	CHECK(limiter.IsAllowed(attacker, "VICTIM", Start + LoginAttemptLimiter::Window));
}

TEST_CASE("Trying one password on many accounts is stopped", "[login_limits]")
{
	LoginAttemptLimiter limiter;
	for (uint32 i = 0; i < LoginAttemptLimiter::MaxPerAddress; ++i)
	{
		REQUIRE(limiter.IsAllowed("203.0.113.7", "ACCOUNT" + std::to_string(i), Start));
		limiter.OnFailed("203.0.113.7", "ACCOUNT" + std::to_string(i), Start);
	}
	CHECK_FALSE(limiter.IsAllowed("203.0.113.7", "FRESH", Start));
}

TEST_CASE("The right password clears the typos before it", "[login_limits]")
{
	LoginAttemptLimiter limiter;
	Fail(limiter, "203.0.113.7", "PLAYER", LoginAttemptLimiter::MaxPerAccount - 1);
	limiter.OnSucceeded("203.0.113.7", "PLAYER");
	Fail(limiter, "203.0.113.7", "PLAYER", LoginAttemptLimiter::MaxPerAccount - 1);
	CHECK(limiter.IsAllowed("203.0.113.7", "PLAYER", Start));
}

TEST_CASE("Addresses that may stand for many players have no login limit", "[login_limits]")
{
	const String address = GENERATE(as<String>{}, "127.0.0.1", "172.17.0.1", "192.168.0.10", "10.1.2.3", "::1", "fd00::1");
	LoginAttemptLimiter limiter;
	Fail(limiter, address, "PLAYER", 1'000);
	CHECK(limiter.IsAllowed(address, "PLAYER", Start));
	CHECK(limiter.GetEntryCount() == 0);
}

TEST_CASE("Changing the lower half of an IPv6 address does not help", "[login_limits]")
{
	LoginAttemptLimiter limiter;
	for (uint32 i = 1; i <= LoginAttemptLimiter::MaxPerAccount; ++i)
	{
		limiter.OnFailed("2001:db8:1:2::" + std::to_string(i), "VICTIM", Start);
	}
	CHECK_FALSE(limiter.IsAllowed("2001:db8:1:2::ffff", "VICTIM", Start));
	CHECK(limiter.IsAllowed("2001:db8:1:3::1", "VICTIM", Start));

	// The same machine, seen as an IPv4 and as a mapped address
	Fail(limiter, "::ffff:203.0.113.7", "VICTIM", LoginAttemptLimiter::MaxPerAccount);
	CHECK_FALSE(limiter.IsAllowed("203.0.113.7", "VICTIM", Start));
}

TEST_CASE_METHOD(SessionFixture, "One address can only hold a few connections without a login", "[login_limits]")
{
	const UnauthenticatedLimits limits;
	for (size_t i = 0; i < limits.maxPerPeer; ++i)
	{
		REQUIRE(Accepts("203.0.113.7"));
		Connect("203.0.113.7");
	}
	CHECK_FALSE(Accepts("203.0.113.7"));
	CHECK(Accepts("198.51.100.1"));

	// Behind the gateway of a container or a proxy everybody has the same address
	for (size_t i = 0; i < limits.maxPerPeer * 2; ++i)
	{
		Connect("172.17.0.1");
	}
	CHECK(Accepts("172.17.0.1"));

	SECTION("Whoever does not log in is disconnected and makes room")
	{
		players.DropUnauthenticated(GetAsyncTimeMs());
		CHECK_FALSE(Accepts("203.0.113.7"));

		players.DropUnauthenticated(GetAsyncTimeMs() + limits.timeout);
		CHECK(Accepts("203.0.113.7"));
	}
}

TEST_CASE("A session is only valid with a key and without a ban", "[login_limits]")
{
	SHA1Hash proof{};
	proof[0] = 1;
	SHA1Hash otherProof{};

	AccountAuthData account;
	account.sessionKey = "ABCDEF";
	CHECK(CheckSession(account, proof, proof) == SessionCheck::Valid);
	CHECK(CheckSession(account, proof, otherProof) == SessionCheck::WrongProof);

	account.banned = GENERATE(BanState::Temporarily, BanState::Permanent);
	CHECK(CheckSession(account, proof, proof) == SessionCheck::Banned);

	// Everybody can calculate the proof of an account without a key
	account.banned = BanState::None;
	account.sessionKey = GENERATE(as<std::string>{}, "", "0", "00");
	CHECK(CheckSession(account, proof, proof) == SessionCheck::NoSession);
}
