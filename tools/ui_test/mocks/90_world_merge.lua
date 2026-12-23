-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
--
-- The notice that this world is merged with another one (WorldMergeClient). The time stands still.

UiTest.data.worldMerge = { seconds = -1, pending = false }

function GetWorldMergeTime() return UiTest.data.worldMerge.seconds end
function IsWorldSwitchPending() return UiTest.data.worldMerge.pending end

function SwitchWorldNow()
	print("SwitchWorldNow")
	UiTest.data.worldMerge.pending = true
	UiTest.FireEvent("WORLD_MERGE_CHANGED")
end
