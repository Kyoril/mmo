// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "picture_compare.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include "stb_image/stb_image.h"

#include <cstdlib>
#include <fstream>
#include <iterator>
#include <memory>
#include <vector>

namespace mmo
{
	namespace
	{
		struct Picture
		{
			int32 width = 0;
			int32 height = 0;
			std::unique_ptr<stbi_uc, void (*)(void*)> pixels{ nullptr, stbi_image_free };
		};

		Picture LoadPicture(const std::filesystem::path& path)
		{
			std::ifstream file(path, std::ios::binary);
			const std::vector<char> bytes{ std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };

			Picture picture;
			int channels = 0;
			picture.pixels.reset(stbi_load_from_memory(reinterpret_cast<const stbi_uc*>(bytes.data()), static_cast<int>(bytes.size()),
				&picture.width, &picture.height, &channels, 4));
			return picture;
		}
	}

	double ComparePixels(const uint8* a, const uint8* b, const size_t pixelCount)
	{
		if (pixelCount == 0)
		{
			return 0.0;
		}

		size_t changed = 0;
		for (size_t i = 0; i < pixelCount * 4; i += 4)
		{
			if (std::abs(a[i] - b[i]) > PictureNoiseLevel || std::abs(a[i + 1] - b[i + 1]) > PictureNoiseLevel || std::abs(a[i + 2] - b[i + 2]) > PictureNoiseLevel)
			{
				++changed;
			}
		}
		return static_cast<double>(changed) / static_cast<double>(pixelCount);
	}

	std::optional<PictureDifference> ComparePictures(const std::filesystem::path& a, const std::filesystem::path& b)
	{
		const Picture first = LoadPicture(a);
		const Picture second = LoadPicture(b);
		if (!first.pixels || !second.pixels)
		{
			return std::nullopt;
		}

		PictureDifference result;
		if (first.width == second.width && first.height == second.height)
		{
			result.sameSize = true;
			result.changed = ComparePixels(first.pixels.get(), second.pixels.get(), static_cast<size_t>(first.width) * first.height);
		}
		return result;
	}
}
