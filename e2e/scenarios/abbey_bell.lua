-- e2e-timeout: 180
--
-- The bell of the ruined abbey strikes the evening hours, 20:00 to midnight, a minute late and once too often:
-- 20:00 is nine strikes. See docs/world/bible.md, section 3.9, and town_hourly_bells.lua for the mechanism.
--
-- The time of day is realm state that outlives this scenario. It is reset before anything is asserted.

local BELL_SOUND = 263
local STRIKES = 9

GM.Godmode(true)
GM.Worldport(0, 118.0, 31.0, 346.0, 0)
Sleep(1000)

GM.SetTimeOfDay("19:59:55", 1)
ClearHeardSounds()
Sleep(45000)
local heardOnTheHour = SoundCount(BELL_SOUND)
local struck = WaitUntil(function() return SoundCount(BELL_SOUND) >= STRIKES end, 70000, "nine strikes")
Sleep(8000)
local heardInTheEnd = SoundCount(BELL_SOUND)
GM.ResetTimeOfDay(1)

Assert(heardOnTheHour == 0, "the abbey bell should be late, 40 s after the hour it had struck " .. heardOnTheHour)
Assert(struck and heardInTheEnd == STRIKES, "20:00 should be nine strikes at the abbey, heard " .. heardInTheEnd)
Log("The abbey bell struck late and once too often")

GM.Godmode(false)
