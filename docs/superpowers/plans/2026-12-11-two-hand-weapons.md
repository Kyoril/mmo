# Two-handed Weapons Implementation Plan

> Executed inline in the session that wrote it (superpowers:executing-plans).

**Goal:** Four obtainable two-handers for levels 6-10, and models plus a weapon swing for every two-hander.

**Architecture:** Content only. One data test pins the values; scratchpad scripts model the meshes and
write the protobuf data.

**Tech Stack:** protobuf game data, Blender 5.2, `mmo_edit --import-fbx`, Python 3.14 unittest.

**Spec:** `docs/superpowers/specs/2026-12-11-two-hand-weapons-design.md`

## Global Constraints

- Worktree `D:/mmo-two-hand`, branch `feature/two-hand-weapons` in the main repo and both data submodules.
- One-off scripts stay in the scratchpad. Nothing is pushed.
- Files that also exist in `data/client/ClientDB/` are written byte-identically there.
- Icons come from the image-generation connector. German texts use Ihr/Euch/Euer.

## Review Focus

1. A clip or mesh the rig lacks fails silently: the test checks the clip in both rigs and that meshes exist.
2. Both hands and the body: the weapon must not cut through head or floor, drawn or sheathed. Checked by eye.
3. Cinderfang Axe in an existing inventory: it keeps id 42, so it changes in place.
4. New entries dilute loot 18 and 28: simulate 100k rolls before and after.
5. ClientDB drift: the test compares bytes.

## Tasks

- [ ] **1. Test first.** `tools/tests/test_two_hand_weapons.py`: item values, display mesh and icon for all
  eight two-handers, subclass clips, proc spells, loot rows, ClientDB equality. Run it, see it fail.
- [ ] **2. Meshes.** Grip at the origin, blade along +Z, flat faces on X. Import, check triangles, bounds
  and winding, then look at them on both human models, drawn and sheathed.
- [ ] **3. Icons** for the three new items.
- [ ] **4. Data.** Items, displays, subclass clips, spells 53 and 54, loot 18 and 28.
- [ ] **5. Verify.** Data test, loot simulation, combat simulation, fast gate. Commit data, then gitlinks.
