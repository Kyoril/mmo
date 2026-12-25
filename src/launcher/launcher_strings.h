// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/localization.h"

#include <optional>
#include <string>
#include <vector>

namespace mmo
{
	/// Every text of the launcher itself. The texts are in launcher_strings.cpp, in the same order.
	///
	/// They are compiled in rather than read from the game's Localization.txt because the launcher runs
	/// before the game data has been downloaded.
	enum class LauncherText
	{
		TabHome,
		TabNews,
		TabPatchNotes,
		TabSettings,
		HeroTitle,
		HeroSubtitle,
		Play,
		DownloadPaused,
		Paused,
		Transfer,
		LatestUpdate,
		ReadFullPatchNotes,
		BackToNews,
		LatestNews,
		NewsSubtitle,
		ReadArticle,
		Previous,
		Next,
		Newer,
		Older,
		SettingsSubtitle,
		Installation,
		OpenGameFolder,
		RepairFiles,
		RepairFilesHint,
		RepairBusy,
		Language,
		LanguageHint,
		LanguageSaveFailed,
		LauncherBehavior,
		KeepOpen,
		OpenLogs,
		Saved,
		SaveChanges,
		Cancel,
		SaveFailed,
		ChooseLanguage,
		ChooseLanguageHint,
		Continue,
		CheckingGameFiles,
		CheckingLocalFiles,
		CheckingForUpdates,
		Connecting,
		Updating,
		Downloading,
		DownloadingWithSize,
		MeasuringSpeed,
		ConnectionRetry,
		UpdatingLauncher,
		UpToDate,
		UpdateFailed,
		UnknownUpdateError,
		ServerUnreachable,
		ServerUnreachableHint,
		PreviewMode,
		Kilobytes,
		Megabytes,
		Gigabytes,
		Terabytes,
		PerSecond,
		HourSuffix,
		MinuteSuffix,
		SecondSuffix,
		DecimalSeparator,
		ErrorTitle,
		LaunchFailed,
		WindowFailed,
		MenuAbout,
		MenuHide,
		MenuHideOthers,
		MenuShowAll,
		MenuQuit,
		MenuWindow,
		MenuMinimize,
		MenuClose,
		MacCannotStartTitle,
		MacMoveToApplications,
		MacRestartFromApplications,
		MacInstallFirstTitle,
		MacInstallFirst,
		EmbeddedNews,
		EmbeddedPatchNotes,
		Count
	};

	/// Changes the language of all launcher texts. UI thread only; every thread may read texts.
	void SetLauncherLanguage(LocaleIndex language);
	/// The current language of the launcher texts.
	LocaleIndex GetLauncherLanguage();

	/// Returns a text in the given language. Languages the game does not ship get English.
	const char* GetLauncherText(LauncherText id, LocaleIndex language);
	/// Returns a text in the launcher's current language.
	const char* Tr(LauncherText id);
	/// Returns a text in the launcher's current language with {0}, {1}, ... replaced by `arguments`.
	std::string Tr(LauncherText id, const std::vector<std::string>& arguments);

	/// A language's own name, the same in every language.
	const char* GetLanguageName(LocaleIndex language);

	/// A text that is resolved when it is drawn, so that a status set by the updater follows a later
	/// change of the language. Plain strings are shown as they are.
	class LocalizedText
	{
	public:
		LocalizedText() = default;
		LocalizedText(std::string text) : m_text(std::move(text)) {}
		LocalizedText(const char* text) : m_text(text) {}
		LocalizedText(const LauncherText id, std::vector<std::string> arguments = {})
			: m_id(id), m_arguments(std::move(arguments)) {}

		/// The text in the launcher's current language.
		std::string Resolve() const { return m_id ? Tr(*m_id, m_arguments) : m_text; }

	private:
		std::optional<LauncherText> m_id;
		std::vector<std::string> m_arguments;
		std::string m_text;
	};
}
