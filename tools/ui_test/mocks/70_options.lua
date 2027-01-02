-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
--
-- Display and hardware API behind the options dialog (Interface/SharedUI/OptionsFrame.lua), which the
-- GameUI and the GlueUI both show. Shapes as the client returns them; scenarios may replace any of it.

UiTest.data.display = {
	monitors = { { name = "Primary Monitor", width = 2560, height = 1440, primary = true } },
	resolutions = { { width = 1920, height = 1080, label = "1920x1080" }, { width = 2560, height = 1440, label = "2560x1440" } },
	hardware = { gpu = "NVIDIA GeForce RTX 2080 Ti", videoMemoryMB = 11264, integrated = false, recommendedQuality = 2, dynamicResolution = true },
}

function GetDisplayMonitors() return UiTest.data.display.monitors end
function GetScreenResolutions() return UiTest.data.display.resolutions end
function GetGraphicsHardwareInfo() return UiTest.data.display.hardware end
function GetGraphicsPresetValues() return {} end
function GetKeyBindings() return {} end

-- The settings a fresh client starts with, as far as the first page of the dialog and the HUD use them.
for name, value in pairs({
	gxMonitor = "0", gxWindow = "0", gxResolution = "2560x1440", gxRenderScale = "1.0", gxUpscaleFilter = "3",
	gxVSync = "1", gxMaxFpsEnabled = "0", gxMaxFps = "144", gxMaxFpsBkEnabled = "1", gxMaxFpsBk = "30",
	gxTargetFpsEnabled = "1", gxTargetFps = "60", gxQuality = "2", SoundEnabled = "1", MasterVolume = "1.0",
	ShowTargetOfTarget = "1",
	PerformanceDisplay = "0", PerformanceShowFps = "1", PerformanceShowLatency = "1", PerformanceShowTraffic = "1",
}) do
	UiTest.data.cvars[name] = value
end
