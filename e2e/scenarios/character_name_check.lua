-- The name check of the character creation screen, end to end: the client asks with CheckCharacterName and
-- the realm answers with CharacterNameChecked (game::character_name_result). The realm answers in the
-- world as well, which is where scenarios run.

local AVAILABLE, IN_USE, INVALID = 0, 1, 2

local function Check(name, expected, what)
	CheckCharacterName(name)
	Assert(WaitUntil(function() return CharacterNameResult() >= 0 end, 10000, "answer about " .. name),
		"the realm should answer about " .. name)
	Assert(CheckedCharacterName() == name, "the answer should name " .. name .. ", got " .. CheckedCharacterName())
	Assert(CharacterNameResult() == expected, what .. ": got " .. CharacterNameResult())
end

local own = MyCharacterName()
Check(own, IN_USE, "the name of an existing character is taken")
Check(string.upper(own), IN_USE, "names do not differ by case")
Check("Zzfreename", AVAILABLE, "an unused name is free")
Check("Größ", AVAILABLE, "umlauts are letters")
Check("Ab", INVALID, "too short")
Check("Abcdefghijklm", INVALID, "too long")
Check("Bob1", INVALID, "digits are not allowed")
Check("Bob Bob", INVALID, "spaces are not allowed")

-- A burst: names in between may be dropped, the last one always gets its answer.
for i = 1, 20 do
	CheckCharacterName("Burst" .. string.char(96 + i))
end
CheckCharacterName(own)
Assert(WaitUntil(function() return CheckedCharacterName() == own end, 10000, "answer about the last name"),
	"the latest name should be answered after a burst")
Assert(CharacterNameResult() == IN_USE, "the last answer belongs to the last name")
