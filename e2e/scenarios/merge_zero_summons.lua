-- e2e-stack: merging
-- e2e-companions: 3 seamless
-- e2e-own-character: mgg
-- e2e-timeout: 240
--
-- Creatures with a limited life do not come along. Nothing holds the player back.

COMPANION = "Crowdmgga"
dofile("e2e/shared/merging.lua")

local RAISE_SKELETONS, RISEN_SKELETON = 300, 120
local own, other = SetUpShards()
GM.LearnSpell(RAISE_SKELETONS)
Eventually(function() return HasSpell(RAISE_SKELETONS) end, 10000, "the spell")
Close(own, 12)
CastSpell(RAISE_SKELETONS, Me())
Eventually(function() return CountUnitsOwnedBy(Me(), RISEN_SKELETON) > 0 end, 10000, "skeletons")
CheckMoved(own, other, 0)
