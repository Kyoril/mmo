// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "update_application.h"
#include "prepared_update.h"
#include "base/create_process.h"
#include "base/clock.h"

#include <iostream>


namespace mmo::updating
{
	namespace
	{
		std::string makeRandomString()
		{
			return std::to_string(GetAsyncTimeMs());
		}

		/// Returns the app bundle that holds `executable` (<name>.app/Contents/MacOS/<file>),
		/// or an empty path if it is not inside one.
		std::filesystem::path getAppBundle(const std::filesystem::path& executable)
		{
			const std::filesystem::path macos = executable.parent_path();
			const std::filesystem::path bundle = macos.parent_path().parent_path();
			if (macos.filename() != "MacOS" || macos.parent_path().filename() != "Contents" || bundle.extension() != ".app")
			{
				return {};
			}

			return std::filesystem::weakly_canonical(bundle);
		}

		/// Whether `path` lies below the directory `bundle`. Neither has to exist.
		bool isInside(const std::filesystem::path& bundle, const std::filesystem::path& path)
		{
			const std::filesystem::path relative = std::filesystem::weakly_canonical(path).lexically_relative(bundle);
			return !relative.empty() && *relative.begin() != "..";
		}
	}

	ApplicationUpdate updateApplication(
	    const std::filesystem::path &applicationPath,
	    const PreparedUpdate &preparedUpdate
	)
	{
		ApplicationUpdate update;

		for (const mmo::updating::PreparedUpdateStep & step : preparedUpdate.steps)
		{
			try
			{
				if (!std::filesystem::equivalent(applicationPath, step.destinationPath))
				{
					continue;
				}
			}
			catch (const std::filesystem::filesystem_error &ex)
			{
				std::cerr << ex.what() << '\n';
				continue;
			}

			std::vector<PreparedUpdateStep> bundleSteps;
			if (const std::filesystem::path bundle = getAppBundle(applicationPath); !bundle.empty())
			{
				for (const PreparedUpdateStep& other : preparedUpdate.steps)
				{
					if (&other != &step && isInside(bundle, other.destinationPath))
					{
						bundleSteps.push_back(other);
					}
				}
			}

			update.perform = [applicationPath, step, bundleSteps](
			                     const UpdateParameters & updateParameters,
			                     const char * const * argv,
			                     size_t argc) -> void
			{
				for (const PreparedUpdateStep& bundleStep : bundleSteps)
				{
					while (bundleStep.step(updateParameters))
					{
						;
					}
				}

				const std::filesystem::path executableCopy =
				applicationPath.string() +
				"." +
				makeRandomString();

				std::filesystem::rename(
				    applicationPath,
				    executableCopy
				);

				try
				{
					while (step.step(updateParameters)) {
						;
					}

					mmo::makeExecutable(applicationPath.string());
				}
				catch (...)
				{
					//revert the copy in case of error
					try
					{
						std::filesystem::rename(
						    executableCopy,
						    applicationPath
						);
					}
					catch (...)
					{
					}

					throw;
				}

				std::vector<std::string> arguments(argv, argv + argc);
#ifdef _WIN32
				// CreateProcess takes a single command line, so the path is quoted into it.
				arguments.push_back("--remove-previous \"" + executableCopy.string() + "\"");
#else
				// posix_spawn passes argv verbatim; quotes would become part of the path.
				arguments.push_back("--remove-previous");
				arguments.push_back(executableCopy.string());
#endif
				mmo::createProcess(applicationPath.string(), arguments);
			};

			break;
		}

		return update;
	}
}
