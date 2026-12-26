<overview>
The spell authoring surface is centered on `src/shared/proto_data/spells.proto`, but real spell work almost always depends on adjacent protobuf datasets. Use this reference to understand which files must be inspected together before creating or editing a spell.
</overview>

<primary_schema>
The main spell dataset is `data/editor/data/spells.data`, backed by `src/shared/proto_data/spells.proto`.

Important top-level `SpellEntry` fields:

- `id`, `name`, `description`, `icon`, `auratext`
- `attributes` as repeated bitfield words
- `effects` as repeated `SpellEffect`
- cast and cost fields: `casttime`, `powertype`, `cost`, `costpct`
- level fields: `baselevel`, `spelllevel`, `maxlevel`
- school and damage class: `spellSchool`, `dmgclass`, `mechanic`
- range and target location: `minrange`, `maxrange`, `rangetype`, `targetmap`, `targetx`, `targety`, `targetz`, `targeto`
- cooldown fields: `cooldown`, `category`, `categorycooldown`, `cooldownflags`
- proc fields: `procflags`, `procchance`, `proccharges`, `procschool`, `procfamily`, `procfamilyflags`, `procexflags`, `procpermin`, `proccooldown`
- stacking fields: `stackamount`, `stacking_rule`, `stacking_category_id`, `extend_duration`, `stack_reset_policy`
- restrictions: `racemask`, `classmask`, `reagents`
- relationships: `additionalspells`, `baseid`, `prevspell`, `nextspell`, `visualization_id`
</primary_schema>

<description_placeholders>
`description` and `auratext` (and their `_loc` translations) are run through the client's spell text formatter (`src/shared/game_client/spell_text_formatter.h`). A placeholder is `$`, an optional spell id, a token and, for indexed tokens, one zero-based effect index digit. An omitted index reuses the previous one.

- `$s0` effect points ("min - max" when they differ), `$m0` / `$M0` minimum / maximum
- `$o0` total over the duration (points x ticks). On a `PeriodicTriggerSpell` effect it totals the triggered spell's first damage or heal effect over all ticks instead
- `$t0` number of ticks of a periodic effect (duration / amplitude)
- `$d` / `$D` spell duration, `$i0` / `$I0` tick interval (lower case = precise)
- `$152s0` reads the value from spell 152 instead, at the reader's level clamped to spell 152's own level range. Use it whenever a spell's numbers live in a triggered, proc'd or companion spell (Fire Barrage 150 reads its projectile 152)
- `$n` the name of the spell itself, `$77n` the name of spell 77, in the reader's language. **Never write the name of another spell, talent or aura into a spell text**, in no language: write `$77n`. German puts it in quotation marks (`„$77n“`), Russian in `«$77n»` (it is not declined, so give it a carrier word: `способности «$77n»`), English and French use none
- `$$` is a literal dollar sign

Broken placeholders (unknown token, unknown spell id) are written back verbatim. `tools/tests/test_spell_text_placeholders.py` lints every spell text, so run it after editing descriptions.
</description_placeholders>

<effect_schema>
Each `SpellEffect` entry is indexed and contains the execution payload for one effect slot.

Most important fields:

- `index`, `type`
- `basepoints`, `diesides`, `basedice`, `diceperlevel`, `pointsperlevel`, `pointspercombopoint`
- `targeta`, `targetb`, `radius`, `chaintarget`
- `aura`, `amplitude`
- `itemtype`, `miscvaluea`, `miscvalueb`
- `triggerspell`, `summonunit`
- `multiplevalue`, `affectmask`
- `powerbonustype`, `powerbonusfactor`
- `conditiontype`, `conditionvalue`, `conditiontarget` (data-driven conditional gating; see below)

Do not author effects by field presence alone. The meaning of `miscvaluea`, `itemtype`, `triggerspell`, `radius`, `amplitude`, and `aura` changes with the selected effect or aura type.

For stat auras, `miscvaluea` is an attribute id. Attributes are game data (`data/editor/data/attributes.data`, schema `attributes.proto`); the shipped ids are:

- `aura_type::ModStat` and `aura_type::ModStatPct`
- `5 = Might`
- `6 = Finesse`
- `7 = Fortitude`
- `8 = Fervor`
- `9 = Instinct`

Read `attributes.data` when in doubt: designers can add, remove and rename attributes. The server routes the id through `GameUnitS::GetUnitModByStat()`; ids at or above `MaxAttributes` (10, `src/shared/game/attribute.h`) are rejected.

Percentage auras that need only `basepoints` (several of one type add up; details in `src/shared/game/aura.h`):

- `ModHealingDonePct` (50): direct heals and healing ticks the owner casts
- `ModCritDamageBonus` (51): percentage points on the multiplier of all critical hits, heals and ticks
- `ModMaxHealthPct` (52): maximum health after all flat parts
- `ModRageGenerationPct` (53): percentage points on rage from auto-attacks and damage taken
- `ModPeriodicDamageDonePct` (54): all periodic damage of the owner while the aura is active, also of effects already running; ticks of channels, periodic triggers and spell zones count

`EnergizePct` (effect 62) restores `basepoints` percent of the maximum of the power in `miscvaluea` (`0` mana, `1` rage, `2` energy) and skips targets that use another power.
</effect_schema>

<conditional_effects>
Any `SpellEffect` can be gated by a runtime condition. When `conditiontype` is non-zero the
effect is evaluated before its targets are resolved; if the condition is false the whole
effect is skipped (no damage, no aura, no trigger). This works for every effect type.

Fields:

- `conditiontype` selects the predicate:
  - `0` = None (always apply; default)
  - `1` = TargetHasAuraFromCaster (apply only if the condition unit has an aura cast by this
    spell's caster whose source spell id equals `conditionvalue`)
  - `2` = TargetMissingAuraFromCaster (apply only if that aura is absent)
- `conditionvalue` is the parameter for the predicate. For the aura predicates it is the spell
  id of the aura to look for. It must reference an existing spell.
- `conditiontarget` selects which unit the predicate checks:
  - `0` = PrimaryTarget (the spell's "your target"; default)
  - `1` = Caster

The aura check uses caster identity: it matches auras applied by the current caster only, so
"if your target has your Wounding Strike" is expressible without affecting auras from other
casters. The enums live in `src/shared/game/spell_target_map.h`
(`spell_effect_condition`, `spell_effect_condition_target`); the runtime evaluation is in
`SingleCastState::EvaluateEffectCondition`.
</conditional_effects>

<secondary_and_multi_target>
Two targeting capabilities support "hit your target and also a nearby enemy" designs:

- `targeta = 19` (`TargetSecondaryEnemy`) resolves enemies near the spell's PRIMARY unit target,
  excluding the primary target itself. Candidates are gathered within the effect `radius`
  around the primary target and sorted nearest-first; `chaintarget` caps how many are taken
  (defaults to 1 when 0). Selection is deterministic, so two effects using this target type in
  the same spell resolve to the same secondary unit(s) — e.g. one effect deals weapon damage to
  the secondary enemy and another applies an aura to that same enemy.
- Weapon-damage effects (`WeaponDamage`, `WeaponPercentDamage`, `WeaponDamageNoSchool`,
  `NormalizedWeaponDamage`) now apply to EVERY resolved unit target, each with an independent
  roll. Combined with a multi-target `targeta` (e.g. `TargetSecondaryEnemy` or an area enemy
  type) this expresses cleave / multi-strike weapon abilities purely as data.

Worked example — "strike your target and one nearby enemy, both for weapon damage + 8, and if
your target has your Wounding Strike the second enemy is wounded":

- effect 0: `WeaponDamage`, `targeta = TargetEnemy`, `basepoints = 8`
- effect 1: `WeaponDamage`, `targeta = TargetSecondaryEnemy`, `radius = 8`, `chaintarget = 1`,
  `basepoints = 8`
- effect 2: `TriggerSpell` (the Wounded spell), `targeta = TargetSecondaryEnemy`, `radius = 8`,
  `chaintarget = 1`, `conditiontype = 1`, `conditionvalue = <Wounded aura spell id>`,
  `conditiontarget = 0`
</secondary_and_multi_target>

<dependency_files>
Inspect these files when needed:

- `classes.data` from `classes.proto`
  Use for class IDs, power types, spell families, and class-granted spells.
- `trainers.data` from `trainers.proto`
  Use for class trainers, trainer spell costs, level gates, and optional skill prerequisites when a spell should be learned from an NPC trainer.
- `talents.data` from `talents.proto`
  Use for talent placement (`tab`, `row`, `column`) and rank spell chains. A spell can appear as one or more talent rank spell IDs.
- `talent_tabs.data` from `talent_tabs.proto`
  Use for class-specific talent trees and to identify the correct tab before placing a talent.
- `races.data` from `races.proto`
  Use for race IDs and initial spell sources.
- `items.data` from `items.proto`
  Use for reagent references, `CreateItem`, and item-triggered `OnEquip`, `OnUse`, or `OnHitChance` spell references.
- `spell_categories.data` from `spell_categories.proto`
  Use for category grouping and shared cooldown intent.
- `aura_stacking_categories.data` from `aura_stacking_categories.proto`
  Use when stacking exclusivity is category-based.
- `spell_visualizations.data` from `spell_visualizations.proto`
  Use for visualization, projectile, and icon overrides.
- `proficiencies.data` from `proficiencies.proto`
  Use when a spell grants a proficiency effect.
- `skills.data` from `skills.proto`
  Use when a spell references profession or skill IDs.
- `ranges.data` from `ranges.proto`
  Use to confirm named range presets instead of guessing raw distances.
</dependency_files>

<mask_rules>
`racemask` and `classmask` are bitmasks, not direct IDs.

- Bit position is `(entry.id - 1)`, except id `0` (Mage, Human), which uses bit 31 (`0x80000000`). Code uses `IdMaskBit` from `src/shared/game/id_mask.h`.
- A zero mask means unrestricted.
- Class and race restrictions are checked during cast validation and also when learning spells on players.

Examples:

- Race ID `1` uses bit `1 << 0`
- Class ID `3` uses bit `1 << 2`
- Class ID `0` (Mage) uses bit `1 << 31`
- Warrior (`1`) and Scout (`4`) together: `0x1 | 0x8 = 0x9`
</mask_rules>

<item_links>
Item-triggered spells come from `ItemEntry.spells`.

Trigger meanings from `src/shared/game/item.h`:

- `0` = `OnUse`
- `1` = `OnEquip`
- `2` = `OnHitChance`

`OnEquip` spells are automatically cast when the item is equipped. If those casts apply auras, those auras are removed when the item is unequipped.
</item_links>

<trainer_links>
Trainer-taught spells come from `TrainerEntry.spells` in `trainers.data`.

Important fields:

- `spell` is the taught spell ID.
- `spellcost` is the training price.
- `reqlevel` is the minimum player level and defaults to `1` when absent.
- `reqskill` and `reqskillval` gate the spell behind a profession or skill requirement when used.

Class trainers also carry `classid`, which should match the intended player class when adding class-specific trainer spells.
</trainer_links>

<talent_links>
Talent-granted spells come from `TalentEntry.ranks` in `talents.data`.

Important fields:

- `tab` identifies the owning talent tree from `talent_tabs.data`.
- `row` and `column` define the placement in the UI tree.
- `ranks` is the ordered spell chain granted by the talent.

When editing a talent, verify both the tree placement and the entire spell rank list so you do not accidentally break progression between ranks.
</talent_links>

<authoring_defaults>
Prefer these habits:

- Clone an existing spell in the same family or gameplay role.
- Keep effect indexes explicit and stable.
- Keep ranks linked with `baseid`, `prevspell`, `nextspell` when editing a spell chain.
- Use live categories, proficiencies, and visualizations rather than inventing placeholders.
- Leave a reference field at `0` only when `0` is the established "none" value for that field.
</authoring_defaults>
