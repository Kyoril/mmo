// Copyright (C) 2019 - 2026, Kyoril. All rights reserved.

#include "catch.hpp"

#include "bot_core/bot_nav_service.h"
#include "bot_core/bot_session.h"

#include "asio/io_service.hpp"

using namespace mmo;

TEST_CASE("A session logs in to the realm in the language of its config", "[bot_session]")
{
	asio::io_service io;
	const auto nav = std::make_shared<BotNavService>();

	CHECK(BotSession(io, nav, BotConfig {}).GetRealm().GetLocale() == LocaleIndex::enUS);

	BotConfig config;
	config.locale = LocaleIndex::deDE;
	CHECK(BotSession(io, nav, config).GetRealm().GetLocale() == LocaleIndex::deDE);
}
