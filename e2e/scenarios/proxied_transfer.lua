-- e2e-stack: proxied
-- e2e-own-character: ptk
-- e2e-timeout: 180
--
-- transfer_keeps_character.lua for a player who reaches the world node through the realm.

Assert(not IsDirect(), "the player should reach the world node through the realm")
dofile("e2e/scenarios/transfer_keeps_character.lua")
