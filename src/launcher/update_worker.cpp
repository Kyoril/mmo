// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

// asio has to come before any windows header.
#include "asio/io_service.hpp"
#include "asio.hpp"

#include "update_worker.h"

#include "base/filesystem.h"
#include "base/macros.h"
#include "log/default_log_levels.h"

#include "updater/open_source_from_url.h"
#include "updater/prepare_parameters.h"
#include "updater/prepare_progress_handler.h"
#include "updater/prepare_update.h"
#include "updater/retrying_update_source.h"
#include "updater/update_application.h"
#include "updater/update_errors.h"
#include "updater/update_parameters.h"
#include "updater/update_source.h"
#include "updater/update_url.h"
#include "updater/updater_progress_handler.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <set>
#include <vector>

#ifdef _WIN32
#	include <Windows.h>
#elif defined(__APPLE__)
#	include <mach-o/dyld.h>
#	include <climits>
#	include <cstdlib>
#endif

namespace mmo
{
	namespace
	{
		/// Returns the absolute path of the running executable.
		std::string GetSelfExecutablePath()
		{
#ifdef _WIN32
			std::array<char, MAX_PATH> buffer = { {} };
			GetModuleFileNameA(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
			return buffer.data();
#elif defined(__APPLE__)
			// Inside the bundle this is Launcher.app/Contents/MacOS/Launcher. It is resolved
			// so that the manifest's path compares equivalent even when started via a symlink.
			std::array<char, PATH_MAX> buffer = { {} };
			uint32_t size = static_cast<uint32_t>(buffer.size());
			if (_NSGetExecutablePath(buffer.data(), &size) != 0)
			{
				return {};
			}
			std::array<char, PATH_MAX> resolved = { {} };
			return realpath(buffer.data(), resolved.data()) ? resolved.data() : buffer.data();
#else
			return {};
#endif
		}

		/// The condition tags that select which files in the manifest apply to us.
		std::set<std::string> BuildConditionSet()
		{
			std::set<std::string> conditions;
#ifdef _WIN32
			conditions.insert("WINDOWS");
#elif defined(__APPLE__)
			conditions.insert("OSX");
#endif
			conditions.insert(sizeof(void*) == 8 ? "X64" : "X86");
			return conditions;
		}

		/// Formats a byte count for display, e.g. "512 KB" or "1.4 GB".
		std::string FormatByteSize(const std::uintmax_t bytes)
		{
			constexpr std::array<LauncherText, 4> units = {
				LauncherText::Kilobytes, LauncherText::Megabytes, LauncherText::Gigabytes, LauncherText::Terabytes };

			double value = static_cast<double>(bytes) / 1024.0;
			size_t unit = 0;
			while (value >= 1024.0 && unit + 1 < units.size())
			{
				value /= 1024.0;
				++unit;
			}

			std::array<char, 32> buffer = { {} };
			std::snprintf(buffer.data(), buffer.size(), value < 10.0 ? "%.1f" : "%.0f", value);
			std::string number = buffer.data();
			if (const size_t point = number.find('.'); point != std::string::npos)
			{
				number.replace(point, 1, Tr(LauncherText::DecimalSeparator));
			}
			return number + " " + Tr(units[unit]);
		}
	}

	/// Translates updater callbacks into model updates. Called from several worker
	/// threads at once, so it only forwards to the worker, which locks what it shares.
	///
	/// Both callbacks are also the updater's only regular checkpoints, which makes them
	/// the place to abort a run: the updater reports everything by throwing, and an
	/// UpdateCancelled thrown here unwinds out of the step or the prepare walk.
	struct ModelProgressHandler final
		: updating::IPrepareProgressHandler
		, updating::IUpdaterProgressHandler
	{
		explicit ModelProgressHandler(UpdateWorker& worker)
			: m_worker(worker)
		{
		}

		void updateFile(const std::string& name, const std::uintmax_t size, const std::uintmax_t loaded) override
		{
			m_worker.WaitWhilePaused();
			if (m_worker.m_shouldQuit)
			{
				throw updating::UpdateCancelled();
			}

			m_worker.OnFileProgress(name, size, loaded);
		}

		void beginCheckLocalCopy(const std::string& name) override
		{
			if (m_worker.m_shouldQuit)
			{
				throw updating::UpdateCancelled();
			}

			m_worker.OnCheckLocalCopy();
		}

	private:
		UpdateWorker& m_worker;
	};

	UpdateWorker::UpdateWorker(LauncherModel& model, UpdateWorkerConfig config)
		: m_model(model)
		, m_config(std::move(config))
	{
	}

	UpdateWorker::~UpdateWorker()
	{
		Stop();
	}

	void UpdateWorker::Start()
	{
		ASSERT(!m_thread.joinable() && "The update worker is already running");
		m_thread = std::thread([this] { Run(); });
	}

	bool UpdateWorker::Restart()
	{
		{
			const std::scoped_lock lock{m_finishedMutex};
			if (!m_finished)
			{
				return false;
			}
		}
		if (m_thread.joinable())
		{
			m_thread.join();
		}
		{
			const std::scoped_lock lock{m_progressMutex};
			m_fileProgress.clear();
			m_updateSize = 0;
			m_fileCount = 0;
			m_updated = 0;
			m_filesDone = 0;
			m_filesChecked = 0;
		}
		m_finished = false;
		m_shouldQuit = false;
		m_model.SetPhase(UpdatePhase::Preparing);
		m_model.SetStatus(LauncherText::CheckingGameFiles);
		m_model.SetNotice("");
		m_model.SetProgress(-1.0f);
		Start();
		return true;
	}

	void UpdateWorker::RequestStop()
	{
		{
			const std::scoped_lock lock{m_pauseMutex};
			m_shouldQuit = true;
		}
		m_pauseCondition.notify_all();
	}

	void UpdateWorker::SetPaused(const bool paused)
	{
		{
			const std::scoped_lock lock{m_pauseMutex};
			if (m_paused == paused)
			{
				return;
			}
			const auto now = std::chrono::steady_clock::now();
			if (paused)
			{
				m_pauseStarted = now;
			}
			else
			{
				m_pausedDuration += now - m_pauseStarted;
			}
			m_paused = paused;
			m_model.SetPaused(paused);
		}
		m_pauseCondition.notify_all();
	}

	void UpdateWorker::WaitWhilePaused()
	{
		std::unique_lock lock{m_pauseMutex};
		m_pauseCondition.wait(lock, [this] { return !m_paused || m_shouldQuit.load(); });
	}

	bool UpdateWorker::Stop(const std::chrono::milliseconds timeout)
	{
		RequestStop();

		// The thread only exists once Start has been called, and closing the window
		// before that is normal, so joining unconditionally would call terminate.
		if (!m_thread.joinable())
		{
			return true;
		}

		{
			std::unique_lock lock{ m_finishedMutex };
			const auto isFinished = [this] { return m_finished; };

			if (timeout == std::chrono::milliseconds::max())
			{
				m_finishedCondition.wait(lock, isFinished);
			}
			else if (!m_finishedCondition.wait_for(lock, timeout, isFinished))
			{
				return false;
			}
		}

		m_thread.join();
		return true;
	}

	void UpdateWorker::Finish()
	{
		if (onFinished)
		{
			onFinished();
		}

		{
			const std::scoped_lock lock{ m_finishedMutex };
			m_finished = true;
		}

		m_finishedCondition.notify_all();
	}

	void UpdateWorker::OnCheckLocalCopy()
	{
		uint64 checked = 0;
		{
			const std::scoped_lock lock{ m_progressMutex };
			checked = ++m_filesChecked;
		}

		// Checking runs much faster than the UI can show it; a refresh every few files
		// is plenty to show that something is happening.
		if (checked == 1 || checked % 16 == 0)
		{
			m_model.SetStatus({ LauncherText::CheckingLocalFiles, { std::to_string(checked) } });
		}
	}

	void UpdateWorker::OnFileProgress(const std::string& name, const std::uintmax_t size, const std::uintmax_t loaded)
	{
		const std::scoped_lock lock{ m_progressMutex };

		FileProgress& file = m_fileProgress[name];
		if (loaded > file.loaded)
		{
			m_updated += loaded - file.loaded;
			file.loaded = loaded;
		}

		if (!file.done && loaded >= size)
		{
			file.done = true;
			++m_filesDone;
			ILOG("Successfully loaded file " << name << " (Size: " << size << " bytes)");
		}

		PublishDownloadProgress();
	}

	void UpdateWorker::OnBytesReceived(const std::uintmax_t bytes)
	{
		const std::scoped_lock lock{ m_progressMutex };

		m_received += bytes;

		// Before the prepare step has finished this is the update list itself, which is
		// not part of the totals; it is discarded once they are known.
		if (m_fileCount > 0)
		{
			PublishDownloadProgress();
		}
	}

	void UpdateWorker::PublishDownloadProgress()
	{
		// The total is only known once the prepare step has finished. Report
		// indeterminate until then rather than dividing by zero.
		if (m_fileCount == 0)
		{
			m_model.SetStatus(LauncherText::Updating);
			m_model.SetProgress(-1.0f);
			return;
		}

		const std::uintmax_t filesDone = std::min(m_filesDone, m_fileCount);

		// Shown is what actually goes over the wire. The files are stored compressed on
		// the server and are many times larger once written, so the written size would
		// suggest a far bigger download than the player is actually facing.
		std::uintmax_t received = m_received;
		if (!m_sourceReportsBytes && m_updateSize > 0)
		{
			received = static_cast<std::uintmax_t>(static_cast<double>(m_updated) *
				static_cast<double>(m_downloadSize) / static_cast<double>(m_updateSize));
		}

		// Retried transfers count twice, so the received bytes may overshoot slightly.
		received = std::min(received, m_downloadSize);

		LocalizedText status(LauncherText::Downloading, { std::to_string(filesDone), std::to_string(m_fileCount) });
		if (m_downloadSize > 0)
		{
			status = LocalizedText(LauncherText::DownloadingWithSize, { std::to_string(filesDone), std::to_string(m_fileCount),
				FormatByteSize(received), FormatByteSize(m_downloadSize) });
			const auto loaded = received;
			double elapsed;
			{
				const std::scoped_lock lock{m_pauseMutex};
				const auto now = m_paused ? m_pauseStarted : std::chrono::steady_clock::now();
				elapsed = std::chrono::duration<double>(now - m_downloadStarted - m_pausedDuration).count();
			}
			std::string rate = Tr(LauncherText::MeasuringSpeed);
			if (elapsed >= 1.0 && loaded > 0)
			{
				const double bytesPerSecond = static_cast<double>(loaded) / elapsed;
				const auto seconds = static_cast<uint64>((m_downloadSize - loaded) / bytesPerSecond);
				rate = FormatByteSize(static_cast<std::uintmax_t>(bytesPerSecond)) + Tr(LauncherText::PerSecond) + "  |  ~";
				if (seconds >= 3600)
				{
					rate += std::to_string(seconds / 3600) + Tr(LauncherText::HourSuffix) + " " +
						std::to_string(seconds / 60 % 60) + Tr(LauncherText::MinuteSuffix);
				}
				else
				{
					rate += std::to_string(seconds / 60) + Tr(LauncherText::MinuteSuffix) + " " +
						std::to_string(seconds % 60) + Tr(LauncherText::SecondSuffix);
				}
			}
			m_model.SetDownloadDetails(FormatByteSize(loaded) + " / " + FormatByteSize(m_downloadSize), std::move(rate));
		}

		m_model.SetStatus(std::move(status));

		// Bytes describe large files well, the file count describes many small ones well.
		// Whichever is further behind is the honest number: it keeps the bar from sitting
		// at 100% while thousands of tiny files are still being written.
		const float byteProgress = m_downloadSize > 0
			? static_cast<float>(static_cast<double>(received) / static_cast<double>(m_downloadSize))
			: 1.0f;
		const float fileProgress = static_cast<float>(static_cast<double>(filesDone) / static_cast<double>(m_fileCount));
		m_model.SetProgress(std::min(byteProgress, fileProgress));
	}

	void UpdateWorker::Run()
	{
		ILOG("Connecting to the update server...");
		m_model.SetPhase(UpdatePhase::Connecting);
		m_model.SetStatus(LauncherText::Connecting);
		m_model.SetProgress(-1.0f);

		constexpr bool doUnpackArchives = false;

		ModelProgressHandler progressHandler(*this);

		// The updater library reports failure by throwing, so this boundary keeps its
		// try/catch even though new code in the launcher does not use exceptions.
		try
		{
			updating::SourceOptions sourceOptions;
			sourceOptions.inactivityTimeout = m_config.inactivityTimeout;
			sourceOptions.cancel = &m_shouldQuit;
			sourceOptions.pause = &m_paused;
			sourceOptions.prefetchConnections = m_config.pipelineConnections;
			sourceOptions.pipelineDepth = m_config.pipelineDepth;
			sourceOptions.onBytesReceived = [this](const std::uintmax_t bytes) { OnBytesReceived(bytes); };

			const updating::UpdateURL sourceUrl(m_config.sourceUrl);
			{
				const std::scoped_lock lock{ m_progressMutex };
				m_sourceReportsBytes = sourceUrl.scheme == updating::UP_HTTPS;
			}

			updating::RetryPolicy retryPolicy;
			retryPolicy.maxAttempts = m_config.maxDownloadAttempts;

			auto source = std::make_unique<updating::RetryingUpdateSource>(
				updating::openSourceFromUrl(sourceUrl, sourceOptions),
				retryPolicy,
				&m_shouldQuit);

			source->onRetry = [this](const std::string& path, const uint32 attempt, const uint32 maxAttempts, const std::string& error)
			{
				WLOG("Download of " << path << " failed (attempt " << attempt << " of " << maxAttempts << "): " << error);
				m_model.SetNotice({ LauncherText::ConnectionRetry, { std::to_string(attempt + 1), std::to_string(maxAttempts) } });
			};
			source->onRecovered = [this](const std::string& path)
			{
				ILOG("Download of " << path << " succeeded after retrying");
				m_model.SetNotice(std::string());
			};

			ILOG("Preparing data...");
			m_model.SetPhase(UpdatePhase::Preparing);
			m_model.SetStatus(LauncherText::CheckingForUpdates);

			updating::PrepareParameters prepareParameters(
				std::move(source),
				BuildConditionSet(),
				doUnpackArchives,
				progressHandler);

			const auto preparedUpdate = updating::prepareUpdate(m_config.outputDir, prepareParameters);

			{
				const std::scoped_lock lock{ m_progressMutex };
				m_downloadSize = preparedUpdate.estimates.downloadSize;
				m_updateSize = preparedUpdate.estimates.updateSize;
				m_fileCount = preparedUpdate.estimates.fileCount;
				m_received = 0;
			}

			DLOG("Download size: " << preparedUpdate.estimates.downloadSize);
			DLOG("Update size: " << preparedUpdate.estimates.updateSize);
			DLOG("Files to update: " << preparedUpdate.estimates.fileCount);

			updating::UpdateParameters updateParameters(
				std::move(prepareParameters.source),
				doUnpackArchives,
				progressHandler);

			// Announce every download in the order the steps will run, so that small files
			// are already streaming in on pipelined connections when the steps ask for them.
			{
				std::vector<updating::RemoteFile> downloads;
				for (const auto& step : preparedUpdate.steps)
				{
					downloads.insert(downloads.end(), step.downloads.begin(), step.downloads.end());
				}

				updateParameters.source->prefetch(downloads);
			}

			const std::string selfExecutablePath = GetSelfExecutablePath();
			ASSERT(!selfExecutablePath.empty());

			if (m_config.selfUpdateEnabled)
			{
				const auto selfUpdate = updating::updateApplication(selfExecutablePath, preparedUpdate);
				if (selfUpdate.perform)
				{
					m_model.SetStatus(LauncherText::UpdatingLauncher);
					selfUpdate.perform(updateParameters, nullptr, 0);

					// perform() has already spawned the replacement launcher, so this
					// instance only has to close, which the UI thread must do.
					if (onSelfUpdateFinished)
					{
						onSelfUpdateFinished();
					}

					Finish();
					return;
				}
			}

			ILOG("Updating files...");
			{
				const std::scoped_lock lock{ m_progressMutex };
				m_downloadStarted = std::chrono::steady_clock::now();
				{
					const std::scoped_lock pauseLock{m_pauseMutex};
					m_paused = false;
					m_pausedDuration = {};
				}
				m_model.SetPhase(UpdatePhase::Updating);
				PublishDownloadProgress();
			}

			{
				asio::io_service dispatcher;

				// Only the first failure is reported: once the dispatcher is stopped, the
				// other threads still finish their current step and may fail in turn, and
				// their errors would overwrite the one that actually caused the stop.
				std::atomic<bool> failed{ false };
				const auto fail = [this, &dispatcher, &failed](const std::string& error, const bool connectionProblem)
				{
					if (failed.exchange(true))
					{
						return;
					}

					ELOG("Update step failed: " << error);
					m_model.SetFailed(connectionProblem
						? LocalizedText(LauncherText::ServerUnreachable)
						: LocalizedText(LauncherText::UpdateFailed, { error }));
					m_model.SetNotice(connectionProblem
						? LocalizedText(LauncherText::ServerUnreachableHint)
						: LocalizedText());
					dispatcher.stop();
				};

				for (const auto& step : preparedUpdate.steps)
				{
					// Capture the element's address, not the loop reference variable:
					// `step` itself dies each iteration while this handler runs later on
					// another thread.
					dispatcher.post([this, &dispatcher, &updateParameters, &selfExecutablePath, &fail, stepPtr = &step]()
					{
						try
						{
							WaitWhilePaused();
							if (m_shouldQuit)
							{
								throw updating::UpdateCancelled();
							}
							if (!m_config.selfUpdateEnabled)
							{
								try
								{
									if (std::filesystem::equivalent(stepPtr->destinationPath, selfExecutablePath))
									{
										return;
									}
								}
								catch (const std::filesystem::filesystem_error&)
								{
									// The destination may not exist yet, which is not an error.
								}
							}

							while (!m_shouldQuit && stepPtr->step(updateParameters))
							{
								;
							}
						}
						catch (const updating::UpdateCancelled&)
						{
							dispatcher.stop();
						}
						catch (const updating::SourceUnavailableError& ex)
						{
							fail(ex.what(), true);
						}
						catch (const std::exception& ex)
						{
							fail(ex.what(), false);
						}
						catch (...)
						{
							fail(Tr(LauncherText::UnknownUpdateError), false);
						}

						if (m_shouldQuit)
						{
							dispatcher.stop();
						}
					});
				}

				std::vector<std::thread> threads;
				std::generate_n(std::back_inserter(threads), std::max<size_t>(1, m_config.concurrency), [&dispatcher]()
				{
					return std::thread([&dispatcher] { dispatcher.run(); });
				});

				for (std::thread& thread : threads)
				{
					thread.join();
				}

				if (m_shouldQuit || failed)
				{
					if (m_shouldQuit)
					{
						ILOG("Update cancelled");
					}

					Finish();
					return;
				}
			}

			{
				const std::scoped_lock lock{ m_progressMutex };
				DLOG("Updated " << m_filesDone << " / " << m_fileCount << " files, "
					<< m_received << " / " << m_downloadSize << " bytes received, "
					<< m_updated << " / " << m_updateSize << " bytes written");
			}

			ILOG("Game is up-to-date!");
			m_model.SetReady(LauncherText::UpToDate);
		}
		catch (const updating::UpdateCancelled&)
		{
			ILOG("Update cancelled");
		}
		catch (const updating::SourceUnavailableError& ex)
		{
			ELOG(ex.what());
			m_model.SetFailed(LauncherText::ServerUnreachable);
			m_model.SetNotice(LauncherText::ServerUnreachableHint);
		}
		catch (const std::exception& ex)
		{
			ELOG(ex.what());
			m_model.SetFailed({ LauncherText::UpdateFailed, { ex.what() } });
		}

		Finish();
	}
}
