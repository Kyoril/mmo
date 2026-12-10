# Warrior Weapon Paths — Design

Date: 2026-12-08 · Status: draft for approval · Branch: `feature/warrior-weapon-paths`

## Intent

The Warrior should keep tanking, but also get specializations built around weapon types, so that
the weapon a warrior commits to changes how the class plays. The first and most concrete one is a
spear warrior: fast attacks, reach, and lots of area damage. The other weapon types get their own
paths in the same talent tree.

Spears do not exist in the game yet. They have to be added as real items that can be looted,
bought, and later crafted (a future blacksmithing profession).

## Decisions made with the user

- **The talent path defines the specialization, the weapon is its requirement.** A warrior picks a
  path in the talent tree. That path's talents and abilities only work with its weapon type.
  Equipping a weapon does not by itself change any ability.
- **Four paths:** Spear, Two-Hander, Dual Wield, Bulwark (one-hander + shield, the tank path). The
  Warcry path is dissolved.
- **Spear core mechanic, "Momentum"** (working name; German *Schwung*):
  - Every hit with a spear has a chance to grant a buff: +5% attack speed for 30 s, stacking up to
    5 times (+25%).
  - It only procs while a spear is equipped.
  - Talent ranks raise the proc chance.
  - Every proc resets the duration to the full 30 s, **including at 5 stacks** (the stack count
    stays at 5).
  - Stacks are **never consumed** by abilities. They only run out when the warrior stops hitting.
    The user's reason: spending something you built up makes using abilities feel like a
    punishment.
- **What counts as a "hit"** for on-hit mechanics:
  - **Momentum:** rolls once per auto-attack and once per single-target weapon technique. An area
    ability (Spear Whirl, Impale) rolls **once per cast**, not per enemy hit.
  - **Shatter Armor:** applies to every target hit, because it is a per-enemy debuff.
  - **Weapon Mastery** (extra swing, stun) and **Frenzy:** auto-attacks only.
- **Spear reach:** auto-attacks with a spear reach further.
- **Spear area abilities**, e.g. a spear whirl.
- **Anti-abuse rule (hard requirement):** anything bound to a weapon type is removed as soon as the
  warrior changes or removes that weapon type:
  - buffs on the warrior,
  - debuffs the warrior applied to enemies. Effects from other players are untouched.
  - Weapon-bound procs do not fire without the weapon.
  - Weapon-bound abilities cannot be cast without the weapon.
- **Approach A** (below): the weapon requirement is a data property of spells and auras, enforced
  generically by the server.
- **Spears as items:** lootable, buyable, and prepared for later crafting.

## Goals

1. The engine supports weapon-type requirements on spells, auras and procs, enforced on the
   server, including removal on weapon change.
2. The weapon type contributes to auto-attack reach.
3. Spears exist as a weapon type, with items for levels 1–10, models, loot and vendors.
4. The Warrior talent tab is rebuilt into four weapon paths with distinct mechanics.

## Non-goals

- Blacksmithing or any crafting of spears. Spears only must not block it later.
- Weapon skill levels (WoW-style "Swords 1/300").
- Changing other classes. Scout dual wield keeps working as today. Spear proficiency stays on the
  classes that already have it.
- Reworking rage generation. Rage already comes from auto-attack damage dealt
  (`game_unit_s.cpp:4772`) and from damage taken (`game_unit_s.cpp:1062`). Faster spear attacks
  therefore already mean more rage.

## Anti-goals (failure even if it technically works)

- Swapping weapons to keep a weapon-bound buff or debuff that should be gone.
- A path whose only difference is numbers. Each path needs a mechanic you feel in play.
- Mechanics that make the player spend something they built up (no stack consumers on Momentum).
- Monsters reaching further against a spear warrior because the warrior's reach went up (see the
  reach section).

## Approaches considered

| | Approach | Trade-off | Verdict |
|---|---|---|---|
| **A** | Weapon requirement as a data property of `SpellEntry` (reuse `itemclass` / `itemsubclassmask`), enforced on cast, on proc, and on weapon change | Fully data-driven, every future weapon path is covered automatically, spell tooling already knows the fields. Needs changes in three server places. | **Chosen** |
| B | Hidden "weapon stance" aura granted by equipping, talents gated by the existing TargetHasAura condition | Reuses more existing code, but still needs new "remove dependents" logic. Awkward for debuffs on enemies, and hidden auras to debug. | Rejected |
| C | Hardcoded per-ability weapon checks in C++ | Quickest for the first path, but repeated per path. One forgotten check is an exploit, which contradicts the anti-abuse rule. | Rejected |

## Part 1 — Engine: weapon requirements and reach

### Today

- `SpellEntry.itemclass` (16) and `itemsubclassmask` (17) exist.
  `GameItemS::IsCompatibleWithSpell` (`game_item_s.cpp:60`) checks `mask & (1 << subclass)`, but
  **nothing calls it**, and no cast check reads these fields.
- Proficiency spells 125–137 carry WoW-style `itemclass`/mask values that do not match this
  project's subclass ids.
- Shield Slam (142) has itemclass 2 / mask `0x240`, so "requires shield" is not enforced, and the
  mask also covers subclass 6.
- No aura reacts to the equipped weapon. Effect conditions only support
  TargetHasAura / MissingAuraFromCaster.
- `GameUnitS::GetMeleeReach()` (`game_unit_s.cpp:3341`) = 2.0 + scale × 0.5. Range checks
  **add both sides' reach**: `GetMeleeReach() + victim->GetMeleeReach()`. The only auto-attack
  swing range check is `game_unit_s.cpp:4527`; creature AI repeats the sum in many places.
- Item subclass ids are **global** across item classes (1–27 today; Shield is 9). Item class ids:
  Weapon 1, Armor 2 (not WoW's 2/4). Masks are `1 << subclass` in a uint32, so subclass ids above
  31 cannot be masked.
- `GameItemS::IsCompatibleWithSpell` treats `itemclass != -1` as "has requirement"
  (`game_item_s.cpp:62`), but 427 of 442 spells leave `itemclass` unset (= 0). It must be fixed to
  `itemclass != 0` before use.

### Requirement semantics

- A spell with `itemclass != 0` requires a matching equipped item:
  - **Weapon class:** the **main-hand** item's subclass must be in `itemsubclassmask`.
  - **Armor class (shields):** the **off-hand** item's subclass must be in `itemsubclassmask`.
- **Dual wield needs an extra flag.** "Holding two weapons" cannot be expressed by a subclass mask,
  because a one-hander plus a shield would also match. Add a spell attribute flag
  *RequiresOffhandWeapon*: the off-hand slot must hold a weapon (item class Weapon).
- Masks must be written with this project's subclass ids (`item_subclasses.data`), not WoW ids.
- **A broken item counts as not equipped** (user ruling 2026-12-09). An item with durability 0
  (and max durability > 0) satisfies no weapon requirement, exactly like an item the player lacks
  the proficiency for: weapon-bound buffs and the player's weapon-bound debuffs are removed,
  weapon-bound passives are suspended (no procs), bound spells cannot be cast, and the spear reach
  bonus does not apply. Repairing it restores all of this (repair reapplies the item's stats, which
  arms the revalidation). Code that later lowers durability to 0 on an equipped item must call
  `ApplyItemStats(item, false)` right before, so the revalidation runs.

### Enforcement points

1. **Casting.**
   - Active spells whose requirement is not met fail with a cast result such as "requires X
     equipped". Reuse a matching existing `spell_cast_result` if there is one; otherwise add one,
     which is a protocol consideration (see below).
   - Passive and proficiency spells must not be blocked by this check. Either clear their stale
     WoW-style `itemclass`/mask values in data, or exempt passive spells. The first is cleaner,
     and data consistency is checked by a test.
2. **Procs.** In `AuraContainer::HandleProc` (called from `GameUnitS::TriggerProcEvent`,
   `game_unit_s.cpp:4898`), a proc aura whose spell has a weapon requirement does not proc while
   the owner's equipment fails it.
3. **Weapon change** (equip, unequip, swap, item destroyed, class switch disabling items). Hooking
   `EquipmentManager::ApplyEquipmentEffects` / `RemoveEquipmentEffects` is **not enough**: an item
   added straight into an equipment slot (`inventory.cpp:229-233`), an item removed or destroyed
   from one (`inventory.cpp:401-407`) and a class switch (`RevalidateEquippedItems`,
   `inventory.cpp:976`) bypass them. All of these do pass through `GamePlayerS::ApplyItemStats`.
   Also, a swap runs Remove before Apply, so a check inside Remove would see an empty main hand in
   the middle of a spear→spear swap. Therefore: **mark the weapon state dirty** whenever a main-hand
   or off-hand item's stats are applied or removed, and **re-validate once after the inventory
   operation completes** (deferred to the end of the operation or the next update tick, my call).
   Re-validation then does:
   - **Own auras:** every aura on the warrior whose source spell has a weapon requirement and that
     the warrior cast is removed if the requirement now fails.
   - **Auras on others:** every weapon-bound aura the warrior applied to other units is removed
     under the same condition. This needs the caster to know where its weapon-bound auras are: a
     caster-side list of weak references to affected units, similar to `m_singleTargetAuras`
     (`game_unit_s.h:2224`). Use `RemoveAllAurasFromCaster(casterGuid, spellId)` on each.
   - Removal happens even if the warrior swaps to a weapon of the *same* path, if its subclass is
     not in the mask. A spear → spear swap keeps everything.
4. **Talent passives** that are gated by the weapon (for example "+10% crit with axes") are passive
   auras on the warrior. Gate them by the weapon, not remove them: the aura stays learned
   but its effect is inactive while the requirement fails. Use the same evaluation, so a
   passive's modifiers are applied and unapplied on weapon change. This is the one exception to
   "remove": a talent must not be unlearned by a weapon swap.

5. **Once-per-cast procs.** Spell hits raise proc events per target, so an area ability would roll
   Momentum once per enemy. A new attribute flag *ProcOncePerCast* on the proc aura's spell limits
   it to one roll per spell execution (auto-attacks are unaffected). This implements the
   "rolls once per cast" decision.
6. **Passive spells are not cast-checked.** Passives are activated through a cast when learned. A
   weapon-bound passive learned without the weapon must still be learned (suspended), not fail.

### Reach

- Add `optional float melee_reach_bonus` to `ItemSubclassEntry` (`item_subclasses.proto`).
  Spear: **+1.5** (my call, to be tuned in play).
- Add `GameUnitS::GetMeleeAttackReach()` = `GetMeleeReach()` + the main-hand weapon subclass bonus
  (players only, 0 for creatures).
- Use the attack reach **only on the attacker side** of the auto-attack swing range check
  (`game_unit_s.cpp:4527`): `GetMeleeAttackReach() + victim->GetMeleeReach()`. Creatures
  attacking the player keep using the player's plain `GetMeleeReach()`. This keeps the anti-goal
  "monsters reach further".
- The client has no auto-attack range logic of its own; it reacts to the server's
  `attack_swing_event::OutOfRange` (`src/mmo_client/game_states/world_state.cpp:5427`). Nothing has
  to change there. Adding client-side range prediction is out of scope.
- Abilities keep their own ranges. The reach bonus applies to auto-attacks only, as the user asked.

### Protocol

- Item subclass and spell fields are game data, not wire format.
- A new `spell_cast_result` value **is** a wire change: bump `game::ProtocolVersion`, run
  `tools/protocol_version_check.py --update`, and record it in `docs/protocol_versions.md`.

### Tests

Unit tests in `src/tests/game_server_tests/`:
- cast blocked or allowed per weapon,
- proc gated per weapon,
- own buff removed on swap,
- debuff on an enemy removed on the caster's swap, while another caster's identical debuff stays,
- Momentum stack/refresh at 5 stacks,
- attacker-only reach.

Plus a data test that no spell carries an `itemclass`/mask that references a non-existent subclass.

## Part 2 — Spears as items

- **Weapon subclass:** a new subclass *Spear*:
  - item class Weapon, `requiredproficiency` 15 (proficiency "Spear" already exists, unused),
  - two-handed (`inventory_type::TwoHandedWeapon`),
  - `melee_reach_bonus` 1.5,
  - swing/impact sounds.
  - Id: **28**, the next free global subclass id (ids are global; verify at build time).
  - Glaives and halberds are visual variants of this one subclass, so the path mechanic hangs on
    exactly one subclass (my call).
- **Animation:** `attackanimation` should be thrust clips. No spear thrust clips are known to
  exist, and the two-handed subclasses (2, 4, 6) have an empty `attackanimation` list too (they
  fall back to the unarmed attack, `game_player_c.cpp:168-190`). Spears start the same way: check
  the character rigs for any usable thrust or two-handed clip and use it if present; otherwise ship
  with the fallback and record thrust animations as a follow-up (my call).
- **Models:** no spear weapon meshes exist (only the Dreamscape "TowerSpear" decoration). Source at
  least three distinct spear/polearm meshes (simple spear, winged spear, glaive/halberd) through the
  existing import pipelines (Fab/kit import, see memories `unreal-kit-import`, `fab-creature-import`;
  or generated, `splat-to-weapon-mesh`). Item displays per the `mmo-item-designer` skill. Icons are
  generated per that skill.
- **Items:** one spear per level band 1–10 across common/uncommon/rare. Damage/delay is balanced
  against existing two-handed weapons of the same level via the item designer's balance guidelines.
  Spears should be slightly faster than two-handed swords/axes, with lower damage per hit. Around
  8–10 items total (my call).
- **Loot:** add the spears to the creature loot modules (family base + level band, see memory
  `creature-loot-design`), at the same weight as the other two-handed weapons of the band.
- **Vendors:** add common-quality spears to the existing weapon vendors in the starting areas.
- **Crafting hook:** nothing to build. Spears are ordinary items, so a future Blacksmithing
  profession can reference them like Tailoring references its products.
- **Localization:** subclass and item names in all locales. deDE uses Ihr/Euch address where text
  addresses the player.

### As built (2026-12-09)

- **Subclass:** 28 "Spear", item class 1, `requiredproficiency` 15, `melee_reach_bonus` 1.5. Sounds
  and `readyanimation` "2HReady" are copied from Two-Handed Sword (subclass 2).
- **Attack animation:** `attackanimation` is empty. The player rigs only have Attack_1H_01/02 and
  UnarmedAttack01, with no thrust or two-handed clip, so spears fall back to the unarmed attack.
  Follow-up: spear thrust animations. HumanMale also lacks a 2HReady clip, so males hold the spear
  one-handed near the face (same as staves today).
- **Tooltips:** no subclass name is shown (`ItemInfo::GetItemSubClassName` is a stub). The
  "Requires: Spear" proficiency line names the type.
- **Meshes** (Blender, low-poly, 620–876 triangles, 2.12–2.18 m, grip at origin), in
  `Models/Character/Items/Weapons/`:
  - `Spear_01.hmsh` (leaf blade),
  - `Spear_Winged_01.hmsh` (winged blade, tassel),
  - `Glaive_01.hmsh` (curved blade, back spike).
  - Shared material `Spear_Atlas_01_Inst.hmi` on `Weapon_Base.hmat`, with
    `T_Spear_Atlas_01_{Bl_D,MR,N}.htex`.
  - Attachment: drawn on `hand_r`, sheathed on `Back_M`.
- **Items** (id / display id):
  - Worn Spear 189 / 248,
  - Militia Spear 190 / 249,
  - Pikeman's Spear 191 / 250,
  - Ashwood Glaive 192 / 251,
  - Kingsroad Pike 193 / 252,
  - Wingblade Spear 194 / 253,
  - Westwatch Halberd 195 / 254,
  - Marrowpiercer 196 / 255.
  - Delays 2600–2900 ms.
- **Sources:**
  - Vendor 4 (Human Start Area weapon vendor) sells Militia Spear, Pikeman's Spear and Ashwood Glaive.
  - Trash Loot (20) drops Worn Spear at 15.89.
  - Open World Greens (18) drop the three greens at 5.0.
  - Ossuar's table (29) drops Marrowpiercer as an equal-chance pick (0.0).
  - Table 29 is also linked by Brother Oswin (unit 86), so he drops it too. This is pre-existing
    table sharing.
- **Data test:** `tools/tests/test_spear_items.py`.

## Part 3 — Warrior talent tree with four paths

### Structure

- The tab keeps the constellation layout and the 9-point rule. The capstone needs 6 points, so a
  warrior can take one path to its capstone and spend the rest in the hub or tier-1 nodes of
  another path. The path is the specialization; no separate spec system is introduced.
- Layout and UI grow from 3 to **4 paths** of the existing 9-slot pattern (`SLOTS` /
  `PATH_ANGLES`, `author_talent_trees.py:105-117`). **No hub nodes** are added; the hub stays the
  class emblem (my call, to avoid new node handling and a tighter point budget).
- Warcry is dissolved: Battlecry (9) and Demoralizing Shout (217) are trainer spells and **stay
  baseline on the trainer**. The Warcry talents move into the path whose fantasy they fit or are
  dropped (for example Battle Trance to Two-Hander, Boiling Blood to Dual Wield, Thundering Charge to
  Spear) (my call; final assignment left to the builder).
- Shield Slam (142) **stays on the trainer** and only gains its shield requirement, so no spell has
  to be unlearned on rollout (my call).
- **Source of truth:** `tools/talent_trees/author_talent_trees.py` (WARRIOR block), validated by
  `tools/tests/test_talent_trees.py`. The constellation geometry for four paths and the talent UI
  must accept four paths. The other classes keep three.
- **Every node in a weapon path carries its path's weapon requirement** (Part 1 semantics):
  - the path's granted abilities are castable only with the weapon,
  - its proc talents only proc with it,
  - its passive modifiers are inactive without it.
- **New signature abilities are granted by path talents** (like Cleave/Last Stand today), not by
  the trainer. The trainer keeps today's kit unchanged apart from Shield Slam's requirement.
- **Existing Warrior talent choices become invalid.** On rollout every Warrior's talents in this
  tab are reset and the points refunded. Talent reset support already exists in the server (see
  `game_player_s.cpp`). A migration or login-time check must apply it once to all Warrior
  characters.

### Path content

The mechanics are what the user approved. Exact numbers, node placement and the remaining talents
are the builder's job, subject to the rules above. Existing talents are reused where they fit.

**Spear (new)**
- *Momentum* talent (2–3 ranks, proc chance about 10/20/30%, my call): exactly as in "Decisions".
- *Spear Whirl* (German *Speerwirbel*): AoE around the warrior, radius extended by the spear reach
  bonus.
- *Impale* (German *Durchbohren*): a line thrust that also hits enemies behind the target.
- Optional reach talent: a further small auto-attack reach bonus.
- Capstone: something that pays off sustained Momentum. It must not consume stacks.

**Two-Hander (absorbs today's Blade path)**
- *Shatter Armor* (German *Rüstung zerschmettern*): each two-hand hit applies −3% armor on the
  target, stacking 5 times. It is a weapon-bound debuff and is removed on weapon change.
- *Weapon Mastery*: one talent whose bonus depends on the two-hand subclass:
  - axe: more crit,
  - sword: chance for an extra swing,
  - mace: chance for a short stun.
- Keeps Execute/Rend synergies (Headsman, Jagged Edge, Open Veins).
- A line ground-slam ability. Note: no rig has a ground-slam clip today (memory
  `warrior-spell-visuals-rebuild`), so the visual is a follow-up.
- Capstone: Cleave or a heavy-hit successor.

**Dual Wield**
- *Frenzy*: off-hand hits generate extra rage, and above 50 rage the warrior deals more damage.
- Off-hand damage talents. This matches the earlier decision that dual wield grows via off-hand
  damage.
- *Twin Strike*: hits with both weapons.
- Requirement: RequiresOffhandWeapon flag plus a main-hand one-hand weapon mask.
- Capstone: Berserker's Oath fits here.

**Bulwark (tank, kept)**
- One-hander + shield. Shield Slam (trainer) and the path's abilities require a shield (fix Shield
  Slam's mask to shield only, `1 << 9`).
- Today's Bulwark talents stay. The two placeholders (Iron Answer, Mirrored Shield) get real
  effects.
- Capstone: Last Stand.

### As built (2026-12-09)

Source of truth: the WARRIOR block in `tools/talent_trees/author_talent_trees.py`; checks in
`tools/tests/test_talent_trees.py` and `src/tests/game_server_tests/warrior_paths_test.cpp`
(`[warrior_paths]`, loads the real `data/editor` data and skips where it is missing, for
example on the Linux gate).

**Layout.** Four paths of the existing 9-slot pattern, in angle order upper left, upper right,
lower right, lower left: Spear, Two-Hander, Dual Wield, Bulwark. No hub nodes. 36 talents, no
placeholders. Locale keys `TALENT_PATH_SPEAR`, `TALENT_PATH_ARMS` (Two-Hander),
`TALENT_PATH_BATTLE` (Dual Wield, orange accent), `TALENT_PATH_PROTECTION` (Bulwark).

**Weapon masks** (every rank and extra spell of a path carries its requirement; Weapon Mastery's
sub-passives keep their own subclass masks):

| Path | Item class | Subclass mask |
|---|---|---|
| Spear | 1 | `1 << 28` |
| Two-Hander | 1 | `0x54` (two-handed axe, mace, sword) |
| Dual Wield | 1 | `0xAA` plus RequiresOffhandWeapon (attr b `0x1000`) |
| Bulwark | 2 | `0x200` (shield) |

**Spear** (icons: Nature, green): Momentum 249 (spells 1128-1130, buff 1131, proc on auto
attack, stacks attack speed, ScaleWithStacks); Thundering Charge 36 (213); Spear Whirl 250
(1132, area around the caster, radius extended by reach); Impale 251 (1133, LineEnemy);
Spear Mastery 252 (1134); Whirling Momentum 253 (1135, ProcOncePerCast); Keen Point 254 (1136);
Battle Rhythm 255 (1137); capstone Spear Storm 256 (1138, damage +10% per Momentum stack,
does not consume stacks).

**Two-Hander** (BloodCombat, red): Jagged Edge, Lingering Wounds, Open Veins, Battle Trance
(moved from Warcry), Headsman, Cleave 209; Shatter Armor 257 (1139, debuff Shattered Armor 1140,
-3% armor, 5 stacks, ScaleWithStacks, ModResistancePct); Weapon Mastery 258 (1141, subs: axe
1142 crit +5, sword 1143/1144 extra attack 8% with 3 s cooldown, mace 1145/1146 stun 1.5 s
6% with 10 s cooldown); Earthsplitter 259 (1147, LineEnemy ground slam).

**Dual Wield** (Fire, orange): Boiling Blood 129, Frenzy 260 (1148/1149, off-hand hits give
+2/+4 rage via energize 1150/1151, plus +5/+10% damage while rage is 50 or more,
ModDamageDonePctAbovePower), Economy of Motion 8, Honed Steel 33, Twin Strike 261 (1152, two
WeaponPercentDamage 70% effects, main and off-hand), Ambidexterity 262 (1153, +15% crit on
Twin Strike), Voice of the Warhost 131, Wounded Pride 134 (real: crit taken gives +15% damage
for 8 s, buff 1154), capstone Berserker's Oath 135.

**Bulwark** (Frost, blue): the existing talents (Ironhide, Unyielding Glare, Shield Discipline,
Battle Hardened, Read the Blade, Hold the Line, capstone Last Stand 205) now require a shield.
The placeholders became real: Iron Answer 127/1112 (dodge or block triggers a 75% weapon
counterattack 1155, 4 s internal cooldown, threat multiplier 3.0) and Mirrored Shield 128/1113
(active, 10 rage, 45 s cooldown, 4 s of immunity to all magic schools).

**Retired.** Talents 37, 123, 124, 130, 133 are gone; their rank spells (1104, 1105, 215, 1121,
1125) are in `RETIRED_RANK_SPELLS` and neutered. Battlecry, Demoralizing Shout and Shield Slam
stay on the trainer (Shield Slam now needs a shield).

**Rollout.** Migration `data/realm/updates/20261209_1_reset_warrior_talents.sql` deletes all
Warrior (class 1) rows from `character_talents`, so every warrior gets the points refunded; the
history INSERT is in `realm_db_schema_full.sql`.

**Engine additions** (all additive; no packet or protocol change):
- `ScaleWithStacks`: spell attribute b `1 << 14`; the aura's effect magnitude scales with the
  stack count (Momentum, Shattered Armor).
- Armor aura modifiers (flat and percent) now also apply to creatures.
- Aura type `ModMeleeCritChance` = 48 and `ModDamageDonePctAbovePower` = 49 (misc a = power
  type, misc b = threshold), appended after `DrainVigor` 47.
- Target type `LineEnemy` = 20: enemies on a line along the caster's facing, nearest first,
  capped by `maxtargets`.
- Off-hand weapon damage: `WeaponPercentDamage` with miscvaluea 1 uses the off-hand weapon;
  a broken off-hand deals nothing. Its hit also raises `DoneOffhandAttack` on the attacker, so
  Frenzy procs on Twin Strike.
- `ModMeleeCritChance` is included in the replicated `MeleeCritChance` field (character sheet).
- Frenzy's damage bonus checks rage at hit time, i.e. after the ability's cost is paid, so the
  50-rage threshold needs 50 rage left after the cost (design note, intended).
- A talent's `TriggerSpell` sub-auras are removed together with the talent.
- `DamageImmunity` miscvaluea is a school mask (bit = school); 0 keeps the old behaviour of
  the spell's own school. The spell editor has a "School Mask" field.

**User decisions during execution.**
- One icon family per path, every node and extra spell: Spear `T_Icon_Nature` (green),
  Two-Hander `T_Icon_BloodCombat` (red), Dual Wield `T_Icon_Fire` (orange), Bulwark
  `T_Icon_Frost` (blue). No two talent nodes share an icon. Last Stand got a round shield icon
  of its own ("Bulwark braucht ein anderes Icon").
- German text of the whole Warrior tab uses Ihr/Euch/Euer.
- Spear audio-visuals (task 13): visualizations 158 Spear Whirl, 159 Impale, 160 Spear Storm,
  161 Momentum (new comet-arc sprite `Particle_Sweep`); sounds 454-457 with the "balanced"
  mixes for Whirl, Impale and Storm, and the "soft" mix for Momentum (it procs often). See
  `docs/warrior_spell_visuals.md`.

**Deviations from the plan.**
- Mirrored Shield is magic immunity for 4 s, not a spell reflect (no reflect mechanic exists).
- Whirling Momentum hangs off Spear Whirl: Thundering Charge sits in slot A2 and Spear Whirl
  in A3, swapped from the first slot table.

**Follow-ups.**
- Dedicated visuals and animations: Earthsplitter reuses Cleave's visualization (37), Twin
  Strike reuses Scout's Twin Slash (103); Impale's impact effect only shows on the explicit
  target, not on all line targets.
- Thrust and spin animations: no rig has such clips and the Orc rigs barely animate.
- Look at the spear visual and sound timing in the client; delays are estimates, not tuned.
- Dual-wield off-hand auto-attack still swings with a broken off-hand: `HasOffhandWeapon`
  counts broken weapons (game_unit_s.cpp, auto-attack and miss penalty).
- Unyielding Glare does not raise Iron Answer's threat, because the counterattack has no
  family flag.
- `DamageImmunity` has no shift range guard for the school mask, and the editor takes it as a
  decimal value rather than a hex mask.
- The `[warrior_paths]` tests need `data/editor` and skip on the Linux gate.

## Order of work

1. Part 1 (engine). Parts 2 and 3 depend on its data semantics.
2. Part 2 (spears) can start in parallel with Part 1, because it only needs the new subclass. The
   reach field lands with Part 1.
3. Part 3 (talent tree) after 1 and 2.
4. Blacksmithing later, as its own project.

Each part is its own implementation plan and its own feature branch merge.

## Left to the builder

- exact numbers, node placement and the unlisted talents,
- spell ids and visuals for the new abilities,
- spear model sourcing and item stats,
- the client-side range indicator details,
- choosing between clearing the stale WoW masks and exempting passives (clearing preferred).
