# Acolyte spell presentation

Date: 2026-10-16. Status: particles, sounds, sprites and visualization kits installed; in-game
acceptance of timing and look still required (see "Verification").

Follows the warrior, cleric, mage and scout passes ([warrior_spell_visuals.md](warrior_spell_visuals.md),
[cleric_spell_visuals.md](cleric_spell_visuals.md), [mage_spell_visuals.md](mage_spell_visuals.md),
[scout_spell_visuals.md](scout_spell_visuals.md)) and keeps their rules: no kit sets
`duration_ms`, kits use `sound_ids` (catalog entries), no sound on aura events, aura kits are
TARGET-scoped. The particles were rebuilt on 2026-12-24 in the
[common particle style](particle_style.md).

## What was there before

Class 3 (Acolyte, classmask 4) has four trained spells and four talent-built ones that show
anything. Before this pass:

- Shadowbolt (23, 74) shared the pre-catalog "Shadow Bolt" entry (16) with creature spells: a
  `CastLoop` with a raw shadow loop, a cast sound, and a sphere *mesh* projectile with a ribbon.
  No impact at all.
- Corrupting Touch (24) used the default visualization (9): `CastLoop` / `CastRelease`, nothing
  else -- no sound, no particle, nothing on the victim for 12 s of damage.
- Fear (73) had a loop sound and an impact sound, no particles.
- Veil of Shadows (38) was a `CastRelease` with a hand light and a raw sound on IMPACT; Embrace of
  Dread (1328), the Dread capstone, borrowed it.
- Umbral Bloom (1309), the Umbra capstone, borrowed the mage's "Arcane Pulse" (55): pink-arcane
  rings on a shadow caster.
- Gloaming Trance (1306), Leeching Rot (1314) and Void Resurgence (119-121) showed nothing.

## Art direction

**Whispering void, wet rot, cold dread.** The acolyte is the one class whose magic should make
the viewer uneasy. Every effect pairs a **dark body** (charcoal-violet smoke) with a
**luminous rim** of its school colour: an all-black effect vanishes on a dark floor and
reads as dirt on a bright one.

| School | Particles | Audio |
|---|---|---|
| Shadow (Shadowbolt, Veil, Umbral Bloom, Gloaming, Void Resurgence) | violet to indigo threads and spirits on dark smoke that spiral *inward* while casting | low swirling hum, wordless whispers, hollow glassy cracks, sub drops |
| Blight (Corrupting Touch, Leeching Rot) | acid-green drops, bubbles and tendrils on olive miasma, a faint skull of vapour | wet slimy squelch, acid hiss, bubbling channel loop |
| Dread (Fear, Embrace of Dread) | dull crimson on black, a skull of vapour, the thorned circle burning onto the ground | reversed swell, wordless spectral wail, a cracked funeral bell |

Recipes: `tools/particle_gen/recipes/acolyte_{common,shadow,blight_dread,kit}.py`, output in
`data/client/Particles/Acolyte/`. Sounds: `tools/sfx_gen/recipes/acolyte.py`, output
in `data/client/Sound/Spells/Acolyte/`.

## Installed presentation

Written by `tools/acolyte_visuals/author_acolyte_visuals.py` (validate by default, `--apply` writes
the editor and ClientDB copies of `sounds.data`, `spell_visualizations.data` and `spells.data`;
only `visualization_id` is touched in the spells). Visualizations 130-138, sound entries 280-291.
The superseded entries 2, 9, 15, 16 and 55 are left in place for their other users (creature
spells, other classes). The talent-built spells carry the same ids in
`tools/talent_trees/author_talent_trees.py`; the authoring script and a test refuse a mismatch.

| Spell (ids) | Cast bar (CASTING) | Cast (CAST_SUCCEEDED, caster) | Impact / aura |
|---|---|---|---|
| Shadowbolt (23, 74) | `CastLoop`, `ShadowHandChannel` (smoke, wisps and motes spiralling *into* a violet core round a dark heart) + shadow loop + violet hand light | `CastRelease`, `ShadowRelease` flare on `hand_r`, whoosh + whispers | projectile `ShadowboltTrail` (dark roiling orb, lilac heart, smoke wake, wisps, falling motes) with a violet light; `ShadowboltImpact` at `spine_03` + crack/sub/sizzle (two-file shuffle), light, violet tint pulse |
| Corrupting Touch (24) | `CastLoop`, `BlightHandChannel` (bubbles swelling and popping, miasma, drips) + bubbling loop + green light | `CastRelease` | `CorruptionApply` (splash, miasma, leering green skull, drops) + squelch/hiss, green light, tint pulse; AURA_TICK `CorruptionTick` + tint pulse (silent); AURA_IDLE `CorruptionAura` (miasma seeping up the body, acid wisps, drips) |
| Fear (73) | `CastLoop`, `DreadHandChannel` (crimson wisps round a black heart, a skull flickering in the core) + shadow loop + crimson light; a reversed swell starting 1.0 s in so it ends on the release | `CastRelease` | `FearApply` at `head` (a crimson skull screams up and dissolves, shockwave, fleeing wisps) + wordless wail, crimson light; AURA_IDLE `FearAura` (small skull bobbing over the head, circling wisps, trailing smoke) |
| Veil of Shadows (38) | -- | `VeilBurst` (wisps spiral up the body, ground ring, glints as it closes) + shadow wrap/whispers, light | AURA_IDLE `VeilAura`: ~10 live particles, it idles 30 minutes on every acolyte in view |
| Umbral Bloom (1309) | -- | `CastRelease`, `UmbralBloom` (void sigil flare, dark and violet rings rolling out to the 8-unit edge, wisp petals racing outward, smoke billows, a column of streaks) + void burst, big light | IMPACT: violet tint pulse on every enemy hit |
| Embrace of Dread (1328) | -- | `EmbraceBurst` (crimson sigil burns in, smoke pillar and crimson streaks erupt, three skulls spiral up the body, ground shockwave) + bell/sub/wail, crimson light, tint pulse | AURA_IDLE `EmbraceAura`: the sigil smoulders underfoot, crimson-black smoke flames lick up, embers rise (20 s) |
| Gloaming Trance (1306) | -- | `GloamingProc` on `hand_r` + dark chime, light | AURA_IDLE `GloamingAura` on `hand_r`: the hand smoulders violet until the instant Shadowbolt consumes it |
| Leeching Rot (1314) | -- | -- | IMPACT `LeechingRotHeal`: green motes converging on the chest, silent (fires every tick) |
| Void Resurgence (119-121) | -- | `VoidResurgenceBurst` (souls swirl in and are swallowed at the chest) + soul draw/chime, light | AURA_IDLE `VoidResurgenceAura`: lilac motes rising for 15 s |

Self-buffs that play no animation never interrupt casting. Leeching Rot, the Corrupting Touch
ticks and every aura event are silent.

### Timing

Fear's cast sound is a reversed swell that peaks at 0.98 s. It sits in the CASTING event as a
non-looping kit delayed 1000 ms, so on the base 2.0 s cast it ends on the release. With Dread
Presence (cast 1.0 s) the delayed kit is dropped at cast end, which is the service's existing
behaviour for pending cast-phase kits, and only the channel loop plays. Embrace of Dread is
instant, so its sound starts on the bell toll rather than a swell (a swell would put the hit
0.9 s after the burst).

## Kit overhaul (2026-11-02)

The kit overhaul ([design](superpowers/specs/2026-11-02-acolyte-kit-overhaul-design.md)) added six
trainer spells and the Summoner, Blight and Dread talent actives and procs. Same script, same
rules; visualizations 141-157, sound entries 432-442 (424-431 belong to the Duskling). Particles:
`tools/particle_gen/recipes/acolyte_kit.py` (18 effects in `data/client/Particles/Acolyte/`);
sounds: the kit section of `tools/sfx_gen/recipes/acolyte.py` (11 finals in
`data/client/Sound/Spells/Acolyte/`). Talent-built spells carry their ids in
`tools/talent_trees/author_talent_trees.py` with a `# Acolyte - <name>` comment. Passive talents
(Dark Bond, Swarm Lore, Shadow Sympathy and its pet aura 1344, Dark Tutelage, Soul Siphon, and the
proc carriers) show nothing; Miasma and Venomous Backlash cast Corrupting Touch and Wasting
Plague, which bring their own visualizations.

| Spell (ids) | vis | Cast bar / channel | Cast (CAST_SUCCEEDED, caster) | Impact / aura / ground |
|---|---|---|---|---|
| Curse of Frailty (1330) | 141 | -- | `CastRelease` | `FrailtyApply` at `spine_03` + Curse of Frailty (432), violet light; AURA_IDLE `FrailtyAura` |
| Drain Essence (1331) | 142 | CHANNELING: `CastLoop`, `DrainChannel` on `hand_r` + Drain Channel loop (433) + violet light; no `CastRelease` (it would cut into the channel at ChannelStart) | -- | -- |
| Drain Essence tick (1332) | 143 | -- | -- | IMPACT `DrainBeamMotes` at `spine_03`, silent |
| Curse of the Mire (1333) | 144 | -- | `CastRelease` | `MireApply` at the feet + Curse of the Mire (434), green light; AURA_IDLE `MireAura` |
| Wasting Plague (1334; also Venomous Backlash) | 145 | -- | `CastRelease` | `PlagueApply` at `spine_03` + Wasting Plague (435), light, tint pulse; AURA_TICK tint pulse (silent); AURA_IDLE `PlagueAura` |
| Call Gloomlings (1335) | 146 | -- | `CastRelease`, `GloomlingSummon` + Call Gloomlings (436), light | -- |
| Rot Field (1336) | 147 | `CastLoop`, `BlightHandChannel` + the existing Blight Channel loop (281) + green light | `CastRelease` + Rot Field (437) | GROUND_ACTIVE `RotFieldGround` + a green light fading in over 0.6 s, held until the zone ends; GROUND_EXPIRED `RotFieldTick` + a fading light |
| Rot Field tick (1337) | 148 | -- | -- | IMPACT `RotFieldTick` at `spine_03`, silent |
| Empower Duskling (1345) | 149 | -- | `CastRelease`, `ShadowRelease` on `hand_r` + Empower Duskling (440) | IMPACT violet tint pulse on the pet; AURA_IDLE `EmpowerAura` on the pet |
| Gloom Tether summon (1347) | 150 | -- | `GloomlingSummon` + Gloom Tether (442), small light (a proc: no `CastRelease`) | -- |
| Shared Night heal (1349) | 151 | -- | -- | IMPACT `SharedNightHeal` at the pet's `spine_03`, silent |
| Brood Horror (1352) | 152 | -- | `CastRelease`, `BroodSummon` + Brood Horror (441), big light | -- |
| Creeping Rot slow (1357) | 153 | -- | -- | AURA_IDLE `MireAura` (reused: it is the same mire), silent |
| Tangled Tongue (1360) | 154 | -- | `CastRelease` | IMPACT at `head`: Tangled Tongue (438), crimson light; AURA_IDLE `TongueAura` |
| Grasping Dread root (1362) | 155 | -- | -- | IMPACT `RootTendrils` (one-shot, runs out with the 2 s root), silent |
| Wail of the Lost (1363) | 156 | -- | `CastRelease`, `WailBurst` + Wail of the Lost (439), crimson light, tint pulse | AURA_IDLE `FearAura` (Fear's skull, so the flee reads as a Fear) |
| Lingering Dread (1365) | 157 | -- | -- | AURA_IDLE `HealingBlight`, silent |

The three curses idle with distinct particles (`FrailtyAura`, `MireAura`, `TongueAura`); the
test enforces it. Only CASTING and CHANNELING kits loop; the Rot Field ground loop is held by
the zone itself (`GROUND_ACTIVE` particles loop per their `.hpar` until SpellZoneEnd).

## Sounds

16 layers, each generated on its own (one element per prompt, music excluded, voice excluded or
the whisper/wail layers kept wordless), four takes each, preselected on measurements (peak
position, length, spectral centroid, low-band share), mixed by `tools/sfx_gen/layer.py` per the
recipe's `MIXES` into 11 one-shot finals; the two channel loops are single loop-mode
generations (`SINGLES`). Rejected on measurement: `Void_Burst` take 3 (peak at 99% of the clip);
`Shadow_Crack` 2/4 and `Dark_Chime` 2 came back half-length. Render all finals with
`py tools/sfx_gen/recipes/acolyte.py --render generated/acolyte_visuals/sfx/layers`; the audition
reel is `generated/acolyte_visuals/Acolyte_Audition.wav`.

## Verification

- `tools/tests/test_acolyte_visual_data.py` (data invariants, every acolyte spell on its own
  visualization, talent script ids in sync, every particle validated and translucent) and
  `AcolyteRecipeTests` in `tools/tests/test_sfx_recipes.py`.
- Contact sheets of every effect, rendered with `mmo_edit --capture-particles` at night and by day.

## Remaining work

- In-game acceptance on both human rigs: channel density at the hand, the bolt's wake at speed,
  the skull sizes over heads, and whether the dark bodies read on both bright and dark ground.
- Corrupting Touch jumping on death (its proc aura re-casts 24 from the dying victim) plays the
  CAST kit -- a `CastRelease` -- on the corpse; harmless, but the jump itself has no visual.
- Creature spells with "Shadow Bolt" (16) -- Grave Bolt, the Hollow Choir dirges, the rank-0 Shadowbolt 180 -- keep
  their own visualization, but its projectile and hands look like the acolyte's since 2026-12-24.
- Orc rigs lack `CastLoop` / `CastRelease`; the service skips the animation and still plays
  particles, lights and sound.
- Kit overhaul: in-game acceptance of the 18 new effects and 11 sounds (mixed without
  listening), the Rot Field ground loop on slopes, and `EmpowerAura` / `SharedNightHeal` sizes
  on the Duskling. Wasting Plague cast by Venomous Backlash plays its `CastRelease` on the
  acolyte, as Miasma's Corrupting Touch already does.
