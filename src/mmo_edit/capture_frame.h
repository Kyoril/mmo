// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"

#include <vector>

namespace mmo
{
	class DeferredRenderer;

	/// @brief Copies the final picture of the renderer into a part of an RGBA picture.
	/// @param width Width of the renderer's picture.
	/// @param height Height of the renderer's picture.
	/// @param sheet The picture to copy into, four bytes per pixel.
	/// @param sheetWidth Width of that picture.
	/// @param left Where the copy starts.
	/// @param top Where the copy starts.
	/// @return false if the renderer's picture has an unexpected format.
	[[nodiscard]] bool CopyFinalPicture(DeferredRenderer& renderer, uint32 width, uint32 height, std::vector<uint8>& sheet, uint32 sheetWidth, uint32 left, uint32 top);
}
