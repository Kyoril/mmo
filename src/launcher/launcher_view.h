// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "bitmap.h"
#include "launcher_model.h"
#include "launcher_content.h"
#include "launcher_content_service.h"
#include <array>
#include <vector>
#include "platform_host.h"
#include "text_renderer.h"
#include "widget.h"

#include "base/typedefs.h"
#include "base/non_copyable.h"

#include <memory>
#include <unordered_map>

namespace mmo
{
	class Canvas;

	/// Owns the launcher's widgets, fonts and decoded art, and draws a frame.
	///
	/// Everything here is portable: it is handed a Canvas over whatever buffer the
	/// platform owns and never learns what that buffer is.
	class LauncherView final : public NonCopyable
	{
	public:
		explicit LauncherView(IPlatformHost& host);

		/// Decodes the embedded art and builds the fonts for `dpiScale`.
		/// Returns false if a required asset is missing.
		bool Initialize(float dpiScale);

		/// Rebuilds everything that depends on the scale: fonts, the pre-scaled splash
		/// and the cached background. Cheap enough to call on every DPI change.
		void SetDpiScale(float dpiScale);
		float GetDpiScale() const { return m_dpiScale; }

		/// Applies the latest state from the model.
		void ApplySnapshot(const UpdateSnapshot& snapshot);
		/// Applies an immutable remote-content snapshot on the UI thread.
		void ApplyRemoteContent(std::shared_ptr<const RemoteLauncherContent> content);

		/// Advances animations. Returns true if anything moved and a repaint is needed.
		bool Tick(float deltaSeconds);

		/// Composites a frame. `canvas` must be the physical surface size.
		void Render(Canvas& canvas);

		/// True if the point is in the draggable caption strip, which excludes the
		/// titlebar buttons so that clicking those does not start a window drag.
		bool HitTestCaption(const Point& logical) const;

		/// Scrolls the current article or list in logical pixels.
		void OnScroll(int32 delta);
		/// Moves keyboard focus, activates it, or scrolls the current page.
		void OnKey(int32 key, bool shift);

		/// True when an enabled control occupies the logical point.
		bool HasControlAt(const Point& logical);
		void OnMouseMove(const Point& logical);
		void OnMouseLeave();
		void OnMouseDown(const Point& logical);
		void OnMouseUp(const Point& logical);

		/// True if a repaint is pending because state changed outside of Tick.
		bool IsDirty() const { return m_dirty; }

		int32 Scale(int32 logical) const;
		Rect Scale(const Rect& logical) const;
		Insets Scale(const Insets& logical) const;

	private:
	  enum class Page
	  {
		  Home,
		  News,
		  PatchNotes,
		  Settings,
		  /// The question for the language on the very first start. Has no tab, and nothing else can be
		  /// used until it is answered.
		  Language
	  };
	  void SelectPage(Page page);

	  /// Switches the launcher to a language and redraws every text.
	  void SetLanguage(LocaleIndex language);
	  /// Stores the current language for the game and tells the user if that fails.
	  void SaveLanguage();
	  /// Sets every text that does not depend on the update state.
	  void ApplyTexts();
	  /// Fills the articles from the embedded, local and remote content in the current language.
	  void LoadContent();
	  void DrawLanguageButton(Canvas& canvas, LocaleIndex language, Rect area);
	  void BuildPageButtons();
	  std::vector<Button*> GetButtons();
	  void DrawPage(Canvas& canvas);
	  void DrawTextLine(Canvas& canvas, const std::string& text, Rect area, bool heading = false, bool gold = false, TextAlign align = TextAlign::Left);
	  void DrawPanel(Canvas& canvas, Rect area);
	  void DrawArtwork(Canvas& canvas, uint32 resourceId, Rect area, const std::string& image = {});
	  int32 DrawParagraph(Canvas& canvas, const std::string& text, Rect area, bool heading = false);
	  void DrawArticle(Canvas& canvas, const LauncherArticle& article, Rect area);

	  bool LoadAssets();
	  bool BuildFonts();

	  /// Composites the splash, scrims, vignette and panel into m_background.
	  /// Everything above that changes per frame, so this runs only on a scale change.
	  void RebuildBackground();

	  const Bitmap* GetAsset(uint32 resourceId) const;

	  /// Mattes the outer band and draws the ornate window frame over it.
	  void DrawWindowFrame(Canvas& canvas);

	  void DrawButton(Canvas& canvas, const Button& button);
	  void DrawProgress(Canvas& canvas);
	  void DrawLabel(Canvas& canvas, FontFace& face, const Label& label, const TextStyle& style);

	  Button* FindButtonAt(const Point& logical);

	  IPlatformHost& m_host;

	  float m_dpiScale = 1.0f;
	  bool m_dirty = true;

	  /// Decoded art, keyed by resource id.
	  std::unordered_map<uint32, Bitmap> m_assets;

	  /// Titlebar icons resampled once from 128x128 to their drawn size. An 8x
	  /// bilinear reduction per frame would alias badly; stb's filtered reduction
	  /// does not.
	  Bitmap m_closeIcon;
	  Bitmap m_minimizeIcon;
		Bitmap m_windowFrameScaled;
		std::array<Bitmap, 3> m_sectionIcons;

	  /// Splash + scrims + vignette + panel, composited once.
	  Bitmap m_background;
	  Bitmap m_pageCache;
	  bool m_pageDirty = true;

	  std::unique_ptr<FontFace> m_titleFont;
	  std::unique_ptr<FontFace> m_headingFont;
		std::unique_ptr<FontFace> m_sectionFont;
	  std::unique_ptr<FontFace> m_heroTitleFont;
	  std::unique_ptr<FontFace> m_heroSubtitleFont;
	  std::unique_ptr<FontFace> m_versionFont;
	  std::unique_ptr<FontFace> m_statusFont;
	  std::unique_ptr<FontFace> m_percentFont;
	  std::unique_ptr<FontFace> m_playFont;

	  LauncherContent m_content;
	  std::shared_ptr<const RemoteLauncherContent> m_remoteContent;
	  Page m_page = Page::Home;
	  std::array<Button, 4> m_navigation;
	  std::vector<Button> m_pageButtons;
	  int32 m_selectedArticle = -1;
	  int32 m_selectedPatch = 0;
	  int32 m_newsOffset = 0;
	  int32 m_patchOffset = 0;
	  int32 m_scroll = 0;
	  int32 m_maxScroll = 0;
	  int32 m_focus = -1;
	  bool m_keepOpen = false;
	  /// Changed here since the game was last started. A game that was still running then has written its
	  /// own settings over ours in the meantime, so the language is stored again before the next start.
	  bool m_languageChanged = false;
	  UpdateSnapshot m_snapshot;
	  bool m_settingsSaved = false;
	  bool m_contentRefreshed = false;
	  Button m_playButton;
	  Button m_pauseButton;
	  bool m_paused = false;
	  Button m_closeButton;
	  Button m_minimizeButton;
	  ProgressBar m_progress;
	  std::string m_downloadSizeText;
	  std::string m_downloadRateText;
	  Label m_titleLabel;
	  Label m_heroTitleLabel;
	  Label m_heroSubtitleLabel;
	  Label m_versionLabel;
	  Label m_statusLabel;
	  Label m_percentLabel;
	  Label m_noticeLabel;

	  bool m_progressIndeterminate = true;
	};
}
