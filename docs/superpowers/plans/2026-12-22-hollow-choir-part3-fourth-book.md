# Hollow Choir Part 3: The Fourth Book Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: superpowers:executing-plans (native execution, chosen by the user for all three parts). Steps use checkbox syntax.

**Goal:** A group that has worked for the key can open the scriptorium after Veyr's death, turn the page of the fourth book and fight the optional boss Prior Wystan for his own loot.

**Architecture:** Data only, no engine code. Encounter spells, effects and triggers extend the tracked scripts in `tools/hollow_choir/` that already reproduce today's data byte for byte (`author_spells.py`, `author_visuals.py`, `author_triggers.py`, `author_interior.py`). Units, objects, spawns, quests, items, displays and loot come from an idempotent generator in `generated/hollow_choir_part3/` (not tracked), like part 1. `author_bosses.py` is not run again: units 86–95 have moved on since.

**Tech stack:** Python 3.14, protobuf data, `mmo_edit --render-particle`/world renders, `nav_builder -p`, E2E Lua.

**Spec:** `docs/superpowers/specs/2026-12-22-hollow-choir-quests-and-grounds-design.md`, sections 7, 10 and 11.

## Global Constraints

- `rewardxp == rewardclassxp`, turn-in at an NPC, never AutoRewarded, at most four counters, no grey reward or objective item. Four languages everywhere a player reads (deDE Ihr/Euch), also in trigger texts.
- A boss table yields exactly one rare item per kill; the epic sits in the extras group.
- Every wearable item is visible on all four player models and looks like no other item.
- `data/client/ClientDB/*.data` equals the editor copy. `data/client` commits before the pointer. `mmo_edit` closed for every write.
- Placeholder numbers of the spec: Wystan level 14, about 8000 health; Written Name about every 14 s, twice as often while a scribe lives; Reading Aloud about every 20 s; Copyists at 65 % and 30 %; door shuts 5 s into the fight; Wystan stands 3 s after the page is turned; epic 6 %.
- A trigger's condition is checked again after every `Delay` (`ExecuteTrigger` with an action offset). Nothing may set the variable its own condition reads and then wait: the waiting part is a trigger of its own.

## Ids

| Kind | Ids |
|---|---|
| Units | 225 Prior Wystan, 226 Inkbound Scribe |
| Objects | 56 Middle Stone, 57 Scriptorium Door, 58 Scriptorium Lock, 59 The Fourth Book |
| Object displays | 25 lock, 26 open book on a stand, 27 middle stone (door: 24, scaled) |
| Items | 281 key ring, 282–287 rare, 288 epic cloak, 289 Grave Wax, 290 Barrow Iron |
| Spells / visualizations | 276 Written Name (zone), 277 its tick, 278 Reading Aloud, 279 Copying / 185–188 |
| Quests | 128–132 |
| Triggers | 228 upward |
| Loot | 67 Prior Wystan, 68 Grave Wax, 69 Barrow Iron; conditions 51 (has quest 129) |
| Encounter | 4 Prior Wystan on map 1 |
| Instance variables | 2004 scribes leave, 2014 page 1–3, 2015 lock open, 2016 page turned |

## Review Focus

- The group wipes, one player runs back in: door open, Wystan waits at the lectern, the page cannot be turned a second time, no scribes left over, the second attempt behaves like the first.
- Somebody stands in the doorway or outside when the door shuts: nobody is stuck in it, the fight neither bugs out nor lets the group kill him through a window.
- The key holder uses the lock before Veyr is dead, during a fight, twice in a row, or two players use it at once: always one clear sentence, never a lock that is gone or dead.
- Two scribes and the page ability at once in a room 24 m deep: zones leave room to stand; a player who reacts within 2 s takes no hit from Written Name.
- A character who already finished quest 59 long ago, or only comes for the daily: sees 128 at once; without the key quest no exclamation mark that leads to a closed door.

---

### Task 1: Scriptorium closed: door, bars, lock and book in the world

**Files:** Modify `tools/hollow_choir/author_interior.py` (bars, lectern light); `data/client/Models/Dungeon/HollowChoir_Interior.hwmo`; both `maps.data`, `objects.data`, both `object_displays.data`. Create `generated/hollow_choir_part3/author.py`, `tools/tests/test_hollow_choir_scriptorium.py`. Rebuild `data/editor/nav/Test`.

**Facts:** archway centre (−6, 6), opening x −7.4…−4.6, straight up to y 5.6, tip 6.8. Four windows with openings 1.8 m wide, y 2.7–9.2, centres x −18, −12, 0, 6 at z 6. Room x −25…11, z 6…30, floor y 1.0. World objects get a fixed quarter turn on top of their spawn rotation, so a door spans z at rotation identity; this one needs a quarter turn in its spawn. Door: display 24, type 1, flags 4, `data [3,0,0]`, state 0, no respawn, spawn name `HollowChoir_Scriptorium_Door`.

**Produces:** spawn names `HollowChoir_Scriptorium_Door`, `HollowChoir_Scriptorium_Lock`, `HollowChoir_FourthBook`.

- [ ] Test, class `RoomTest`: `test_windows_are_barred` (one `Bars_*` ref per window opening, covering it), `test_door_fills_the_arch` (door bounds cover x −7.4…−4.6 and y 1…5.5), `test_lock_and_book_can_be_reached` (walkable nav within 2 m of both, lock on the hall side), `test_navigation_knows_the_door` (path hall → lectern exists and crosses the door). Run: fails, nothing there.
- [ ] Lock and book are quest objects (type 3) without required quest, with `useddisplay` equal to their own look and a reset after 3 s, so they stay (`GameWorldObjectS::Use`, `ArmUsedReset`).
- [ ] Build, nav with `-p`, pictures from the hall, through a window, from the lectern. Test passes. Commit.

### Task 2: Spells and their looks

**Files:** Modify `tools/hollow_choir/author_spells.py`, `author_visuals.py`; create `tools/particle_gen/recipes/hollow_choir_wystan.py`, `Particles/HollowChoir/Wystan_*.hpar`; both `spells.data`, both `spell_visualizations.data`.

- 276 Written Name: zone, radius 3.5, duration 14000, amplitude 2000, tick 277. The first tick falls exactly 2 s after the mark: that is the telegraph; ink stays 12 s. Ground look in two kits: a written ring at once, the ink burst with `delay_ms` 2000.
- 277: 30 + 1d8 shadow damage, no slow, ignores line of sight.
- 278 Reading Aloud: 3 s cast, interruptible, 52 + 1d12 shadow damage within 40 m, ignores line of sight.
- 279 Copying: endless aura on the scribe, only for its look (ink motes rising from the desk).
- Palette: blue-black ink with pale parchment, unlike amber, teal and magenta. Sounds from the catalogue (no new recording): written scratch from existing entries.

- [ ] Test, class `SpellTest`: values above, `test_first_tick_is_the_telegraph` (duration − amplitude == 12000), all four languages, no empty text, `test_every_look_exists` (each particle file on disk, no kit with both sound kinds, only allowed loops). Fails, author, render the particles, passes, commit.

### Task 3: Prior Wystan, scribes, page, lock and door

**Files:** Modify `tools/hollow_choir/author_triggers.py` (`TRIGGERS[225|226]`, new tables `OBJECT_TRIGGERS`, `INSTANCE_TRIGGERS`, `texts_loc`); part 3 generator (units, spawn `HollowChoir_Wystan` inactive without respawn at the lectern, encounter 4). Create `e2e/scenarios/hollow_choir_wystan.lua`.

| Trigger | Event | Does |
|---|---|---|
| Roll | OnInstanceCreated | one of three triggers sets 2014 to 1, 2 or 3 |
| Lock opens | lock used, 2015 = 0, q130 rewarded, encounter 3 done | door open, 2015 = 1, sentence |
| Lock refuses A / B | lock used, 2015 = 0, q130 not rewarded / Veyr alive | „Das Schloss ist verstimmt.“ / „Unten singt noch jemand. Das Schloss gibt nicht nach.“ |
| Page 1–3 | book used, 2016 = 0, 2014 = n | sentence of that page, then: 2016 = 1, wait 3 s, Wystan's spawn on |
| Aggro | | yell, encounter 4 in progress, 2004 = 0; own trigger: wait 5 s, door shut (only while in combat) |
| Written Name | timer 13–15 s without scribe / 6.5–7.5 s with one | 276 under a random player |
| Copyists | 65 %, 30 % | two scribes (226) at two desks, twice different ones |
| Page ability | timer 18–22 s, 2014 = n | 253, 258 (not the tank) or 260 |
| Killed / reset | | door open, encounter 4 done / not started, 2004 = 1 |
| Scribe | spawn: 279, no movement, no attack; every 3 s: leaves if 2004 = 1 | |

- [ ] Test, class `EncounterTest`: every trigger text in four languages; `test_no_condition_after_own_write` (no trigger has a `Delay` and also writes a variable its condition reads); lock conditions as in the table; three pages, each with its ability; door opens on death and on reset; scribes carry no melee spell; Wystan inactive and without respawn.
- [ ] E2E: the lock refuses without q130 (door stays 0), refuses before Veyr's death, opens for the key holder and stays; the used lock is still there; the page is turned, nobody at the desk for 2 s, Wystan after 3 s; each page forced with `GM.SetInstanceVariable(2014, n)` shows its ability; door shuts, scribes come at 65 % and leave on reset; second attempt; death opens the door; no second Wystan.
- [ ] Both fail, author, both pass, commit.

### Task 4: Loot

**Files:** part 3 generator; `items.data`, both `item_displays.data`, `unit_loot.data`, `docs/loot_design.md`.

| Id | en / de | Slot | Stats |
|---|---|---|---|
| 282 | Vellum-Stitched Jerkin / Pergamentbesetztes Wams | leather chest | Agi 4, Sta 3 |
| 283 | Bookbinder's Leggings / Beinkleid des Buchbinders | leather legs | Agi 4, Sta 2 |
| 284 | Inkstained Gloves / Tintenfleckige Handschuhe | cloth hands | Int 3, Spi 2 |
| 285 | Lockwarden's Gauntlets / Stulpen des Schließers | mail hands | Str 3, Sta 3 |
| 286 | Ring of the Last Line / Ring der letzten Zeile | finger | Spi 3, Int 2 |
| 287 | Prior's Pageknife / Seitenmesser des Priors | one-hand sword | Str 3, Sta 2 |
| 288 | Mantle of the Unread Name / Mantel des ungelesenen Namens | cloak, epic | Sta 4, Str 2, Agi 2, Int 2 |

Item level 16, requires 10. The spec's cloth hood and mail helm came in with the armour rework (345, 316); gloves take their place.

- [ ] Test, class `LootTest`: table 67 has one group with only rare items, all at chance 0, six of them; extras with 288 at 6 and nothing rare; each item has stats for its wearer, a price, four names. `test_armor_looks` and `test_weapon_looks` stay green. Fails, author, renders on the four models, passes, commit.

### Task 5: Quests 128–132

**Files:** part 3 generator (texts of spec section 7, all four languages); `quests.data`, `units.data` (Edwin 221, Calloran 25), `objects.data` (56), `conditions.data`, `unit_loot.data` (68, 69 linked to 222–224 and 58, 59), maps (stone at the Old Stone Ring); `docs/world/bible.md`, `docs/hollow_choir_bosses.md`; modify `e2e/scenarios/hollow_choir_wystan.lua`; create `e2e/scenarios/fourth_book_quests.lua`.

| Quest | From → to | Previous | Objective | XP = class XP, copper |
|---|---|---|---|---|
| 128 | Edwin → Edwin | 59 | units 86, 87, 88 | 1200, 1200 |
| 129 | Edwin → Calloran | 128 | 10 × 289, 5 × 290 | 800, 400 |
| 130 | Calloran → Edwin | 129 | object 56 | 600, 300, item 281 |
| 131 | Edwin → Edwin | 130 | unit 225 | 1800, 3500 |
| 132 | Edwin → Edwin, daily (flag 64) | 131 | unit 225 | 0, 2800 |

- [ ] Test, class `QuestTest`: table above, group size 5 on 128, 131, 132, four languages without empty text, texts of the spec word for word in German, drop chance so that 10 wax need at most 25 kills, items white or better, stone reachable and at most 5 m from (−90, 1075), key ring rare and bound.
- [ ] E2E `fourth_book_quests`: the whole line with real turn-ins, the collect items only drop with the quest, Calloran hands out 130, the key ring arrives; `hollow_choir_wystan` uses it at the lock, one key for two players.
- [ ] Both fail, author, both pass. `tools/xp_audit.py` above 120 %. Commit.

### Task 6: Whole check

- [ ] All tool tests, lint of map 0, nav of map 1 (`Baking N door(s)` one higher), E2E `hollow_choir_*`, `crypt_quest_chain`, `fourth_book_quests`, `daily_quest_reset`.
- [ ] Pictures: hall with door and bars, the room by its own light, Wystan at the lectern, ink on the floor, the seven items.
- [ ] Merge develop if it moved, repeat the touched checks, then one independent review of part 3.
