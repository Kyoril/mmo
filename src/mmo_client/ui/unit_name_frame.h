// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "frame_ui/font.h"
#include "frame_ui/frame.h"
#include "base/color.h"

#include <optional>
#include <vector>

namespace mmo
{
	class Camera;
	class GameUnitC;

	/// Draws the name (and subtitle or guild line) of the selected unit above its head.
	///
	/// Up close the name has a fixed size; farther away it shrinks with the distance, down to
	/// half its size, smoothly and without steps.
	///
	/// The text is drawn by the UI at native resolution instead of as a quad in the 3D scene,
	/// so it stays sharp regardless of render scale, upscaling and sharpening. The glyphs are
	/// rasterized at or just above the on-screen pixel size, so they are never scaled up and up
	/// close (full size) are drawn 1:1 onto screen pixels.
	///
	/// The frame is not clickable: clicks pass through to the world below.
	class UnitNameFrame final : public Frame
	{
	public:
		/// Creates the (initially hidden) name frame.
		explicit UnitNameFrame(Camera& camera);

	public:
		/// Shows the name of the given unit above its head, or hides the frame if the unit
		/// is null, has no visible name or its name anchor is off screen.
		void Animate(GameUnitC* unit);

		/// Gets the top edge of the drawn name in ui units, relative to this frame.
		/// @returns nullopt if no name is shown.
		[[nodiscard]] std::optional<float> GetVisibleTextTop();

	protected:
		void PopulateGeometryBuffer() override;

	private:
		/// Makes sure m_unitFont is rasterized at the given pixel size.
		void EnsureFont(float pixelSize);

		/// Gets the screen pixel position of the top of the text block. Needs a font.
		[[nodiscard]] float GetTextTopPixel() const;

	private:
		Camera* m_camera = nullptr;

		/// Font rasterized at, or a little above, the drawn pixel size.
		FontPtr m_unitFont;

		/// Pixel size m_unitFont was created for.
		float m_fontPixelSize = 0.0f;

		/// Name text split into lines.
		std::vector<String> m_lines;

		/// Scale the glyphs of m_unitFont are drawn at (at most 1: glyphs are only scaled down).
		float m_drawScale = 1.0f;

		/// Font the current geometry was built with.
		FontPtr m_drawnFont;

		/// The name text m_lines was built from.
		String m_lastText;

		/// Text color (reaction color of the unit).
		Color m_textColor = Color::White;

		/// Screen pixel position of the bottom center of the text block.
		Point m_anchorPixel;
	};
}
