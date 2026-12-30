// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"

#include <filesystem>
#include <optional>

namespace mmo
{
	/// @brief How much two pictures differ.
	struct PictureDifference final
	{
		/// False if the pictures have different sizes; they are not compared any further then.
		bool sameSize = false;

		/// Share of the pixels that differ visibly, 0 to 1.
		double changed = 1.0;
	};

	/// @brief Largest difference of a colour channel that still counts as the same colour.
	constexpr int32 PictureNoiseLevel = 8;

	/// @brief Compares two images of the same size with four bytes per pixel. The alpha channel is ignored.
	/// @return Share of the pixels in which a channel differs by more than PictureNoiseLevel.
	double ComparePixels(const uint8* a, const uint8* b, size_t pixelCount);

	/// @brief Compares two picture files.
	/// @return The difference, or nothing if a file cannot be read.
	std::optional<PictureDifference> ComparePictures(const std::filesystem::path& a, const std::filesystem::path& b);
}
