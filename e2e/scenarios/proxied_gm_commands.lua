-- e2e-stack: proxied
-- e2e-own-character: pgm
-- e2e-timeout: 180
--
-- gm_restore_commands.lua for a player who reaches the world node through the realm.

Assert(not IsDirect(), "the player should reach the world node through the realm")
dofile("e2e/scenarios/gm_restore_commands.lua")
