// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/localization.h"

#include <optional>
#include <string>

namespace mmo
{
	/// Everything the portable UI needs from the operating system.
	///
	/// This is one of only three seams between the launcher's portable code and a
	/// platform: this interface, LoadResourceBlob, and handing the canvas a pixel
	/// buffer. Keeping it this small is what makes a second platform a new shim
	/// rather than a rewrite.
	class IPlatformHost
	{
	public:
		virtual ~IPlatformHost() = default;

		/// Starts the game and closes the launcher on success. Reports failure to the
		/// user itself.
		virtual void LaunchGame() = 0;

		/// Directory used by both updates and the game executable.
		virtual std::string GetGameDirectory() const
		{
			return ".";
		}
		/// Reads the persisted launcher behavior.
		virtual bool GetKeepOpen() const
		{
			return false;
		}
		/// Persists launcher behavior. Returns false on write failure.
		virtual bool SaveKeepOpen(bool keepOpen)
		{
			return false;
		}
		/// The language chosen for the game, or nothing on the very first start.
		virtual std::optional<LocaleIndex> GetLanguage() const
		{
			return LocaleIndex::enUS;
		}
		/// Stores the language where the game reads it. Returns false on write failure.
		virtual bool SaveLanguage(LocaleIndex language)
		{
			return false;
		}
		/// Opens the installation folder in the platform file browser.
		virtual void OpenGameDirectory()
		{
		}
		/// Opens the existing launcher log folder.
		virtual void OpenLogDirectory()
		{
		}
		/// Rechecks and repairs the installation when the updater is idle.
		virtual bool RepairGame()
		{
			return false;
		}

		virtual void Minimize() = 0;
		/// Changes download pause state. Returns false when unavailable.
		virtual bool SetDownloadPaused(bool paused)
		{
			return false;
		}
		virtual void Close() = 0;

		/// A blocking, modal message. Used only for terminal conditions.
		virtual void ShowMessage(const std::string& title, const std::string& body) = 0;
	};
}
