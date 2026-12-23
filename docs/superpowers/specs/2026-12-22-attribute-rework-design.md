# Attribute rework: five universal attributes with stages

Status: design, 2026-12-22, reviewed against the code and approved by the user, critical ticks added on request. Builds on
[data-driven attributes](2026-10-29-data-driven-attributes-design.md) and touches part 1 of
[combat stats](2026-10-30-combat-stats-and-regeneration-design.md).

## Intent

The five primary attributes are WoW Classic's in name and in function. They should become the game's own:
an attribute describes *how* a character fights, not which class it belongs to.

Today a class has one or two useful attributes and the rest are dead: Intellect gives mana but no spell
damage, no attribute feeds spell power or spell crit, and Strength does nothing useful for a mage. Freely
assigned attribute points are therefore hardly a choice.

**Goals**

1. Five new attributes, each useful to every class.
2. Stages at 5, 10 and 15 assigned points that unlock bonuses, so specialising and spreading both pay off.
3. Characters are about as strong as before at levels 1 and 10; existing content stays playable.

**Non-goals:** ratings, spell hit, haste, expertise and resistances from the combat stats design; new
talents; changing the attribute point budget or cost curve; new creature balance.

**Would make it a failure:** one obviously best spread per class; an attribute a class can ignore without
cost; a stage bonus that merely repeats a talent.

## Decisions by the user

- Universal attributes with stages (not a rename, not a version without stages).
- Damage and healing over time can crit.
- Mixed stages: stage 1 is the same for all classes, stage 2 is a class effect, stage 3 strengthens stage 2.
- Names, thresholds, per-class points with one free refund, and progress in the character window were
  presented as defaults and not objected to.

Everything else below is a proposal by the author.

## The attributes

| New id | en | de | Effect |
|---|---|---|---|
| 5 | Might | Macht | attack power, spell damage, healing |
| 6 | Finesse | Finesse | crit chance for melee, spells and heals; crit damage |
| 7 | Fortitude | Zähigkeit | health, armor, block value, health regeneration out of combat |
| 8 | Fervor | Eifer | mana pool and mana regeneration, rage generation, energy regeneration |
| 9 | Instinct | Instinkt | dodge chance, lower chance to be critically hit |

frFR and ruRU get translations too: Puissance / Finesse / Ténacité / Ferveur / Instinct and
Мощь / Искусность / Стойкость / Рвение / Чутьё. German text keeps the Ihr/Euch form.

New ids instead of reusing 0-4: a forgotten old reference then points at nothing and can be found, and the
`attr_layout` hash changes, so the existing mechanism refunds all points on first login. Slots 0-4 become free.
`MaxAttributes` stays 10.

### Formulas

20 is the neutral value: everyone starts at 20, and new effects only count points above it.
`x = max(0, attribute - 20)`.

| Effect | Per point above 20 |
|---|---|
| Attack power | Warrior and Scout 2.5, casters 1 |
| Spell damage | Mage 1.6, Acolyte 1, Cleric 0.8 (it reaches a spell through its existing power factor); none for Warrior and Scout, whose spells have no power factor |
| Healing | Cleric 1, Mage and Acolyte 0.8 (through the power factor of the spell); none for Warrior and Scout |
| Crit chance (auto-attacks, weapon techniques, spells, heals, damage and healing over time) | 1 % per 1 point (Mage), 1.25 (Acolyte), 1.5 (Cleric), 2 (Scout), 3.5 (Warrior) |
| Crit damage | +1 percentage point on the crit multiplier (x2.00 becomes x2.01) |
| Health | unchanged class factors: Warrior 15, Scout and Acolyte 10, Mage and Cleric 8 |
| Armor | 2 |
| Block value | 0.5, Warrior only |
| Health regeneration out of combat | 1 per tick per 1.75 points (Warrior), 1.5 (Scout), 3.25 (Mage), 4 (Cleric), 5.5 (Acolyte) |
| Mana | Mage 18, Cleric 13, Acolyte 13 |
| Mana regeneration | 1 per tick per 6 points (Mage), 5.5 (Cleric), 7.5 (Acolyte) |
| Rage from auto-attacks and damage taken | +1.5 % |
| Energy regeneration | +1.5 % |
| Dodge | 1 % per 2.5 points |
| Chance to be crit (melee and spells) | -1 % per 3 points, result not below 0 |

Flat class values (health, mana, attack power per level and offset, regeneration) are recalibrated so that a
naked character with no assigned points has the same health, mana, attack power, armor and regeneration as today at
levels 1 and 10, within 5 %; armor within 20 points, because it only comes from Fortitude now (largest shift: Scout
level 10, 66 to 46). Spell damage, crit and dodge may differ.

With gear, characters may shift, but not far: for one fixed level 10 gear set per class, maximum health and
mana stay within 10 % and calculated damage or healing over 60 s within 15 % of today. 15 points in Might and
in Finesse are worth about the same for every class: the gains differ by at most 25 % of the smaller one.
`tools/attributes/balance_report.py` calculates both; the class factors above are tuned with it. A small loss of
armor from converted Agility is accepted.

The spell power factor of the direct damage of three spells rises: Fireball 0.333 to 0.56, Frostbolt 0.357 to 0.48
(rank 1) and 0.45 to 0.61 (rank 2), Shadowbolt 0.357 to 0.57 (user decision, 2026-12-22). Spell damage used to count a
second time in full for direct spells; without that, casting only one of these spells lost 19 to 27 % with gear, now
at most about 10 %. A higher factor instead of more base damage leaves characters and creatures without spell damage as
they are. Copies of the spells for creatures get the same ratio, which has no effect without spell damage.

The tick of Drain Essence follows with 0.15 to 0.4 (user decision, 2026-12-23): it got the full spell damage on each of
its three ticks, so an Acolyte that uses it as filler lost 28 %. Now it is about 10 %, as for the other spells.

Damage and healing over time can crit (user request, 2026-12-22). Each tick rolls on its own. Chance and
multiplier are those of a direct hit of the same spell, including talents: melee crit for melee and ranged damage
classes, spell crit for the rest, x2 for heals. The caster's part is fixed when the effect is applied, like
spell power today, so it still works if the caster is gone; the victim's part (chance to be crit) counts at each tick.
A critical tick is **not** a crit for procs: "after a crit" talents and stages keep reacting to direct hits only,
otherwise effects like Smoldering Wounds would feed themselves. Creature ticks can crit too, at the base chance.

### Class growth

All attributes are 20 at level 1. At level 10, without assigned points (levels between are interpolated and
rounded so that no level loses a point):

| Class | Might | Finesse | Fortitude | Fervor | Instinct |
|---|---|---|---|---|---|
| Warrior | 28 | 24 | 28 | 22 | 22 |
| Mage | 28 | 26 | 22 | 28 | 20 |
| Cleric | 26 | 22 | 24 | 30 | 22 |
| Acolyte | 28 | 22 | 26 | 28 | 20 |
| Scout | 26 | 30 | 23 | 23 | 22 |

## Stages

Thresholds are 5, 10 and 15 points **assigned by the player** in an attribute. Class growth, items and buffs do
not count, so swapping gear never drops a stage. With today's cost curve they cost 13, 35 and 65 points; the
level 10 budget is 120. The maximal spreads are 3/2/1/-/-, 3/1/1/1/1, 2/2/2/1/- and 2/2/1/1/1; two third stages
(130) are out of reach. The first stage is affordable from level 4, the second from 6, the third from 8.

### Stage 1, all classes

| Attribute | Bonus |
|---|---|
| Might | +3 % damage and healing done |
| Finesse | +10 percentage points crit damage |
| Fortitude | +5 % maximum health |
| Fervor | +5 % mana regeneration, rage generation and energy regeneration |
| Instinct | -3 % damage taken |

### Stage 2 and stage 3

Values are "stage 2 / stage 3". Stage 3 replaces stage 2, it does not add to it. ICD = internal cooldown.

**Warrior**

| Attribute | Bonus |
|---|---|
| Might | After Charge, your next weapon technique within 8 s deals 20 / 40 % more damage |
| Finesse | Critical melee hits grant 5 / 10 rage (ICD 3 s) |
| Fortitude | Battlecry restores 8 / 16 % of your maximum health (ICD 60 s) |
| Fervor | Kills grant 8 / 16 rage |
| Instinct | After a dodge, parry or block: +10 / 20 % armor for 6 s |

**Mage**

| Attribute | Bonus |
|---|---|
| Might | After a kill, your next damaging spell within 10 s deals 12 / 24 % more damage |
| Finesse | After a spell crit, your next spell / your next two spells with a cast time within 10 s cast 0.3 s faster |
| Fortitude | Frost Nova lowers the damage you take by 10 / 20 % for 8 s |
| Fervor | After a kill, +50 % mana regeneration for 6 / 12 s |
| Instinct | When hit in melee: +20 / 40 % movement speed for 3 s (ICD 15 s) |

**Cleric**

| Attribute | Bonus |
|---|---|
| Might | After Smite or Holy Fire, your next heal within 10 s is 10 / 20 % stronger |
| Finesse | Critical spells and heals restore 2 / 4 % of your maximum mana (ICD 3 s) |
| Fortitude | Healing Light lowers the damage its target takes by 3 / 6 % for 6 s |
| Fervor | Healing Light has a 5 / 10 % chance to make your next spell within 10 s free |
| Instinct | When hit in melee, your next Healing Light within 8 s casts 0.5 / 1.0 s faster (ICD 10 s) |

**Acolyte**

| Attribute | Bonus |
|---|---|
| Might | Corrupting Touch ticks increase the damage of your next Shadowbolt by 2 / 4 %, up to 5 stacks |
| Finesse | Critical Shadowbolts: +5 / 10 % periodic damage for 10 s |
| Fortitude | Kills heal you for 5 / 10 % of your maximum health |
| Fervor | Drain Essence has a 45 % chance per tick to restore 1 / 2 % of your maximum mana |
| Instinct | Enemies hitting you in melee deal 5 / 10 % less damage for 6 s |

**Scout**

| Attribute | Bonus |
|---|---|
| Might | After Throwing Knife, your next melee technique within 6 s deals 15 / 30 % more damage |
| Finesse | Critical melee hits: +4 / 8 % attack speed for 6 s |
| Fortitude | Evasive Step heals you for 5 / 10 % of your maximum health |
| Fervor | Quick Cut has a 15 / 30 % chance to refund 20 energy |
| Instinct | After a dodge: +15 / 30 % movement speed for 4 s |

Tuned with `balance_report.py` against the maximal spreads (before): Warrior Fervor (10 / 20 rage), Mage Might
(15 / 30 %), Cleric Fervor (10 / 20 %), Scout Finesse (5 / 10 %), Acolyte Fervor (every tick). For an Acolyte the report
uses Drain Essence as a second filler. No assignment of a maximal spread does more than 15 % over the average of its class, except the Cleric with 2 or 3 stages in Fervor (up to +21 %): its points and stage 1 alone reach +15 %.
This is accepted, because mana is what limits the healing of a Cleric and Fervor is the only attribute that gives mana.

"Your next ..." belongs to a cast: it notes the bonus when it starts, everything it does profits (all targets, projectiles
and channel ticks), and it uses the bonus up when it goes off. An interrupted cast uses nothing, and a bonus gained during
a cast is left for the next one. A bonus with several charges is renewed to all of them. Damage and crit bonuses count only
for casts that deal damage or heal, cost and cast time bonuses only for spells with a cost or a cast time.

Periodic damage includes effects that already run and the ticks of Drain Essence. Percentages on it are rounded, not
cut off, so that they matter for ticks of 15 damage.

The 0.6 s that stage 3 of Mage Finesse had at first were hidden by the global cooldown of 1.5 s, hence two spells.

Every ability named here is granted by the class or taught by a trainer by level 8, never by a talent. Generic wordings
("your next spell", "your next heal") mean every active spell of the class, its trainer and its talents: a Cleric's heals
include Hymn of Dawn, spells with a cost also Sanctuary Dome and Resurrection, a Mage's spells with a cast time Conjure
Lesser Manastone. `test_attribute_stages.py` lists them all.
"Weapon technique" means the same spells as in the Honed Steel talent, "melee technique" those of Vital Points.

## Approaches

1. **Stage bonuses as passive spells, chosen.** The data names a spell per class, attribute and stage; the server
   grants or removes it. Procs, spell modifiers, tooltips, localization and the spell editor already exist.
   Trade-off: a few effects need new aura or effect types.
2. **Bonuses in code.** Free in what they do, but each balance change needs a build, against the project's
   data-driven direction.
3. **Hidden talents.** Would reuse talent storage, but mixes two point systems, their resets and their UI.

For formulas: extend the existing per-class source lists rather than build the whole combat stat framework first.
That framework can absorb these lists later; waiting for it would triple the scope.

## Data and server

- `AttributeRatioSource` gets `above` (default 0): contribution = `max(0, value - above) / pointsPer`. Existing
  data keeps its meaning. `ClassEntry` gets source lists for spell damage, healing, spell crit, crit damage, rage
  generation, energy regeneration and crit taken. Melee crit, dodge and the pools use the existing lists.
- Heals use the caster's spell crit chance instead of the hard-coded 5 %.
- `PeriodicAuraLog` carries a crit flag; the combat log and the floating combat text show critical ticks like other
  critical hits, for damage and healing. This is part of the protocol bump of merge 1.
- Weapon techniques add the attribute crit chance. Today they roll a flat 5 % plus modifiers and ignore attributes;
  only auto-attacks read them.
- Bug to fix first: direct spell damage adds flat spell damage twice, once through the power factor and once in full
  (`DealSchoolDamage` calls `CalculateModifiedValue(SpellDamage)`). Only the percentage part may apply the second
  time. Otherwise 12 spell damage adds about 16 to a Shadowbolt instead of 4, and effects without a power factor
  profit too. Existing auras with flat spell damage become weaker and are rechecked.
- `AttributeEntry` gets `stageThresholds` (5, 10, 15) and `stageSpell` for the universal stage 1.
  `ClassEntry` gets `attributeStages { attribute, stage, spell }` for stages 2 and 3.
- One function computes the wanted set of stage spells from assigned points and class and applies the
  difference. It runs on login, class change, assigning a point and every reset. Stage spells are never stored
  and never appear in the spellbook. Temporary effects a lost stage has triggered may run out normally.
- New player field: assigned points, one byte per attribute, so the client can show progress. This needs a
  **game protocol bump** in merge 2; merge 1 has its own for the new ids and the crit flag. Client class data is exported with the same field numbers.
- The engine has no absorb shields, so no stage bonus uses one. `HealPct` exists; percent-of-maximum mana, healing
  done, maximum health, crit damage and rage generation go in as general effect or aura types, not as special
  cases for these spells.
- Creatures: Might = old Strength, Fortitude = old Stamina, Finesse and Instinct both = old Agility, Fervor = old
  **Intellect**. Sources are remapped so that health, mana, armor, attack power, crit and dodge stay **exactly**
  the same, including elites, whose multiplier applies to the attribute before 20 is subtracted (flat mana could
  not reproduce that for bosses). Mana regeneration came from Spirit and is recalibrated on Fervor per unit class,
  within 10 % for the creatures and levels in use. Creatures get no new effects and no stages.
- No SQL migration. `character_class_attributes` already takes any id; the legacy columns `attr_0..4` are
  written as 0. After a rollback the old build sees a foreign layout and refunds, which is acceptable.

## Items, spells and texts

A one-shot script in `tools/attributes/` does the mechanical part, idempotent, with a dry run.

| Old on items | New |
|---|---|
| Stamina | Fortitude |
| Strength | Might |
| Intellect | half Might (rounded up), half Fervor |
| Spirit | Fervor |
| Agility | half Might (rounded up), half Finesse |

The sum per item stays the same; two old stats that become the same new one are merged. This leaves Instinct on no
item and Finesse on few. A hand-picked second pass therefore moves points on uncommon and better items until each
of the five attributes is on at least 10 % of all items that have attributes, for cloth, leather and mail alike.

| Spell | Change |
|---|---|
| Battlecry | +10 Might |
| Arcane Intellect | renamed Aether Flow / Ätherfluss, +2 Fervor |
| Divine Vitality, Abundant Vitality, Last Stand, Battle Hardened, Grave Endurance, Bloodrush, Curse of Frailty | Stamina becomes Fortitude, same value |
| Elixir of Strength | Elixir of Might / Elixier der Macht, same value |
| Lucid Mind, Sacred Resolve | +8 % Fervor |
| Void Resurgence | +55 % mana regeneration instead of +100 % Spirit (unused ranks: +18 % and +36 % instead of +33 % and +66 %) |
| Versatility | +2 % to all five new attributes |

All other spells, talents, quests, items and UI strings are searched for the old names in all four locales.

## Character window

- Each attribute row shows value, plus button and three small marks for the stages, filled when reached.
- The tooltip lists what the attribute does for this class with current numbers, then all three stages with their
  bonus text, reached ones highlighted, and "3 of 5 points to the next stage".
- Reaching a stage prints a chat line and plays an existing sound. No new art is needed.
- The free refund uses the existing reset notification. Later resets use the Tome of Rebirth as today.

## Delivery

Two merges, each playable on its own:

1. **Attributes:** ids, formulas, creatures, items, spells, texts, window without stages, refund.
2. **Stages:** thresholds, replicated points, 5 universal and 25 class bonuses (each with a stage 3), window marks.

A merge reaches players the next morning, so merge 1 must not mention stages anywhere.

## Verification

- Unit tests: `above` handling, each new source, neutral at 20, crit taken floor, critical ticks (chance, multiplier, log flag, caster gone, no crit proc), stage set for every trigger
  (login, class change, assign, reset), stage 3 replacing stage 2, items not counting.
- Data test: creature values as specified before and after, for every creature in the data at its real level and
  elite multiplier; naked and geared class values within the limits above; no reference to ids 0-4 left; every class has a spell for each attribute and stage.
- Balance check: a calculation of damage or healing over 60 s per class at level 10 for 15 points in each attribute. Might
  and Finesse should be within 25 % of each other in gain; otherwise the factors above are adjusted.
- E2E: `attribute_points.lua` extended with the refund, reaching a stage and losing it by a reset.
- Character window in `ui_test` in German and English.

## Left to the builder

Proto field numbers, function and file layout, exact flat calibration values, bonus icons, which existing
sound plays, and wording of bonus names.
