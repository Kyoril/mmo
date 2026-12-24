-- Hourly town bells, once through the whole chain:
--
--   GM settime to a full hour (realm TimeOfDayManager -> world node -> WorldInstance::SetTimeOfDay)
--     -> HourChime sees the first minute of an hour -> OnHourOfDay instance trigger of map 0
--     -> PlaySound action: SoundEntry 263 at the town square, once per hour on a 12-hour clock.
--
-- When and how often it strikes is held by src/tests/game_tests/test_hour_chime.cpp.
-- The time of day is realm state that outlives this scenario, so it is always reset at the end.

local BELL_SOUND = 263
local STRIKE_INTERVAL_MS = 3500

-- Oakenshire town square (a guard spawn); the trigger rings from (295, 5, 570) with radius 220.
local function GoToOakenshire()
	GM.Worldport(0, 271.6, 1.5, 562.0, 0)
	Sleep(1000)
end

GoToOakenshire()

-- 14:00 strikes twice, with the interval between the two.
ClearHeardSounds()
GM.SetTimeOfDay("14:00", 1)
Assert(WaitUntil(function() return SoundCount(BELL_SOUND) >= 1 end, 10000, "first strike"),
	"setting the time to 14:00 should strike the bell right away")
Assert(SoundCount(BELL_SOUND) == 1, "the second strike must wait for the interval, heard " .. SoundCount(BELL_SOUND))
Assert(WaitUntil(function() return SoundCount(BELL_SOUND) >= 2 end, STRIKE_INTERVAL_MS + 2000, "second strike"),
	"14:00 should strike a second time")
Sleep(STRIKE_INTERVAL_MS + 1500)
Assert(SoundCount(BELL_SOUND) == 2, "14:00 should strike exactly twice, heard " .. SoundCount(BELL_SOUND))
Assert(SoundSource(BELL_SOUND) == "0x0", "the bell is a positional sound, not a unit's")
Log("14:00 struck twice")

GM.ResetTimeOfDay(1)
Log("Hourly bells verified")
