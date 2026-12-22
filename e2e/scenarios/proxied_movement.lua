-- e2e-stack: proxied
-- e2e-own-character: pmv
-- e2e-timeout: 180
--
-- move_to.lua for a player who reaches the world node through the realm.

Assert(not IsDirect(), "the player should reach the world node through the realm")
dofile("e2e/scenarios/move_to.lua")
