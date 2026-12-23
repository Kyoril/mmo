// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

// The single translation unit that instantiates Catch2 and holds main(). Every test
// executable links the catch_main library instead of carrying its own main.cpp, so this
// header -- by far the most expensive one in the tree -- is expanded with
// CATCH_CONFIG_RUNNER exactly once for the whole build.
//
// It behaves like Catch2's default main() plus two options, which Catch2 only has since v3:
//
//     game_server_tests --shard-count 8 --shard-index 0
//
// runs every eighth test case. mmo_add_test(... SHARDS 8) registers one CTest test per shard,
// so a suite that mostly waits for real time can run in parallel processes.
#define CATCH_CONFIG_RUNNER
#include "catch.hpp"

#include <iostream>
#include <string>
#include <vector>

namespace
{
	const char* const s_shardTag = "mmo-shard";

	/// Restricts the session to every shardCount-th visible test case. The test cases are tagged
	/// instead of being selected by name: Catch2 parses names as filter expressions, and names
	/// with a comma or a quote would silently match nothing.
	void SelectShard(Catch::Session& session, const int shardCount, const int shardIndex)
	{
		Catch::ConfigData config = session.configData();
		config.testsOrTags = { std::string("[") + s_shardTag + "]" };
		session.useConfigData(config);

		// The same cast Catch2 uses for --filenames-as-tags.
		auto& tests = const_cast<std::vector<Catch::TestCase>&>(Catch::getAllTestCasesSorted(session.config()));

		int visibleIndex = 0;
		for (auto& test : tests)
		{
			if (test.isHidden())
			{
				continue;
			}

			if (visibleIndex++ % shardCount == shardIndex)
			{
				std::vector<std::string> tags = test.tags;
				tags.push_back(s_shardTag);
				setTags(test, tags);
			}
		}
	}
}

int main(int argc, char* argv[])
{
	Catch::Session session;

	int shardCount = 1;
	int shardIndex = 0;
	session.cli(session.cli()
		| Catch::clara::Opt(shardCount, "count")["--shard-count"]("split the test cases into this many shards")
		| Catch::clara::Opt(shardIndex, "index")["--shard-index"]("the shard to run, from 0"));

	const int result = session.applyCommandLine(argc, argv);
	if (result != 0)
	{
		return result;
	}

	if (shardCount < 1 || shardIndex < 0 || shardIndex >= shardCount)
	{
		std::cerr << "--shard-index has to be from 0 to --shard-count - 1\n";
		return 1;
	}

	if (shardCount > 1)
	{
		if (!session.configData().testsOrTags.empty())
		{
			std::cerr << "--shard-count cannot be combined with a test filter\n";
			return 1;
		}

		SelectShard(session, shardCount, shardIndex);
	}

	return session.run();
}
