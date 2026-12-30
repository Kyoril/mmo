// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "capture_frame.h"

#include "deferred_shading/deferred_renderer.h"
#include "editors/world_editor/page_bake_utils.h"
#include "graphics/graphics_device.h"
#include "graphics/render_texture.h"
#include "log/default_log_levels.h"

#include <algorithm>
#include <cmath>
#include <memory>

namespace mmo
{
	bool CopyFinalPicture(DeferredRenderer& renderer, const uint32 width, const uint32 height, std::vector<uint8>& sheet,
		const uint32 sheetWidth, const uint32 left, const uint32 top)
	{
		const auto target = std::dynamic_pointer_cast<RenderTexture>(renderer.GetFinalRenderTarget());
		std::vector<uint16> halfPixels(static_cast<size_t>(width) * height * 4);
		if (!target || target->GetColorFormat() != PixelFormat::R16G16B16A16
			|| target->GetPixelDataSize() != halfPixels.size() * sizeof(uint16))
		{
			ELOG("Capture: unexpected final render target");
			return false;
		}

		GraphicsDevice::Get().FlushCommands();
		target->CopyPixelDataTo(reinterpret_cast<uint8*>(halfPixels.data()));

		for (uint32 y = 0; y < height; ++y)
		{
			for (uint32 x = 0; x < width; ++x)
			{
				const uint16* source = &halfPixels[(static_cast<size_t>(y) * width + x) * 4];
				uint8* destination = &sheet[(static_cast<size_t>(top + y) * sheetWidth + left + x) * 4];
				for (int channel = 0; channel < 3; ++channel)
				{
					const float value = std::clamp(page_bake::HalfToFloat(source[channel]), 0.0f, 1.0f);
					destination[channel] = static_cast<uint8>(std::lround(value * 255.0f));
				}
				destination[3] = 255;
			}
		}

		return true;
	}
}
