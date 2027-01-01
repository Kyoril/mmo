// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "updater/prepared_update.h"
#include "updater/update_application.h"
#include "updater/update_parameters.h"
// unique_ptr<IUpdateSource> needs the complete type wherever one is destroyed.
#include "updater/update_source.h"
#include "updater/updater_progress_handler.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace mmo;
using namespace mmo::updating;

namespace
{
	struct NullProgressHandler final : IUpdaterProgressHandler
	{
		void updateFile(const std::string&, std::uintmax_t, std::uintmax_t) override {}
	};

	/// A scratch install folder whose update steps record the order they ran in.
	struct InstallFixture
	{
		std::filesystem::path root;
		PreparedUpdate update;
		std::vector<std::string> ran;

		InstallFixture()
		{
			root = std::filesystem::temp_directory_path() / ("mmo_self_update_test_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
			std::filesystem::create_directories(root);
		}

		~InstallFixture()
		{
			std::error_code error;
			std::filesystem::remove_all(root, error);
		}

		static void Write(const std::filesystem::path& path, const std::string& content)
		{
			std::ofstream file(path, std::ios::binary);
			file << content;
		}

		/// Thrown by the executable's step, so that no test starts the file it wrote: Windows
		/// answers a file that is no program with a dialog that waits for the user.
		struct ExecutableReplaced final : std::runtime_error
		{
			ExecutableReplaced() : std::runtime_error("executable replaced") {}
		};

		std::filesystem::path executable;

		/// Adds a step that replaces `relative`, which exists in its old version if `exists`.
		void AddStep(const std::string& relative, const bool exists = true)
		{
			const auto path = root / relative;
			std::filesystem::create_directories(path.parent_path());
			if (exists)
			{
				Write(path, "old");
			}
			update.steps.emplace_back(path.string(), [this, path, relative](const UpdateParameters&) -> bool
			{
				ran.push_back(relative);
				Write(path, "new");
				if (path == executable)
				{
					throw ExecutableReplaced();
				}
				return false;
			});
		}

		void Perform(const std::string& application)
		{
			NullProgressHandler progress;
			const UpdateParameters parameters(nullptr, false, progress);
			executable = root / application;
			const auto selfUpdate = updateApplication(executable, update);
			REQUIRE(selfUpdate.perform);
			CHECK_THROWS_AS(selfUpdate.perform(parameters, nullptr, 0), ExecutableReplaced);
		}
	};
}

TEST_CASE("A self-update replaces the rest of the app bundle before its executable", "[updater][update_application]")
{
	// The new executable starts right away and needs the resources it was built with.
	InstallFixture fixture;
	fixture.AddStep("Data/Misc.hpak");
	fixture.AddStep("Launcher.app/Contents/Info.plist");
	fixture.AddStep("Launcher.app/Contents/MacOS/Launcher");
	fixture.AddStep("Launcher.app/Contents/Resources/new_font.ttf", false);
	fixture.AddStep("mmo_client.app/Contents/Info.plist");

	fixture.Perform("Launcher.app/Contents/MacOS/Launcher");

	CHECK(fixture.ran == std::vector<std::string>{
		"Launcher.app/Contents/Info.plist",
		"Launcher.app/Contents/Resources/new_font.ttf",
		"Launcher.app/Contents/MacOS/Launcher" });
}

TEST_CASE("A self-update outside an app bundle replaces only the executable", "[updater][update_application]")
{
	InstallFixture fixture;
	fixture.AddStep("Launcher.exe");
	fixture.AddStep("fmod.dll");

	fixture.Perform("Launcher.exe");

	CHECK(fixture.ran == std::vector<std::string>{ "Launcher.exe" });
}

TEST_CASE("There is no self-update while the executable is up to date", "[updater][update_application]")
{
	InstallFixture fixture;
	fixture.AddStep("Launcher.app/Contents/Info.plist");
	const auto executable = fixture.root / "Launcher.app/Contents/MacOS/Launcher";
	std::filesystem::create_directories(executable.parent_path());
	InstallFixture::Write(executable, "current");

	CHECK_FALSE(updateApplication(executable, fixture.update).perform);
}
