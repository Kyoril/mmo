# Old Armor Looks – Continuation Plan

> For a fresh session. Read the design first: `docs/superpowers/specs/2026-12-24-old-armor-looks-design.md`,
> then the original plan `docs/superpowers/plans/2026-12-24-old-armor-looks.md`. This file says what is
> done, where the tooling lies and what is left.

**Goal:** every older armour piece whose look does not match its icon gets its own garment, cut from the
player bodies, in the established style: soft normals, detailed stylized painting, grown-up and muted
(Darksiders / Blizzard direction, not comic). Fitted to the silhouette: never voluminous belts, sleeves or
robes.

## State (2026-12-24)

Everything below "Remaining tasks" is built and checked in the client except the landing. This section describes the
sample the work started from.

- Worktree `D:/mmo-armor-looks`, branch `feature/old-armor-looks` (based on `feature/more-npc-outfits`,
  which must land before or together with this branch).
- The data lies on branch `feature/old-armor-looks` in both submodules `data/client` and `data/editor`.
- **The sample is approved by the user**: Frayed Robe (item 13, display 135), Frayed Belt (12, d12),
  Frayed Bracers (11, d134), Frayed Pants (14, d136), Old Innkeeper's Belt (64, d161), for all four
  player bodies (human man/woman, elf man/woman).
- What the sample changed:
  - New hidden sub meshes in all four body meshes: `Garb_Robe`, `Garb_Cord`, `Garb_Skin` (neckline skin),
    `Garb_Belt`, `Garb_BeltGear`, `Garb_BeltTied`, `Garb_Bracers`.
  - `Bandit_Jerkin`, `Chest_Haven_Citizen`, `Bandit_Belt`, `Bandit_Sash`, `Bandit_Harness`,
    `Haven_Citizen_Belt` drawn in at the waist (to about 1 cm) so flat belts lie on them.
  - `.char` files: `Garb_Skin` takes the same material as `Chest_Haven_Skin` in every skin colour
    (ElfFemale has no skin colour group, nothing to add there).
  - Materials and textures under `Models|Textures/Character/Items/Garb/` (D/N 1024, MR 512).
  - Every waist display of an item hides the belts of the tops (`BELTS_OF_TOPS` in the test). Belts that only people
    wear (displays 52, 444, 447, 457) do not: such a person wears the belt of the top and no second one.
  - `tools/tests/test_armor_looks.py`: `Garb_Cord` added to the belts a worn belt must replace, new test
    `test_a_robe_leaves_no_hole_at_the_neck`.

## Rules that apply to every step

- **Previews never show a bare body.** Every offline or preview render draws the body material's
  `Underwear` texture over the skin (`stage.dressed()` in the tooling does this; check any new render
  helper for it before showing a picture). Prefer showing garments on a clothed figure.
- Fit: robes tight on chest and waist, hem between knee and ankle, sleeves end on the forearm; belts flat,
  about 1 cm over the cloth, at most 2 cm off it; robe at most 1.2 cm off the body at the waist.
- Icon = concept picture. No plain recolours, no mixed set pieces. Paint a bit darker than the offline
  preview suggests: the client light is brighter (the sample robe reads slightly pale in the client).
- All four bodies get every garment (cut per body, keys `m f em ef`); textures are shared per sex
  (`m`/`em`, `f`/`ef`), belts and bracers share one texture for all.
- `data/editor/data/item_displays.data` and `data/client/ClientDB/item_displays.data` stay byte-identical;
  only changed rows are re-encoded (`disp_edit.py` does this; a full re-serialisation changes other rows).
- One-off scripts stay out of `tools/` and out of commits.
- Address the user as "du".

## Tooling

Kept (gitignored) in `D:/mmo-armor-looks/generated/old_armor_looks/`:

- `work/robe.py` – cuts the garments from a body (`python robe.py <key>` renders a clay check).
- `work/fpaint.py` – the painter (linen, seams, holes, patches, leather, metal, trousers).
- `work/look2.py <key> <set>` – paints a set to `tex/<set>_<key>_{D,N,MR}.png` and pickles the parts.
  `ATLAS=1024` for drafts; default 2048 for the final pictures.
- `work/show.py <key> <out.jpg> "<sets>"` – preview in idle/run plus close-ups.
- `work/build2.py [meshes|pictures|tones] [keys] [--apply]` – writes meshes, textures/materials and
  `.char` skin tones into the worktree's data (reads the untouched bodies from `work/orig/`; refresh
  `orig/` from the branch before building on top of new parts).
- `work/disp.py`, `work/disp_edit.py` – display edits, changed rows only.
- `work/generated/abbey_habit/`, `work/generated/hollow_choir_clothing/` – body, rig and stage helpers.
- `cl/` – real-client check: `mkdata.py` (client data from H: with the branch's changed files laid over,
  so nothing loads from the slow D: drive), `drive.ps1` (window off-screen, PrintWindow captures),
  `proxy.py`, `dress.lua`, `run_*.cfg`, `pick_*.lua`, `sample_client.jpg` (the approved sample).
- Python: `C:/Users/RobinKlimonow/AppData/Local/Programs/Python/Python314/python`.
- The scripts expect two junctions next to them in `work/`: `data` → `D:\mmo-armor-looks\data` and
  `tools` → `H:\mmo\tools`. Never delete through or into them.
- For the tests in the worktree, protoc is reached through the junction
  `D:/mmo-armor-looks/build/_deps/protobuf-build` → `H:/mmo/build/_deps/protobuf-build`.

## Client check recipe

1. `MMO_E2E_STACK=7`, `MMO_E2E_MYSQL_PASSWORD` from the dev config, then
   `tools/e2e/e2e_up.ps1 -BuildConfig Release -HostedMaps "0"` from `H:/mmo` (Release servers, no
   firewall prompts). Check first that the ports and `127.0.0.9` are free; another session may run a stack.
2. Create and dress characters with `bin/Release/e2e_client.exe --config <json> --script dress_<name>.lua
   --character <name>` (configs from `e2e/runtime/stack7/e2e_client.json`, own name and gender).
3. `python proxy.py 14424 600 127.0.0.9`, then `drive.ps1 -Name <name>`. The run config logs in,
   `pick_<name>.lua` selects the character and enters the world, the staff goes to the backpack with
   `PickupContainerItem(65295)` then `PickupContainerItem(65318)`, the UI is hidden, the camera orbits
   twice (far and close).
4. Tear down with `tools/e2e/e2e_down.ps1` (same `MMO_E2E_STACK`).

## Remaining tasks

Do them in this order, each for all four bodies, each checked in a preview and then in the client.

- [x] **Polish from the sample:** darken the robe cloth a notch; look at the elf bodies (man and woman) in
      the client, they were built but only the humans were photographed.
- [x] **Robes (7):** 144 Initiate's (d131), 161 Linen (d396), 15 Harmony (d15, green collar with gold
      trim), 102 Leyweave (d177), 116 Moth-Eaten Ritual (d112), 33 Acolyte (d143), 55 Luminous Aegis (d155).
      Reuse the robe cut; vary collar, hem, sleeves, cord and paint after each icon.
- [x] **Belts, cords, sashes:** 17 Harmony Sash (d17), 27 Copper Chain (d141), 99 Rough Leather (d84),
      101 Arcane Cord (d176), 134 Dawnmere Prayer Sash (d401), 153 Choirbinder's Sash (d402),
      175 Scarecrow's Sash (d121), 325 Trailwarden (d375), 333 Mirestalker (d383), 53 Belt of Sanctity
      (d153). Same tight fit as the innkeeper belt; each hides `Garb_Cord` and the shirts' own belts.
- [x] **Mail:** chests 26 (d140), 84 (d183), 133 (d230), 179 (d398), 146 (d232); legs 21 (d138), 85
      (d227), 148 (d233).
- [x] **Single pieces:** 94 Rough Leather Cap (d79, hood), 104 Mystic Apprentice's Cowl (d179), high
      boots 128 Reedwalker (d115) and 174 Furrow-Walker Boots (d397); colour fixes 16 Harmony Leggings (d16),
      145 Initiate's Pants (d132), 6 Recruit's Boots (d404), also 103 and 81.
- [x] **NPCs** that wear these displays change with them (looks d5, 10, 16, 12, 132, 168, 131, 161, 80,
      177, 140/138/22/141, 81, 84, 117): photograph a few in the client.
- [x] Extend `tools/tests/test_armor_looks.py` where a new rule appears; run it in the worktree.
- [x] Client pictures of the finished sets to the user.
- [ ] Fast gate once on the final commit, then `/ship` after `feature/more-npc-outfits` has landed.
      The data submodule branches must reach their GitHub `master` before the parent's gitlinks are
      pushed (see the memory note on submodule pointer landing). Pushing is done by the user.

## How the rest was built (2026-12-24, second session)

- New sub meshes on all four bodies. Robes: `Garb_Habit` (+ `Garb_HabitSun`), `Garb_Coat`, `Garb_Gown` with `Garb_Cape`,
  `Garb_Mantle`, `Garb_Lames`, `Garb_Brooch`, `Garb_CapeBrooch`, `Garb_Emblem` and the sashes `Garb_Sash*`. Mail: `Garb_Mail`,
  `Garb_MailSleeve`, `Garb_MailCollar`, `Garb_MailLames`, `Garb_MailFrogs`, `Garb_MailDiscs`, `Garb_MailBelt`. Bare arms and neck
  under tops without sleeves: `Garb_SkinArms`. Belts, boots and heads have parts of their own.
- A top that is cut close to the body hides `Naked_Body` and every shirt part and brings exactly one skin part back.
  `test_armor_looks.py` checks this, the skin tones, the calf under the new boots and the belts of the tops.
- Skirts fall over the wide tops of the cloth boots (`Boots_Battlemage_01`), otherwise their cuffs come through the hem.
  Measure this in the standing pose (`clearpose.py`, `posed.py`), not in the bind pose: the skirt follows the thighs more than
  the boots do, so a cut that is clean in the bind pose still showed up to 4 cm of boot in the client.
- Collars follow the bare neck of each body, not the widest place near it; brooches lie on what is outermost under them.
- Drawing the old tops in at the waist (`fieldpull.py`): the shirt goes close to the body, everything that lies on it (belt,
  buckle, pouch, apron) is shifted by one smooth field. Squeezing every vertex on its own, as in the sample, sank the buckle into
  the strap and let the shirt come through the apron. The normals lean with the smooth shift, not with single coarse triangles.
- Tooling in `work/`: `wear.py` (cuts), `*_paint.py` (pictures), `make.py` (one set on one body), `finals.py` (all pictures),
  `build2.py`, `disp_edit.py`, `beltover.py` (does a top come through the flat belts), `npcs.py` (looks of NPCs that change), `neckview.py` / `mneck.py` (necks from four sides).

## What the review found and how it was fixed

- **Elbows:** while running, the forearm came through the long sleeves (up to 50 cm² of skin). A sleeve needs rows around the
  elbow and the weights of the body there, and torso and sleeve are widened together in the running pose
  (`clearpose.elbows`). `elbowpose.py <key>` measures it; standing pictures do not show it.
- **Shoulder mantles:** the close tops hid `Bandit_Mantle` like a shirt part, so four worn mantles were invisible.
  They stay visible now, and `mantlefit.py` widens the mantle over all close tops and the shoulder lames.
- **Two belts:** six people wore a belt over a robe with a cord or sash of its own. Their belt was removed.
- The two rules are in the test: `test_no_piece_makes_another_slot_invisible` and `test_nobody_wears_two_belts`.
- To see the look of a person in the client, spawn a neutral creature, select it and `morph` it. On a player the worn
  equipment covers the look.

## Known and left as they are

- Calves and wide boots come through the back of a skirt while running (worst with Spellwalker's Treads).
- Bracers over the long sleeves of some robes, tabards of the mail girdles through robes.
- Mystic Apprentice's Cowl and Rough Leather Cap show no hair below the rim.
- The neckerchief of the training shirts and tunics (`Chest_Haven_Kerchief`, worn without a chest piece) comes through
  the shoulder cape of the hoods. It lies 2-3 cm above every robe, a cape over it would float on all of them.
  People do not have this: the hood comes after the shirt in their list of displays and hides the scarf.

## Hoods (2026-12-31)

`Garb_Cowl` (Mystic Apprentice's Cowl) and `Bandit_Hood` (Trailwarden, Mirestalker, Harmony and Gravewhisper Hood,
bandits, Thornhand enforcers, Backwater poachers) are one shape in two versions, built for each of the four bodies.
Rules, checked by `tools/tests/test_armor_looks.py`:

- The rim lies just above the brows and reaches over the forehead. Hoods hide the hair, so a high rim shows a bald head.
- The shoulder cape follows the outside of all robes, coats and collars, not the bare body.
- `Bandit_Hood` has pictures of its own (`Items/Armory/T_Hood_*`). Its material in the mesh belongs to the other bandit
  parts, so every display that shows it names an `Items/Armory/Hood_*.hmi` in `material_overrides`.

The pointed `Abbey_Hood` of the Hollow Choir is another costume and keeps its approved look.

## Notes

- `Models/Character/Human/Male/HumanMale_Body01.hmi` is reported missing in the client log; the
  unchanged male body mesh already references it. Not caused by this work.
- `DestroyItem(65295, 1)` did not remove the staff; moving it into the backpack works.
