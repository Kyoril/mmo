// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "hub_run.h"
#include "load_options.h"
#include "load_run.h"
#include "login_run.h"

#include "base/timer_queue.h"
#include "log/default_log_levels.h"
#include "log/log_std_stream.h"
#include "proto_data/project.h"

#include "asio/io_service.hpp"

#include <iostream>

/// Measures how much one realm carries: plays world nodes and clients over the real protocol. See tools/realm_load/README.md.
int main(const int argc, char** argv)
{
	using namespace mmo;

	auto logOptions = g_DefaultConsoleLogOptions;
	logOptions.alwaysFlush = true;

	// Per-character details of the game objects are noise here.
	auto minImportance = InfoLevel.importance;
	g_DefaultLog.signal().connect([&logOptions, &minImportance](const LogEntry& entry)
		{
			if (entry.level && entry.level->importance >= minImportance)
			{
				printLogEntry(std::cout, entry, logOptions);
			}
		});

	String error;
	const std::optional<LoadOptions> options = ParseOptions(argc, argv, error);
	if (!options)
	{
		ELOG(error);
		return 1;
	}
	if (options->mode == LoadOptions::Mode::PasswordLogins)
	{
		// Every login writes several lines, and writing them would limit the logins. Warnings are as important as information.
		minImportance = ErrorLevel.importance;

		asio::io_service ioService;
		LoginRun run(ioService, *options);
		run.Start();
		ioService.run();
		return run.GetExitCode();
	}
	if (options->dataFolder.empty())
	{
		ELOG("--data <folder with the game data> is missing");
		return 1;
	}

	proto::Project project;
	if (!project.load(options->dataFolder))
	{
		ELOG("Could not load the game data from " << options->dataFolder);
		return 1;
	}

	asio::io_service ioService;
	if (options->mode == LoadOptions::Mode::MeasureHub)
	{
		std::vector<uint32> maps;
		for (const auto& map : project.maps.getTemplates().entry())
		{
			if (map.instancetype() == proto::MapEntry_MapInstanceType_GLOBAL)
			{
				maps.push_back(map.id());
			}
		}
		HubRun run(ioService, std::move(maps), *options);
		run.Start();
		ioService.run();
		return run.GetExitCode();
	}

	TimerQueue timerQueue(ioService);
	LoadRun run(ioService, timerQueue, project, *options);
	run.Start();
	ioService.run();
	return run.GetExitCode();
}
