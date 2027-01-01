// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "graphics_presets.h"

#include "console/console.h"
#include "console/console_var.h"

#include "base/signal.h"
#include "graphics/graphics_device.h"
#include "log/default_log_levels.h"

#include <algorithm>
#include <array>

namespace mmo
{
	namespace
	{
		using PresetTable = std::vector<std::pair<std::string, std::string>>;

		/// Every value must be spelled exactly like the matching item in the options screen
		/// (OptionsFrame.lua), so the dropdowns show the applied value instead of falling back.
		/// The steps were measured on an integrated Radeon 890M at 1920x1200 in and around Haven, the most
		/// demanding place (docs/client-performance.md): Low and Medium hold about 60 fps there with dynamic
		/// resolution (gxTargetFpsEnabled). The render scale is deliberately not part of any preset; it is
		/// the player's separate sharpness/speed choice.
		const std::array<PresetTable, GraphicsPresets::PresetCount> s_presets =
		{
			// Low
			PresetTable{
				{ "RenderShadows", "1" },
				{ "ShadowTextureSize", "1" },
				{ "ShadowQuality", "0" },
				{ "gxShadowDistance", "100" },
				{ "gxContactShadows", "0" },
				{ "gxContactShadowQuality", "0" },
				{ "gxSsao", "1" },
				{ "gxSsaoQuality", "0" },
				{ "gxSsaoHalfRes", "1" },
				{ "gxAtmosphereQuality", "1" },
				{ "gxBloomQuality", "1" },
				{ "gxParticleDensity", "0.4" },
				{ "gxParticleDensityOthers", "0.4" },
				{ "ViewDistance", "250" },
				{ "gxPropDistance", "0.6" },
				{ "FoliageEnabled", "1" },
				{ "FoliageDensity", "0.25" },
				{ "TerrainFarRadius", "2" },
				{ "gxAnisotropy", "2" },
				{ "gxDepthPrepass", "1" },
			},
			// Medium
			PresetTable{
				{ "RenderShadows", "1" },
				{ "ShadowTextureSize", "1" },
				{ "ShadowQuality", "1" },
				{ "gxShadowDistance", "150" },
				{ "gxContactShadows", "1" },
				{ "gxContactShadowQuality", "0" },
				{ "gxSsao", "1" },
				{ "gxSsaoQuality", "1" },
				{ "gxSsaoHalfRes", "1" },
				{ "gxAtmosphereQuality", "2" },
				{ "gxBloomQuality", "1" },
				{ "gxParticleDensity", "0.6" },
				{ "gxParticleDensityOthers", "0.6" },
				{ "ViewDistance", "400" },
				{ "gxPropDistance", "0.8" },
				{ "FoliageEnabled", "1" },
				{ "FoliageDensity", "0.5" },
				{ "TerrainFarRadius", "3" },
				{ "gxAnisotropy", "4" },
				{ "gxDepthPrepass", "1" },
			},
			// High
			PresetTable{
				{ "RenderShadows", "1" },
				{ "ShadowTextureSize", "2" },
				{ "ShadowQuality", "2" },
				{ "gxShadowDistance", "250" },
				{ "gxContactShadows", "1" },
				{ "gxContactShadowQuality", "1" },
				{ "gxSsao", "1" },
				{ "gxSsaoQuality", "2" },
				{ "gxSsaoHalfRes", "1" },
				{ "gxAtmosphereQuality", "3" },
				{ "gxBloomQuality", "2" },
				{ "gxParticleDensity", "0.8" },
				{ "gxParticleDensityOthers", "0.8" },
				{ "ViewDistance", "600" },
				{ "gxPropDistance", "1.0" },
				{ "FoliageEnabled", "1" },
				{ "FoliageDensity", "0.75" },
				{ "TerrainFarRadius", "4" },
				{ "gxAnisotropy", "8" },
				{ "gxDepthPrepass", "1" },
			},
			// Ultra: High's shadow map size and half-resolution SSAO. 4096 shadow maps over a forest canopy
			// and full-resolution SSAO cost 7 ms per frame at 2560x1440 on an RTX 2080 Ti (14.3 -> 7.7 ms)
			// for little visible gain: the AO is blurred anyway and 2048 still matches screen density.
			PresetTable{
				{ "RenderShadows", "1" },
				{ "ShadowTextureSize", "2" },
				{ "ShadowQuality", "2" },
				{ "gxShadowDistance", "400" },
				{ "gxContactShadows", "1" },
				{ "gxContactShadowQuality", "2" },
				{ "gxSsao", "1" },
				{ "gxSsaoQuality", "2" },
				{ "gxSsaoHalfRes", "1" },
				{ "gxAtmosphereQuality", "4" },
				{ "gxBloomQuality", "2" },
				{ "gxParticleDensity", "1.0" },
				{ "gxParticleDensityOthers", "1.0" },
				{ "ViewDistance", "100000" },
				{ "gxPropDistance", "1.5" },
				{ "FoliageEnabled", "1" },
				{ "FoliageDensity", "1.0" },
				{ "TerrainFarRadius", "6" },
				{ "gxAnisotropy", "16" },
				{ "gxDepthPrepass", "1" },
			},
		};

		ConsoleVar* s_qualityVar = nullptr;
		scoped_connection s_qualityChanged;

		/// Parses a preset index, or returns -1 for "custom" and anything else that is not one.
		int ParsePreset(const std::string& value)
		{
			if (value.size() == 1 && value[0] >= '0' && value[0] < '0' + GraphicsPresets::PresetCount)
			{
				return value[0] - '0';
			}

			return -1;
		}
	}

	void GraphicsPresets::Initialize()
	{
		s_qualityVar = ConsoleVarMgr::RegisterConsoleVar("gxQuality",
			"Overall graphics quality: 0 = Low, 1 = Medium, 2 = High, 3 = Ultra. Setting it adjusts all graphics settings; \"custom\" keeps them as they are.",
			"custom");

		s_qualityChanged = s_qualityVar->Changed.connect([](ConsoleVar& var, const std::string&)
		{
			ApplyPreset(ParsePreset(var.GetStringValue()));
		});

		// Nothing has been saved yet, so start with what the hardware can handle instead of the defaults.
		if (Console::IsFirstLaunch())
		{
			const int preset = GetRecommendedPreset();
			ILOG("First launch: using the recommended graphics quality preset " << preset);
			s_qualityVar->Set(std::to_string(preset));
		}
		else
		{
			// Changing any preset setting switches the quality to "custom", so a saved preset means "use
			// that preset". Apply it again: the config holds the values the preset had when it was saved,
			// and a client whose preset tables changed since must not keep the old ones.
			ApplyPreset(ParsePreset(s_qualityVar->GetStringValue()));
		}
	}

	void GraphicsPresets::Destroy()
	{
		s_qualityChanged.disconnect();
		s_qualityVar = nullptr;
	}

	const std::vector<std::pair<std::string, std::string>>& GraphicsPresets::GetPresetValues(const int preset)
	{
		return s_presets[static_cast<size_t>(std::clamp(preset, 0, PresetCount - 1))];
	}

	void GraphicsPresets::ApplyPreset(const int preset)
	{
		if (preset < 0 || preset >= PresetCount)
		{
			return;
		}

		ILOG("Applying graphics quality preset " << preset);

		for (const auto& [name, value] : GetPresetValues(preset))
		{
			// Settings owned by the world state only exist while in the world. Creating them here
			// is what the config file does as well: the owner picks up the value when it registers.
			if (ConsoleVar* var = ConsoleVarMgr::FindConsoleVar(name, true))
			{
				if (var->GetStringValue() != value)
				{
					var->Set(value);
				}
			}
			else
			{
				ConsoleVarMgr::RegisterConsoleVar(name, "", value);
			}
		}
	}

	int GraphicsPresets::GetRecommendedPreset()
	{
		if (!GraphicsDevice::HasInstance())
		{
			return graphics_preset::Medium;
		}

		const GraphicsDevice& device = GraphicsDevice::Get();

		// Judge by the monitor the game is shown on: the render cost follows its pixel count.
		const std::vector<DisplayMonitor> monitors = device.GetDisplayMonitors();
		const ConsoleVar* monitorVar = ConsoleVarMgr::FindConsoleVar("gxMonitor");
		size_t monitorIndex = monitorVar ? static_cast<size_t>(std::max(0, monitorVar->GetIntValue())) : 0;
		if (monitorIndex >= monitors.size())
		{
			monitorIndex = 0;
		}

		const uint32 width = monitors.empty() ? 1920 : monitors[monitorIndex].width;
		const uint32 height = monitors.empty() ? 1080 : monitors[monitorIndex].height;
		return RecommendGraphicsPreset(device.GetGpuInfo(), width, height);
	}
}