# Hollow Choir Part 1: Quest Line and Abbey Grounds Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Edwin Ashcombe at the west arch carries the whole Hollow Choir quest line, with solo work outside the portal and all boss quests accepted and turned in at one spot.

**Architecture:** Content only: protobuf data tables in `data/editor/data`, mirrored to `data/client/ClientDB`, written by one re-runnable authoring script. A data test guards the wiring, E2E scenarios play it. No C++ change, no protocol change.

**Tech Stack:** Python 3.14 with the repo's protobuf helpers, `tools/world` (worldkit), Lua E2E scenarios.

**Spec:** [2026-12-22-hollow-choir-quests-and-grounds-design.md](../specs/2026-12-22-hollow-choir-quests-and-grounds-design.md) (sections 5, 6, 8, 10, 11). Parts 2 (landscape) and 3 (the fourth book) get their own plans when part 1 is done.

## Global Constraints

- Work only in `H:/mmo-hollow-choir`, branch `feature/hollow-choir-quests`. Never edit, build in or stop programs of `H:/mmo`, `H:/mmo-nightly`, `D:/mmo-bugloop` or another worktree. Reading and copying files out of them is fine.
- No push. No merge to `develop` in this plan; landing is `/ship`, which the user starts.
- `rewardclassxp` equals `rewardxp`. No quest is AutoRewarded. At most four counters. No grey rewards.
- Texts in all four locales. `*_loc` locale 1 = deDE, 2 = English, 3 = frFR, 4 = ruRU; the plain field holds the same English. German uses Ihr/Euch/Euer. Placeholder for the player is `$N`.
- German texts are the approved ones in spec section 6. English is fixed below. French and Russian are translated from the English.
- Every table that exists in `data/client/ClientDB` stays byte-identical to the editor's (`maps.data` has its own client schema).
- Quests 57 and 58 keep their requirements, rewards and texts.
- No elite spawn or waypoint within 25 m of a register, a lamp or Edwin.
- Spawn names follow `<Place> - <Unit name> NN`.
- Python: `C:/Users/RobinKlimonow/AppData/Local/Programs/Python/Python314/python.exe`.

## Review Focus

1. A character with q57 or q58 already in the log finishes it at Osric (Task 5).
2. A second player, or one who abandoned q126, finds a lamp usable again after its reset (Task 5).
3. A level 9 character works alone at registers and lamps without an elite noticing (Task 3, data test).
4. The dailies are refused before q59 and offered right after it (Task 5).
5. The abbey bell and Oakenshire's bell do not mix: nothing at the abbey on the hour, nine strokes a minute later at 20:00 (Task 5).

## Files

- Create `tools/tests/test_hollow_choir_quests_data.py`: guards ids, wiring, rewards, texts, placement.
- Create `generated/hollow_choir_part1/author.py`: gitignored, idempotent authoring script. Re-run it when the data base moves (another session is editing content in `D:/mmo-oakenshire`).
- Modify `data/editor/data/{quests,units,objects,items,triggers,maps}.data` and the mirrors in `data/client/ClientDB/`.
- Modify `e2e/scenarios/crypt_quest_chain.lua`, `e2e/scenarios/daily_quest_reset.lua`; create `e2e/scenarios/abbey_grounds_solo.lua`, `e2e/scenarios/abbey_bell.lua`.
- Modify `docs/world/bible.md`, `docs/hollow_choir_bosses.md`.

---

### Task 1: Bring the worktree up to date and make it runnable

**Files:** none committed except the merge.

**Produces:** a worktree where data tests and single E2E scenarios run; submodule branches `feature/hollow-choir-quests` in `data/client` and `data/editor`.

- [ ] **Step 1:** Merge `develop` into the branch: `git merge develop`. Expected: no conflicts (the branch holds only docs).
- [ ] **Step 2:** In `data/client` and `data/editor`, fetch `master` from `H:/mmo/.git/modules/data/<name>` (needs `git -c protocol.file.allow=always`) and create `feature/hollow-choir-quests` from it. Both masters contain develop's pointers.
- [ ] **Step 3:** Copy `build/_deps/protobuf-build/Release/protoc.exe` from `H:/mmo` to the same path here.
- [ ] **Step 4:** Copy `login_server`, `realm_server`, `world_server`, `e2e_client` (`.exe` and the DLLs beside them) from `D:/mmo-world-shards/bin/Debug` to `bin/Debug`. They were built from `c668fcf4`, the tip that develop merged. Confirm with `git diff --stat c668fcf4 HEAD -- src deps`: expected empty. If it is not, build these four targets here instead.
- [ ] **Step 5:** Copy `nav_builder.exe` and `nav_query.exe` from `H:/mmo/bin/Release` to `bin/Release`.
- [ ] **Step 6:** Baseline, at the same time: `tools/tests/test_clientdb_mirror.py`, `tools/tests/test_skywright_quests_data.py`, and `MMO_E2E_STACK=7` with `tools/e2e/e2e_run.ps1 -Scenario crypt_quest_chain`. Expected: all pass. A failure here is reported before any data changes.

### Task 2: Quests, reward item and quest givers

**Files:**
- Create: `tools/tests/test_hollow_choir_quests_data.py`, `generated/hollow_choir_part1/author.py`
- Modify: `quests.data`, `units.data`, `items.data`, `objects.data` (editor and ClientDB)

**Interfaces:**
- Produces: quest ids 125, 126, 127, 133, 134; item 277; the rows of objects 52–55, which q126 requires (Task 3 places them). `author.py --apply` writes everything, without the flag it only validates.

- [ ] **Step 1: Write the failing data test.** Follow the loading pattern of `test_skywright_quests_data.py` (`setUpClass`, `catalog`). Skip when quest 125 is missing is **not** allowed here: the test must fail before the data exists. Constants and assertions:

```python
EDWIN, OSRIC, ROOK = 221, 64, 47
# id: (givers, enders, minlevel, prevquestid, xp, money, requirements)
QUESTS = {
	122: ({ROOK}, {EDWIN}, 9, 0, 230, 60, []),
	133: ({OSRIC}, {EDWIN}, 10, 53, 230, 60, []),
	123: ({EDWIN}, {EDWIN}, 9, 0, 650, 210, [("object", 48, 1), ("object", 49, 1), ("object", 50, 1)]),
	125: ({EDWIN}, {EDWIN}, 9, 123, 700, 230, [("creature", 222, 8)]),
	126: ({EDWIN}, {EDWIN}, 9, 123, 650, 210, [("object", i, 1) for i in (52, 53, 54, 55)]),
	124: ({EDWIN}, {EDWIN}, 10, 123, 950, 720, [("creature", 86, 1)]),
	134: ({EDWIN}, {EDWIN}, 10, 123, 1000, 1000, [("creature", 87, 1)]),
	59: ({EDWIN}, {EDWIN}, 10, 123, 1500, 3000, [("creature", 88, 1)]),
	127: ({EDWIN}, {OSRIC}, 10, 59, 230, 100, []),
	60: ({EDWIN}, {EDWIN}, 10, 59, 0, 2500, [("creature", 88, 1)]),
	61: ({EDWIN}, {EDWIN}, 10, 59, 0, 1800, [("creature", 86, 1), ("creature", 87, 1)]),
	62: ({EDWIN}, {EDWIN}, 10, 59, 0, 1200, [("creature", 92, 8)]),
	57: (set(), {OSRIC}, 10, 0, 900, 800, [("creature", 92, 6)]),
	58: (set(), {OSRIC}, 10, 57, 1200, 1500, [("creature", 86, 1), ("creature", 87, 1)]),
}
```

  - `test_wiring`: givers and enders are exactly these units (objects none), and every column matches.
  - `test_class_xp`: `rewardclassxp == rewardxp` for all.
  - `test_flags`: 60–62 have `0x40`; no quest has AutoRewarded; 124, 134, 59, 60, 61, 62 have `suggestedplayers == 5`.
  - `test_choice`: q59 offers items `[153, 154, 277]` in this order; item 277 has quality 3, class 2, subclass 11, inventory type 10, item level 14, required level 10, armor 50, stats `[(66, 3), (64, 2)]`, bonding 1.
  - `test_texts`: for 125, 126, 127, 133, 134, 59–62 the fields name, details, objectives, offer reward and request items are non-empty in the base field and in locales 1–4; locale 2 equals the base; the German contains none of the words `du`, `dir`, `dich`, `dein`, `deine`, `Sie` followed by a verb form of address (regex `\b([Dd]u|[Dd]ir|[Dd]ich|[Dd]eine?[mnrs]?)\b`).
  - `test_osric_has_no_dungeon_quests_to_give`: Osric's `quests` contain none of 57–62.
- [ ] **Step 2:** Run it. Expected: FAIL (quest 125 missing).
- [ ] **Step 3:** Check with `inspect_quest_catalog.py` and the `max` ids that 125–127, 133, 134 and item 277 are free in this checkout and in `H:/mmo`'s working copy. On a collision, move up and update spec and test together.
- [ ] **Step 4:** Write `author.py` with the tables above and the texts below. New quests start as copies of q123 (solo) or q124 (group, `suggestedplayers` 5), `zone` 27; 59–62 keep their zone; new ones get `internalname` `abbey_<id>`. Objects 52–55 are copies of object 16. Item 277 is a copy of 153 without its equip spell, display 82, icon and prices from that display's row and item 154. q133 copies q122's chain fields; q59 offers q127 next the way q123 offers q124.

English texts (German in the spec; `¶` = blank line):

| Id | Name | Details | Objective | Request | Reward |
|---|---|---|---|---|---|
| 133 | The Tune from the Mounds | Morthas is down, but the whispering has only changed direction. It comes from the east now, from the old abbey above Oakenshire's west gate.¶The gravespeakers always hummed the same tune. I have written it down as best I could. Take it to Edwin Ashcombe, the sexton. He still stands at the arch. | Speak with Edwin Ashcombe at the arch of the ruined abbey north of Oakenshire's west gate. | You're humming something. Don't. | That's one of Veyr's. He was our cantor.¶I buried him before he'd finished writing it. The last four bars are missing here. I heard them last night. |
| 125 | Facing the Door | We lay our dead with their feet to the east. That way the morning is the first thing they see.¶The ones out there have got up and turned around. They're all facing the door. Lay eight of them down again, $N. I'll see to the direction myself, after. | Slay 8 Oathbound Remains on the abbey grounds, then return to Edwin Ashcombe at the arch. | They're slow. But they don't tire. | Eight. I knew the one with the crooked foot. He used to bring our firewood.¶I'll get the spade. |
| 126 | Four Lamps | Every new grave got a lamp for one night. So the dead would know they were meant.¶Four graves up here never had one. That winter, people died faster than I could get oil. Here's some now. Light them before somebody else calls their names. | Light the four grave lamps by the pools, at the bend, on the north lawn and beside the nave, then return to Edwin Ashcombe. | The one by the pools is the dampest. Be patient with the wick. | I can see three from here. I'll take your word for the fourth.¶I should have done that twenty years ago. |
| 134 | The Lament Beneath the Cloister | Sister Mereth wept at every burial. The families thought it was part of the service. It wasn't. She just couldn't help it.¶Now she weeps for people who are still alive. Go down beneath the cloister and tell her it's enough. | Defeat Sister Mereth in the Hollow Choir with a group, then return to Edwin Ashcombe outside the abbey. | You can hear her from here. In a west wind, even at the gate. | It's quiet beneath the cloister.¶She'll have the place by the wall. It's warm there in the afternoon. |
| 59 | Silence the Cantor | Oswin writes the names down and Mereth mourns them. Veyr sings them. He was the best cantor we ever had, and he never once broke off a song.¶He's short of voices. He'll offer you a place. Turn it down, $N. | Defeat Cantor Veyr in the Hollow Choir with a group, then return to Edwin Ashcombe outside the abbey. | I'm not opening another book while he's singing. | Do you hear that? Neither do I.¶Take something. The gloves are mine. I've done enough digging in them. |
| 127 | Word to the Barrowfront | Chaplain Dawnmere is waiting at the barrowfield for this tune to end. Take the sheet back to him. I've written the last four bars underneath.¶Tell him not to sing it out loud. | Take the sheet of music to Chaplain Osric Dawnmere at the Barrowfront Camp, west of the abbey. | You come from the east. And it's quiet behind you. | He finished it. The hand shakes, but he finished it.¶I'll put it with the charts. Someone should know how it sounded, in case it starts again. |
| 60 | (unchanged) | Veyr's singing again. And I'd laid him out so nicely.¶Go down once more. As long as someone interrupts him, it stays at one verse. | Slay Cantor Veyr, then return to Edwin Ashcombe. | He's on the first verse. There's time. | Quiet. Until tomorrow, then. |
| 61 | (unchanged) | Oswin is up and writing. Mereth is up and weeping. I know, because I've got ink on my sleeves again and I can't sleep.¶Put them both to rest. | Slay Brother Oswin and Sister Mereth, then return to Edwin Ashcombe. | One of them is still at it. | Thank you. I'll smooth the earth over. I'm getting quick at it. |
| 62 | (unchanged) | The stair is only as safe as the last sweep made it, and that was yesterday.¶Eight fewer guards down there and I'll dare to fetch my broom. | Slay 8 Gravewardens beneath the Hollow Choir abbey, then return to Edwin Ashcombe. | Count them. I do. | Eight. That'll hold for a day. |

German for 60–62 (not in the spec):

| Id | Auftrag | Ziel | Zwischentext | Abgabe |
|---|---|---|---|---|
| 60 | Veyr singt wieder. Ich hatte ihn so schön hingelegt.¶Geht noch einmal hinunter. Solange jemand ihn unterbricht, bleibt es bei einer Strophe. | Erschlagt Kantor Veyr und kehrt zu Edwin Ashcombe zurück. | Er ist bei der ersten Strophe. Noch ist Zeit. | Still. Bis morgen also. |
| 61 | Oswin ist auf und schreibt. Mereth ist auf und weint. Ich weiß es, weil ich wieder Tinte an den Ärmeln habe und nicht schlafen kann.¶Bringt beide zur Ruhe. | Erschlagt Bruder Oswin und Schwester Mereth und kehrt zu Edwin Ashcombe zurück. | Einer von beiden ist noch zugange. | Danke. Ich streiche die Erde glatt. Ich werde allmählich schnell darin. |
| 62 | Die Treppe ist nur so sicher, wie der letzte Durchgang sie gemacht hat, und der war gestern.¶Acht Wachen weniger da unten, und ich traue mich, den Besen zu holen. | Erschlagt 8 Grabwächter unter der Abtei des Hohlen Chors und kehrt zu Edwin Ashcombe zurück. | Zählt mit. Ich tue es auch. | Acht. Das hält einen Tag. |

- [ ] **Step 5:** `author.py --apply`, copy the mirrored tables, run the new test, `test_clientdb_mirror.py`, `test_quest_apply.py` and `python tools/xp_audit.py`. Expected: PASS; audit coverage stays above 120 %.
- [ ] **Step 6:** Commit in both submodules (`feat(data): Edwin carries the Hollow Choir quest line`), then the pointers and the test in the main repo.

### Task 3: Lamps, undead and sentinels on the grounds

**Files:** Modify `objects.data`, `maps.data` (editor and client copy); extend the data test.

**Interfaces:**
- Consumes: q126 from Task 2.
- Produces: objects 52 *Grave Lamp by the Pools*, 53 *Grave Lamp at the Bend*, 54 *Grave Lamp on the North Lawn*, 55 *Grave Lamp beside the Nave*.

- [ ] **Step 1: Extend the test (fails first).**

```python
LAMPS = {52: (62, 378), 53: (90, 366), 54: (98, 322), 55: (132, 366)}
SENTINELS = [(168, 356), (160, 380)]
NEW_REMAINS = [(56, 364), (68, 352), (80, 368), (124, 324), (136, 332), (148, 332), (132, 356), (172, 316)]
```

  - `test_lamps`: type 3, display 15, `data == [0, 10]`, `requiredquest == 126`, one active spawn each within 1.5 m of the position, respawn delay 15000, names in four locales.
  - `test_elites_keep_their_distance`: no spawn or waypoint of 223 or 224 within 25 m of a lamp, a register (48–50) or Edwin; both sentinels within 1.5 m of `SENTINELS`.
  - `test_remains`: exactly 14 active spawns of 222; each of `NEW_REMAINS` at least 12 m from every other one (the existing pair 08/09 stands 7 m apart and stays); none within 25 m of Edwin or 12 m of the portal (139.7, 344.9); names unique and matching `^.+ - Oathbound Remains \d\d$`.
- [ ] **Step 2:** Run. Expected: FAIL.
- [ ] **Step 3:** Extend `author.py`: lamp spawns on the navmesh height (`worldkit.nav.NavQuery.on_mesh`), the existing six 222 spawns untouched, sentinels 04 and 05 moved and stationary. Names use *Reedbank*, *Switchback*, *North lawn*, *Nave*, *South yard*, *North transept*. The client's `maps.data` is regenerated the way `test_clientdb_mirror.py` compares it.
- [ ] **Step 4:** Check reachability from Edwin with `NavQuery.path` for all four lamps, 14 remains and both sentinels. Expected: a length for each, none `None`. Every lamp has one Remains 10–15 m away on purpose: the player clears the spot, then lights the lamp.
- [ ] **Step 5:** Run the data test, the mirror test and `python tools/world/lint.py --map 0`. Expected: PASS, no new lint errors.
- [ ] **Step 6:** Capture each lamp and both sentinels by day with `mmo_edit --capture-view` and look at them: no lamp in the air, in a wall or in a bush. Move by up to 3 m if needed and update test and script.
- [ ] **Step 7:** Commit as in Task 2 (`feat(data): lamps, more undead and sentinels on the abbey grounds`).

### Task 4: The bell and Edwin's word

**Files:** Modify `triggers.data`, `maps.data` (map 0 `instance_triggers`), `units.data` (Edwin's `triggers`); extend the data test.

- [ ] **Step 1: Test (fails first).** `test_bell`: triggers 222–226 *Hollow Choir - Late Bell 20* … *24*, event `(27, [hour])`, actions `Delay [60000]` then `PlaySound [263, 140, 49, 345, 230, strokes, 3500]` with strokes 9, 10, 11, 12, 13, all five in map 0's `instance_triggers`. `test_edwin_after_veyr`: trigger 227 on Edwin, event `(28, [59])`, actions `Delay [2000]`, `PlaySound [263, 140, 49, 345, 230, 1, 3500]`, `Delay [4000]`, `Say` with "Once. That was for him." and German "Einmal. Das war für ihn." in `texts_loc`, plus French and Russian.
- [ ] **Step 2:** Run. Expected: FAIL. Implement in `author.py`, apply, run again. Expected: PASS.
- [ ] **Step 3:** Commit (`feat(data): the abbey bell strikes late and once too often`).

### Task 5: Play it

**Files:** Modify `crypt_quest_chain.lua`, `daily_quest_reset.lua`; create `abbey_grounds_solo.lua`, `abbey_bell.lua`. Reuse the helper style of `skywright_quests.lua` (`Port`, `Unit`, `UseObject`, `AcceptQuestFrom`, `TurnInQuestAt`).

- [ ] **Step 1: `abbey_grounds_solo.lua`** (own character `ags`, level 9): 122 from Rook to Edwin; 123 with the three registers; 125 and 126 accepted together; four lamps used with spell 39; eight Remains killed; both turned in at Edwin, each paying its money (230, 210). Then level 10 with q53 not done: Edwin offers 124, 134 and 59. Lamp reset: abandon-and-retake is not possible after the turn-in, so before the last lamp the script abandons q126, retakes it, waits 20 s and lights lamp 52 a second time.
- [ ] **Step 2: `crypt_quest_chain.lua`**: complete 123; daily 62 is refused at Edwin (after `AcceptQuestFrom` and eight kills, a turn-in pays nothing); accept 124, 134 and 59 together; kill 86, 87, 88 once each; turn in all three at Edwin (720, 1000, 3000 copper); q59 with choice index 2 gives item 277 and neither 153 nor 154; the bell sounds once and Edwin's line arrives (`SoundCount(263) == 1`, `GetLastSay`); 127 from Edwin to Osric pays 100; daily 60 is now accepted at Edwin. Legacy: `GM.AcceptQuest(57)`, six Gravewardens, `TurnInQuestAt` Osric pays 800; the same for 58 with 1500.
- [ ] **Step 3: `daily_quest_reset.lua`**: add the prerequisite chain (123 and 59 through GM accept, kills and `GM.TurnInQuest`) before the first daily; the assertions stay.
- [ ] **Step 4: `abbey_bell.lua`**: stand at (118, 31, 346), `ClearHeardSounds()`, set 19:59:55; 40 s after the hour `SoundCount(263) == 0`; within 110 s after the hour it is 9 and stays 9 for another 8 s; reset the time of day at the end, also after a failed wait.
- [ ] **Step 5:** Run the four scenarios plus `town_hourly_bells`, `quest_path_1_to_10` and `haven_road_quests`, split over two or three stacks (`MMO_E2E_STACK` 7, 8, 9) at the same time. Expected: all green. A red scenario is debugged with superpowers:systematic-debugging, not retried.
- [ ] **Step 6:** Commit (`test(e2e): the Hollow Choir quest line at Edwin`).

### Task 6: Records and review packet

- [ ] **Step 1:** `docs/world/bible.md`: section 3.9 (chain, red thread, bell, as [C] with quest and unit ids), the rows of Edwin, Osric and Rook in section 5, the quest index, open question 16 if it is settled. `docs/hollow_choir_bosses.md`: drop the open item about q58–61.
- [ ] **Step 2:** `python tools/world/report.py --map 0`, `python tools/world/lint.py --map 0`, the after map with `--diff`, and all tool tests with `python tools/gate/run_tool_tests.py`. Expected: no new errors.
- [ ] **Step 3:** Write the review packet to `H:/mmo/generated/world/review/hollow-choir/part1/` (`README.md` in German: what changed, open questions; captures; map diff).
- [ ] **Step 4:** Commit (`docs: the Hollow Choir quest line in bible and boss notes`), back up the submodule branches to `H:/mmo/.git/modules/data/<name>` as `refs/heads/feature/hollow-choir-quests`, and report to the user.

## Spec coverage

Section 5 and 6: Tasks 2, 5, 6. Section 8: Tasks 3, 4. Section 10 (part 1 items): Tasks 5, 6. Section 11 items 1 and 2: Task 5. Sections 7 and 9 belong to parts 3 and 2.
