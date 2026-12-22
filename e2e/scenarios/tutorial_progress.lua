-- Tutorial progress is stored per account and comes back with the next login:
--
--   client TutorialLessonCompleted / TutorialSetEnabled / TutorialReset -> realm TutorialModule
--     -> account_tutorial and account_tutorial_lessons -> TutorialState after entering the world
--
-- The E2E client applies nothing locally, so everything asserted here has been through the database.
-- The scenario resets the account first and last, so it does not depend on (or disturb) other runs.

local LESSON = 20
local OTHER_LESSON = 21

local function waitForState(what)
	Assert(WaitUntil(function() return IsTutorialStateKnown() end, 10000, "tutorial state " .. what),
		"the realm should send the tutorial state after entering the world (" .. what .. ")")
end

local function relog(what)
	-- Reconnect expects a dropped session: displace this one with a second login first.
	ExpectDisconnect()
	Assert(LoginElsewhere(15000), "second login should be accepted (" .. what .. ")")
	Assert(WaitUntil(function() return IsDisconnected() end, 15000, "session displaced"),
		"first session should be kicked (" .. what .. ")")
	Assert(Reconnect(30000), "should be able to log in again (" .. what .. ")")
	waitForState(what)
	Assert(TutorialStateCount() == 1, "the state should be sent once per login, got " .. TutorialStateCount())
end

waitForState("first login")

-- 1. A completed lesson is remembered.
ResetTutorial()
CompleteTutorialLesson(LESSON)
relog("lesson completed")
Assert(IsTutorialEnabled(), "a reset should leave the tutorial on")
Assert(IsTutorialLessonDone(LESSON), "the completed lesson should be remembered")
Assert(not IsTutorialLessonDone(OTHER_LESSON), "a lesson nobody completed should not be reported as done")
Assert(not IsTutorialIntroQuestRewarded(), "a character that never did the first quest was not rewarded for it")

-- 2. Switching the tutorial off is remembered and keeps the progress.
SetTutorialEnabled(false)
relog("switched off")
Assert(not IsTutorialEnabled(), "the tutorial should stay switched off")
Assert(IsTutorialLessonDone(LESSON), "switching the tutorial off should not forget what was learned")

-- 3. A reset forgets everything and switches it on again.
ResetTutorial()
relog("reset")
Assert(IsTutorialEnabled(), "a reset should switch the tutorial on")
Assert(not IsTutorialLessonDone(LESSON), "a reset should forget completed lessons")

Log("Tutorial progress verified")
