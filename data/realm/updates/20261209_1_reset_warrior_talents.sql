-- The Warrior talent tree was rebuilt around four weapon paths. Some talent ids were removed or
-- retired (the game resets a tree that holds an unknown id on login anyway), but kept ids also
-- changed meaning (Cleave and Last Stand now need a weapon), so every Warrior gets a clean refund.
-- Points are recomputed from the level on login. A rolled back build simply sees an empty tree.
DELETE FROM `character_talents` WHERE `class` = 1;
