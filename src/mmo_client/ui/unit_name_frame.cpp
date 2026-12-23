// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "unit_name_frame.h"

#include "frame_ui/font_mgr.h"
#include "frame_ui/frame_mgr.h"
#include "frame_ui/geometry_buffer.h"
#include "game_client/game_unit_c.h"
#include "scene_graph/camera.h"

#include <algorithm>
#include <cmath>

namespace mmo
{
	namespace
	{
		/// Theme font map whose font file the unit name uses, so the name matches the font of the
		/// nameplates of the active theme.
		constexpr const char* UnitNameFontMapName = "NameplateFont";

		/// Used when the theme defines no nameplate font.
		constexpr const char* FallbackFontFile = "Fonts/FRIZQT__.TTF";

		/// Font size in UI units. The UI is laid out for 3840x2160, so this is 24 pixels at
		/// 1920x1080 - the size the name had when it was drawn in the 3D scene.
		constexpr float FontSize = 48.0f;

		/// Up close the name never gets smaller than this many pixels, however small the window.
		constexpr float MinFontPixelSize = 20.0f;

		/// Up to this distance (world units) from the camera the name has its full size. Farther
		/// away it shrinks with the distance, so a far target's name does not dwarf the target.
		constexpr float FullSizeDistance = 15.0f;

		/// The smallest fraction of its full size the name shrinks to with distance.
		constexpr float MinDistanceScale = 0.5f;

		/// Glyphs are rasterized at a multiple of this many pixels at or just above the size the
		/// name is drawn at, and scaled down the small rest. The drawn size follows the distance
		/// without steps, the glyphs are never scaled up, and zooming does not rasterize a new font
		/// for every pixel size.
		constexpr float RasterSizeStep = 4.0f;

		/// Outline width in UI units. The dark outline keeps the colored text readable on any
		/// background (bright sky, snow, fog).
		constexpr float OutlineWidth = 2.5f;

		/// UI units between the bottom of the text block and the name anchor above the head.
		constexpr float AnchorMargin = 4.0f;

		/// Full (close-up) pixel size of the name.
		float GetFullPixelSize(const float textScale)
		{
			return std::round(std::max(MinFontPixelSize, FontSize * textScale));
		}

		/// Pixel size of a name at the given distance from the camera, without any rounding.
		float GetNamePixelSize(const float fullSize, const float distance)
		{
			const float distanceScale = distance > FullSizeDistance
				? std::max(MinDistanceScale, FullSizeDistance / distance)
				: 1.0f;
			return fullSize * distanceScale;
		}
	}

	UnitNameFrame::UnitNameFrame(Camera& camera)
		: Frame("Frame", "UnitNameFrame")
		, m_camera(&camera)
	{
		SetClickable(false);
		SetEnabled(false);
		SetVisible(false);
	}

	void UnitNameFrame::EnsureFont(const float pixelSize)
	{
		if (m_unitFont && pixelSize == m_fontPixelSize)
		{
			return;
		}

		String fontFile = FallbackFontFile;
		if (const auto* fontMap = FrameManager::Get().GetFontMap(UnitNameFontMapName))
		{
			fontFile = fontMap->FontFile;
		}

		// Rasterize the glyphs close to their final pixel size. Drawing a base-size font scaled by
		// the text scale would resample every glyph and blur it again.
		const float outline = std::max(1.0f, std::round(OutlineWidth * pixelSize / FontSize));
		m_unitFont = FontManager::Get().CreateOrRetrieve(fontFile, pixelSize, outline, 1.0f, 1.0f);
		m_fontPixelSize = pixelSize;
	}

	void UnitNameFrame::Animate(GameUnitC* unit)
	{
		Vector3 worldPosition;
		if (!unit || !m_camera || !unit->IsUnitNameVisible() || !unit->GetUnitNameWorldPosition(worldPosition))
		{
			SetVisible(false);
			return;
		}

		const Vector3 cameraToName = worldPosition - m_camera->GetDerivedPosition();
		if (cameraToName.Dot(m_camera->GetDerivedDirection()) <= 0.0f)
		{
			SetVisible(false);
			return;
		}

		float normalizedX = 0.0f;
		float normalizedY = 0.0f;
		m_camera->GetNormalizedScreenPosition(worldPosition, normalizedX, normalizedY);
		if (normalizedX < 0.0f || normalizedX > 1.0f || normalizedY < 0.0f || normalizedY > 1.0f)
		{
			SetVisible(false);
			return;
		}

		const float fullSize = GetFullPixelSize(FrameManager::Get().GetTextScale());
		const float pixelSize = GetNamePixelSize(fullSize, cameraToName.GetLength());
		const float rasterSize = std::min(fullSize, std::ceil(pixelSize / RasterSizeStep) * RasterSizeStep);
		EnsureFont(rasterSize);
		if (!m_unitFont)
		{
			SetVisible(false);
			return;
		}

		bool changed = false;

		const float drawScale = std::min(1.0f, pixelSize / rasterSize);
		if (std::abs(drawScale - m_drawScale) > 0.0005f || m_unitFont != m_drawnFont)
		{
			m_drawScale = drawScale;
			m_drawnFont = m_unitFont;
			changed = true;
		}

		const String& text = unit->GetUnitNameText();
		if (text != m_lastText)
		{
			m_lastText = text;
			m_lines.clear();

			size_t start = 0;
			while (start <= text.size())
			{
				const size_t end = text.find('\n', start);
				m_lines.push_back(text.substr(start, end == String::npos ? String::npos : end - start));
				if (end == String::npos)
				{
					break;
				}
				start = end + 1;
			}

			changed = true;
		}

		const Color color = unit->GetUnitNameColor();
		if (color != m_textColor)
		{
			m_textColor = color;
			changed = true;
		}

		// The frame fills the nameplate layer, which covers the world viewport the camera
		// projects into, so normalized positions map straight onto the frame rectangle.
		const Rect frameRect = GetAbsoluteFrameRect();
		if (frameRect.GetWidth() <= 0.0f || frameRect.GetHeight() <= 0.0f)
		{
			SetVisible(false);
			return;
		}

		const Point anchor(
			std::round(frameRect.left + normalizedX * frameRect.GetWidth()),
			std::round(frameRect.top + normalizedY * frameRect.GetHeight()));
		if (anchor != m_anchorPixel)
		{
			m_anchorPixel = anchor;
			changed = true;
		}

		if (changed || !IsVisible())
		{
			Invalidate(false);
		}

		SetVisible(true);
	}

	float UnitNameFrame::GetTextTopPixel() const
	{
		const float lineHeight = m_unitFont->GetHeight(m_drawScale);
		const float margin = std::round(AnchorMargin * FrameManager::Get().GetTextScale());
		return m_anchorPixel.y - margin - lineHeight * static_cast<float>(m_lines.size());
	}

	std::optional<float> UnitNameFrame::GetVisibleTextTop()
	{
		if (!IsVisible() || !m_unitFont || m_lines.empty())
		{
			return std::nullopt;
		}

		return (GetTextTopPixel() - GetAbsoluteFrameRect().top) / FrameManager::Get().GetUIScale().y;
	}

	void UnitNameFrame::PopulateGeometryBuffer()
	{
		if (!m_unitFont || m_lines.empty())
		{
			return;
		}

		const float lineHeight = m_unitFont->GetHeight(m_drawScale);
		const argb_t color = Color(m_textColor.GetRed(), m_textColor.GetGreen(), m_textColor.GetBlue(), m_textColor.GetAlpha() * GetOpacity(true)).GetARGB();

		// Lines stack upwards from the anchor, every line centered on it. Line starts are whole
		// pixels; at full size the glyphs map 1:1 onto screen pixels.
		float top = GetTextTopPixel();
		for (const String& line : m_lines)
		{
			const float lineWidth = m_unitFont->GetTextWidth(line, m_drawScale);
			const Point position(std::round(m_anchorPixel.x - lineWidth * 0.5f), std::round(top));
			m_unitFont->DrawText(line, position, GetGeometryBuffer(), m_drawScale, color);
			top += lineHeight;
		}
	}
}
