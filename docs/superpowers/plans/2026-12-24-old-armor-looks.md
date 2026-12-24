# Old Armour Looks Implementation Plan

> **For agentic workers:** execute task by task in this session (superpowers:executing-plans). The user has approved the
> design and asked to start; the stop for approval is Task 4.

> Done; the second half is described in [the continuation plan](2026-12-24-old-armor-looks-continuation.md).

**Goal:** About 35 older armour items look on the character like on their icon.

**Architecture:** One-off Python scripts (kept outside the repository) cut garments from the body meshes, paint their
pictures and append them as hidden sub meshes to the four player bodies. Item displays show them and set the materials.
The repository gets the data and the test.

**Tech Stack:** numpy, scipy, Pillow, moderngl; `tools/world/worldkit`; HMSH `SUBM` chunks, HTEX BC3/BC5, HMI instances.

**Spec:** [the design](../specs/2026-12-24-old-armor-looks-design.md)

## Global Constraints

- Belts at most 2 cm off the cloth below them, robes at most 1.2 cm off the body at the waist.
- Robe hem at the calf (between knee and ankle), sleeve end on the forearm.
- Existing chunks of a body mesh keep their bytes, except the drawn-in tops.
- Hidden new parts name a material that is loaded anyway; the display brings the real one.
- `item_displays.data`: only changed rows are written anew, client and editor tables stay identical.
- No scripts in `tools/`, no paid image generation.

## Review Focus

- Sitting, casting and running: knees, thighs or elbows must not come through the robe.
- A belt over every kind of top (bare, bodice, jerkin, starter shirt, robe, mail) is neither buried nor a hoop.
- A robe together with trousers, high boots, gloves and bracers of other sets.
- Elves: long hair and own meshes, no missing part.
- People who already wear the changed displays (13 looks) still look dressed.

### Task 1: The robe

**Files:** the four `Models/Character/**/*.hmsh`, `Models|Textures/Character/Items/Garb/` in `data/client`

- [x] Cut `Garb_Robe` (torso, skirt, sleeves, folded-back hood) from each body, hidden by default
- [x] Offline pictures: front, side, back, close-up; idle, run, sit and cast poses without skin through cloth
- [x] Paint the frayed cloth: colour with torn hem as mask, soft normals, metal and gloss

### Task 2: Belt, bracers, trousers

- [x] `Garb_Belt` (narrow leather with buckle) and `Garb_Bracers` (wrapped cloth) on all four bodies
- [x] Draw `Bandit_Jerkin` and `Chest_Haven_Citizen` in at the waist
- [x] Trousers of the set as a `Legs` layer, torn at the hem like the icon

### Task 3: Displays and test

**Files:** `data/editor/data/item_displays.data`, `data/client/ClientDB/item_displays.data`, `tools/tests/test_armor_looks.py`

- [ ] ~~`test_robes_show_a_robe`~~, ~~`test_belts_lie_close`~~: not written. The rules for close tops, their skin and the belts
  of the tops in `test_armor_looks.py` cover the mistakes that happened; the fit is measured in the poses when building.
- [x] Rows 135, 12, 134, 136, 161; both tables identical

### Task 4: Sample in the client

- [x] Man and woman in the Frayed set and the Innkeeper's Belt in the client, standing and moving, send the pictures
- [x] **Stop: the user approves the sample**

### Task 5: The rest in the approved style

- [x] Seven robes, then belts, cords and sashes, then mail, then the single pieces, each checked against its icon
- [x] Client pictures, `python tools/tests/test_armor_looks.py`, commit (the fast gate runs once, right before landing)
