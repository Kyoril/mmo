# Two-handed weapons for levels 6-10

Approved by the user on 2026-12-11 ("Ja, so bauen").

## Why

The Warrior's Two-Hander path (see [the weapon paths design](2026-12-08-warrior-weapon-paths-design.md))
has no weapon above starter level. With the white Bastard Sword a level 10 Warrior does about 35 DPS
against a level 10 target, where Dual Wield does 66 and Spear 63. Cinderfang Axe (item 42) has no source.
The existing two-handers also have no model and swing with the unarmed animation.

## Goals

- One green two-hander each for levels 6, 7 and 8, and one blue for level 10, all obtainable.
- Every two-handed sword, axe and mace is visible in the hand and on the back, and swings like a weapon.

## Non-goals

- Closing the rest of the gap to the other paths. The path stays 10-27% behind outside boss fights; that
  belongs in the talents, because a stronger weapon would be too good against bosses.
- Two-handed attack clips. The human rigs have none except the spear's.
- Staves, which have the same missing swing.

## Approaches

1. **Data plus simple meshes (chosen).** Values, loot, icons, three low-poly meshes that share the spear
   atlas, and the one-handed swing as an interim animation.
2. Values and loot only. Faster, but the weapons stay invisible.

## The weapons

Damage is physical, inventory type 17, stats Strength / Stamina.

| Name | deDE | Subclass | Quality | ilvl / req | Damage | Delay | Str / Sta | Source |
|---|---|---|---|---|---|---|---|---|
| Kingsroad Greatsword | Königsstraßen-Großschwert | 2 | green | 11 / 6 | 14-25 | 3000 | 2 / 1 | loot 18 |
| Poacher's Greataxe | Wilderer-Spaltaxt | 6 | green | 12 / 7 | 17-31 | 3400 | 2 / 2 | loot 18 |
| Westwatch Warhammer | Westwacht-Kriegshammer | 4 | green | 13 / 8 | 18-33 | 3500 | 3 / 1 | loot 18 |
| Cinderfang Axe (item 42) | Aschenzahn-Axt | 6 | blue | 15 / 10 | 24-43 | 3500 | 4 / 3 | loot 28 (Sevrin Wax, Cantor Veyr) |

- Binding, prices and durability follow the spear of the same level (193, 194, 195, 196).
- Greens drop at 5.0 in loot 18, like its other entries. Cinderfang Axe shares the equal-chance boss
  group of loot 28.
- Cinderfang Axe's equip effect (spells 53 and 54) becomes: melee auto attacks have an 18% chance to deal
  55 fire damage. It was 35% for 15 on all melee attacks.

## Models and animation

- `Greatsword_01`, `Greataxe_01`, `Maul_01`, at most 1200 triangles, on `Spear_Atlas_01_Inst.hmi`.
- The older two-handers get them too: 20 and 111 the sword, 112 and 42 the axe, 113 the maul.
- Subclasses 2, 4 and 6 get `Attack_1H_01`. The weapons use the one-handed sword grip; the axe is turned by
  180 degrees in the hand, because otherwise its back leads the swing.

## Expected strength

Simulated (level 10, 120 s on Veyr and on a level 10 target, 30 s on 3 targets, 40 s on 5), not measured
on a server:

| | Veyr | Level 10 | 3 targets | 5 targets |
|---|---|---|---|---|
| Green two-handers | 20-22 | 43-48 | 54-62 | 54-57 |
| Cinderfang Axe | 26.6 | 57.1 | 73.7 | 70.4 |
| Dual Wield | 26.9 | 65.7 | 80.1 | 81.8 |
| Marrowpiercer | 26.4 | 63.3 | 86.1 | 96.9 |
