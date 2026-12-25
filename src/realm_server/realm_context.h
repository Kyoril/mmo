// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"

#include "asio.hpp"

namespace mmo
{
	class LinkPort;
	class MessageBus;
	class TimerQueue;
	struct Configuration;

	namespace proto
	{
		class Project;
	}

	/// What hub and worker need from the process. All of it outlives them.
	struct RealmContext
	{
		asio::io_service& io;
		TimerQueue& timers;
		const Configuration& config;
		const proto::Project& project;
		MessageBus& bus;

		/// Where world nodes connect, and other processes of this realm.
		LinkPort& port;
		asio::ip::address bindAddress;

		/// Whether the process was told to end.
		const bool& isStopping;
	};
}
