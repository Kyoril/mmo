# Loot table design rules

Loot tables live in `data/editor/data/*_loot.data` (`unit_loot.data` for creatures). They are
rolled by `LootInstance::GenerateItemsFromEntry` (`src/shared/game_server/loot_instance.cpp:88`).

## How a group rolls

A **group yields at most one item**. Per group the engine rolls one value in `[0, 100)` and then:

- definitions with `dropchance == 0` form an *equal-chance pool*;
- definitions with `dropchance > 0` qualify when their chance is `>= ` the rolled value;
- if any weighted definition qualified, one of those is picked at random, otherwise one of the
  equal-chance pool is picked; a group whose definitions are all weighted and none qualified
  yields nothing.

Two consequences used by the content below:

- a group made only of `dropchance == 0` definitions yields **exactly one** of them, always;
- so does a group that contains a definition with `dropchance == 100`.

## Rule: a boss drops exactly one rare item

**Every boss kill yields exactly one rare (blue, `quality == 3`) item — never none, never two.**
This is the player-visible promise of a boss fight: the kill is worth a blue, and which blue it is
is the only question. It is binding for every boss loot table, and a table that can drop two blues
or no blue at all is a bug, not a design choice. (Maintainer decision on bug `b36cb848`, where
`Cantor Veyr` dropped two blues from one corpse.)

In practice this means: put **all** of a boss's rare items into a single group, and give that group
no definitions of any other quality. Everything else the boss may drop — greens, quest items, the
rare epic — goes into a separate group, where it cannot add a second blue.

The boss tables as of this rule:

| Loot entry | Boss(es) | Rare group |
|---|---|---|
| 2 | Thaldrik Flamegnash (1) | items 32, 34, 35; item 32 at `dropchance = 100` |
| 28 | Cantor Veyr (88) | items 116, 117, 118, 119, 42, 336, 337, all equal-chance |
| 29 | Brother Oswin (86) | items 146, 147, 148, 196, 316, 317, all equal-chance |
| 30 | Sister Mereth (87) | items 149, 150, 151, 345, 346, all equal-chance |
| 67 | Prior Wystan (225) | items 282, 283, 284, 285, 286, 287, all equal-chance |
| 73 | Murrow, Queen of the Gale (232) | items 351, 352, 353, 354, 355, all equal-chance |

Epics are not covered by this rule: loot entries 28, 67 and 73 each hold one epic (items 152 and 288 at
`dropchance = 6`, the glider 356 at 7) in their extras group, so a lucky kill is one blue *plus* a purple.

Entry 28 used to list item 136 (*Seal of the Barrow-King*) among its extras as well, which is how a
kill could drop two blues. It was removed; the ring is the reward of quest 53 *The Barrow-King* and
stays obtainable there. Do not put it, or any other rare, back into an extras group.

Trash and non-boss creatures have no guaranteed quality at all; the rule is about bosses.

## Treasure chests

A dungeon treasure chest combines two tables (`ObjectEntry.objectlootentries`):

| Loot entry | Content |
|---|---|
| 65 *Dungeon Treasure Chest - Level 10+* | 3-7 silver; potions 60 %, one green of item level 11-13 at 25 % |
| 66 *World Drop Rares - Level 10+* | one blue at 3 %: item 91 *Silver Plated Buckler*, bind on equip |

Entry 66 is a module of its own so that other level 10+ sources can link it. Only bind-on-equip blues
without another source belong in it, all at the same chance in its single group: the group then keeps
dropping at that chance however many items join. Never link it to a boss, which would break the
one-blue rule above.

## Humanoid cloth

Linen cloth (item 68) comes from two tables and no others, so its supply is tuned in one place:

| Loot entry | Content | Linked by |
|---|---|---|
| 32 *Humanoid Cloth - Scarce - Level 1-10* | 1-2 linen at 20 % | kobolds, skeletons and other humanoid undead |
| 70 *Humanoid Cloth - Common - Level 1-10* | 1-3 linen at 40 % | living humans: bandits, poachers, smugglers, cultists |

Every hostile humanoid up to level 10 links exactly one of them, bosses included; beasts and demons link
neither. Some level 11 undead of the Hollow Choir link entry 32 as well. Never add linen to another table.
`tools/tests/test_humanoid_cloth_data.py` checks all of this.

## Animal leather

Leather comes from two tables of its own. Every animal links exactly one of them, bosses included;
livestock that players cannot attack links none.

| Loot entry | Content | Result per kill | Linked by |
|---|---|---|---|
| 79 *Animal Leather - Light - Level 1-4* | 1-2 scraps at 60 %, 1 light leather at 10 % | scraps 55 %, leather 5 % | animals below level 5 |
| 80 *Animal Leather - Light - Level 5+* | 1-3 scraps at 65 %, 1-3 light leather at 50 % | scraps 40 %, leather 25 % | animals from level 5 on |

The lowest level of a creature decides, so the level 4-5 *Forest Stag* links 79. Scraps and leather share
one group and exclude each other: when both qualify, one of them is picked at random, which is why
leather drops at half of its chance.

Leather Scraps (item 362) carry the spell 2009, which combines three of them into one Light Leather
(item 363). The scraps are the reagents of that spell. The item itself has `charges = 0`: `-1` would use
up a fourth scrap.

Light leather is the first tier. Animals of a later level band get better leather: scraps, leather, a
combining spell and a table of their own, linked instead of 80, never in addition to it.
`tools/tests/test_animal_leather_data.py` checks all of this and has to learn a new tier.
