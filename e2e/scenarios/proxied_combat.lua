-- e2e-stack: proxied
-- e2e-own-character: pct
-- e2e-timeout: 180
--
-- kill_target.lua for a player who reaches the world node through the realm.

Assert(not IsDirect(), "the player should reach the world node through the realm")
dofile("e2e/scenarios/kill_target.lua")
