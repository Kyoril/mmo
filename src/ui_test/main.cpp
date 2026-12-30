// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "picture_compare.h"
#include "ui_test_app.h"
#include "ui_test_options.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#ifdef _WIN32
#	define WIN32_LEAN_AND_MEAN
#	include <Windows.h>
#	include <crtdbg.h>
#endif

namespace mmo
{
	namespace
	{
		/// Reports to the console the app was started from (it is a GUI app and has none of its own).
		void PrintToParentConsole(const std::string& text)
		{
#ifdef _WIN32
			if (AttachConsole(ATTACH_PARENT_PROCESS))
			{
				FILE* stream = nullptr;
				freopen_s(&stream, "CONOUT$", "w", stderr);
			}
#endif
			std::fputs(text.c_str(), stderr);
			std::fflush(stderr);
		}

		/// Failed assertions end the app with a line in <out>/asserts.log. The box a GUI app shows instead would wait for
		/// somebody who is not there.
		void ReportAssertionsToFile([[maybe_unused]] const std::filesystem::path& outPath)
		{
#ifdef _WIN32
			std::error_code ec;
			std::filesystem::create_directories(outPath, ec);
			FILE* stream = nullptr;
			_wfreopen_s(&stream, (outPath / "asserts.log").c_str(), L"w", stderr);
			_set_error_mode(_OUT_TO_STDERR);
			for (const int kind : { _CRT_ASSERT, _CRT_ERROR })
			{
				_CrtSetReportMode(kind, _CRTDBG_MODE_FILE);
				_CrtSetReportFile(kind, _CRTDBG_FILE_STDERR);
			}
#endif
		}

		/// Prints how much two pictures differ. Returns the exit code.
		int32 RunCompare(const std::vector<std::string>& args)
		{
			if (args.size() != 3)
			{
				PrintToParentConsole("ui_test: --compare takes two files\n");
				return 2;
			}

			const auto difference = ComparePictures(args[1], args[2]);
			if (!difference)
			{
				PrintToParentConsole("ui_test: could not read both pictures\n");
				return 1;
			}
			std::printf("{\"sameSize\": %s, \"changed\": %.6f}\n", difference->sameSize ? "true" : "false", difference->changed);
			std::fflush(stdout);
			return 0;
		}

		int32 RunUiTest(const std::vector<std::string>& args)
		{
			for (const auto& arg : args)
			{
				if (arg == "--help" || arg == "-h" || arg == "/?")
				{
					PrintToParentConsole(GetUiTestUsage());
					return 0;
				}
			}

			if (!args.empty() && args[0] == "--compare")
			{
				return RunCompare(args);
			}

			const UiTestOptions options = ParseUiTestOptions(args);
			if (!options.errors.empty())
			{
				std::string text;
				for (const auto& error : options.errors)
				{
					text += "ui_test: " + error + "\n";
				}
				PrintToParentConsole(text + "\n" + GetUiTestUsage());
				return 2;
			}

			if (options.hidden)
			{
				ReportAssertionsToFile(options.outPath);
			}

			UiTestApp app(options);
			if (!app.Initialize())
			{
				app.Shutdown();
				return 1;
			}

			const int32 exitCode = app.Run();
			app.Shutdown();
			return exitCode;
		}
	}
}

#ifdef _WIN32
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int)
{
	std::vector<std::string> args;
	for (int i = 1; i < __argc; ++i)
	{
		args.emplace_back(__argv[i]);
	}
	return mmo::RunUiTest(args);
}
#else
int main(int argc, char** argv)
{
	return mmo::RunUiTest(std::vector<std::string>(argv + 1, argv + argc));
}
#endif
