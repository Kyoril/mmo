# Scout spell presentation

Date: 2026-10-12. Status: particles, sounds, visualization kits and one engine extension
installed; in-game acceptance of timing and look still required (see "Verification").

Follows the warrior, cleric and mage passes ([warrior_spell_visuals.md](warrior_spell_visuals.md),
[cleric_spell_visuals.md](cleric_spell_visuals.md), [mage_spell_visuals.md](mage_spell_visuals.md))
and keeps their rules: no kit sets `duration_ms`, kits use `sound_ids` (catalog entries), no
sound on aura events, aura kits are TARGET-scoped. The particles were rebuilt on 2026-12-24 in the
[common particle style](particle_style.md).

## What was there before

Class 4 (Scout) has 13 active abilities across 14 spell entries (two Wounding Strike ranks) plus
the Wounded bleed (165) they apply. Before this pass:

- Sprint, Knockout, Quick Cut, Evasive Step, Steady Hand and Smoke and Mirrors had no
  visualization at all. Throwing Knife had none either; entry 20 "Throwing Knife" existed but was
  empty and unreferenced.
- Wounding Strike (18) and Ruthless Strike (19) were an attack animation each, plus a `Hit`
  target animation on CAST_SUCCEEDED that could never run (no target list on that event, and no
  rig has a `Hit` clip). Twin Slash and Mark Weakness borrowed those two entries.
- Fever Pitch borrowed the warrior's legacy "Bloodrush" (4): an empty sound path and a red tint.
- Wounded pointed at "Deep Wound" (6), an empty shell.
- No particle and no sound anywhere.

## Art direction

**Quick, precise, dirty.** A scout attacks every second, so every effect is short and sharp and
nothing lingers or fills the screen.

| Element | Particles | Audio |
|---|---|---|
| Blades | hairline cuts of cold silver that open along the blade's path, thin blade ribbons on the weapon hand, a few steel sparks | thin fast swishes, wet cuts, a bright steel ring |
| Wounds | fine strings and drops of dark blood, lit by the scene | wet spatter, a short dark "curse" sting |
| Evasion | dark smoke, violet threads, slivers of a mirror | cloak and shadow whooshes, smoke-bomb pop and hiss, glassy shimmer |
| Energy | amber threads that wind upwards (the energy bar's colour) | heartbeat and a rising electric surge |
| Stun / mark | gold threads and sparks circling over the head; a fine crimson reticle on the marked target | pommel knock + thump + dizzy chimes; a low plucked sting and a cocking click |

Recipes: `tools/particle_gen/recipes/scout_{common,strikes,utility,trickster}.py`, output in
`data/client/Particles/Scout/` (31 effects). Sounds: `tools/sfx_gen/recipes/scout.py`, output in
`data/client/Sound/Spells/Scout/`.

## Installed presentation

Written by `tools/scout_visuals/author_scout_visuals.py` (validate by default, `--apply` writes the
editor and ClientDB copies of `sounds.data`, `spell_visualizations.data` and `spells.data`; only
`visualization_id` is touched in the spells). Visualizations 100-112, sound entries 240-252. The
superseded entries 4, 6, 18, 19 and 20 are left in place; 4 and 6 belonged to other classes'
history and nothing scout points at them any more.

| Spell (ids) | Cast (CAST_SUCCEEDED, caster) | Impact / aura |
|---|---|---|
| Wounding Strike (76, 160) | `Attack_1H_01`, blade arc on `hand_r`, sound | `WoundingStrikeImpact` at target `spine_03` (+280 ms), red tint pulse |
| Ruthless Strike (77) | `Attack_1H_02`, wider/brighter arc, sound | `RuthlessStrikeImpact` (crossing double cut), steel flash light, tint pulse |
| Quick Cut (163) | `UnarmedAttack01` (a jab), short thin arc, sound (two-file shuffle bag) | `QuickCutImpact` (+180 ms), deliberately small: it is off the GCD |
| Twin Slash (168) | `Attack_1H_01`, arcs on `hand_r` and, a beat later, `hand_l`, sound | `TwinSlashImpact`: two crescents in an X, blood from both |
| Wounded (165) | -- | AURA_IDLE `WoundedBleed` (sparse falling drops) at `spine_03`; AURA_TICK `WoundedTick` spurt + tint pulse, no sound |
| Knockout (161) | `UnarmedAttack01` (pommel blow), short arc, sound | `KnockoutImpact` at `head` (+180 ms) + gold light; AURA_IDLE `StunStars` circling over the head |
| Throwing Knife (167) | `CastRelease` (throw), `ThrowRelease` glint at `hand_r`, throw sound | projectile from `hand_r` with `ThrowingKnifeTrail` (spinning glint + blade streak); `ThrowingKnifeImpact` + impact sound |
| Mark Weakness (169) | `CastRelease`, sound | `MarkWeaknessApply` (reticle snaps down, streaks converge) + red light; AURA_IDLE `MarkWeaknessAura` (reticle hovering over the head, faint ground mark) |
| Evasive Step (166) | `EvasiveStepBurst` (smoke puff, shadow whip, afterimage), sound | AURA_IDLE `EvasiveStepAura`: shadow wisps left behind as the scout moves |
| Smoke and Mirrors (1426) | `SmokeBomb` (pop, billowing cloud, mirror glints) + light, sound | AURA_IDLE `SmokeMirrorsAura`: smoke curling round the body, occasional glints |
| Sprint (10) | `SprintBurst` (kicked dust, air ring, rising wind), sound | AURA_IDLE `SprintAura`: wind streaks and foot dust trailing the runner |
| Fever Pitch (1409) | `FeverPitchBurst` (amber surge, rings, crackle) + light + amber tint pulse, sound | AURA_IDLE `FeverPitchAura`: rising amber motes |
| Steady Hand (1413) | `SteadyHandFocus` at `hand_r` (streaks draw in, edge flare) + light, sound | AURA_IDLE `SteadyHandAura` at `hand_r`: a cold twinkle while the crit is primed |

Self-buffs play no animation, so they never interrupt attacking.

### Timing

Instant melee IMPACT is raised at SpellGo -- when the swing *starts* -- so impacts are delayed to
where the blade connects: 280 ms for the 1H attack clips (0.97 s), 180 ms for `UnarmedAttack01`
(0.70 s male / 0.83 s female). The strike sounds carry the same structure inside the mix: the
whoosh starts at 0 and the cut lands 0.12-0.15 s in. Blade arcs start 60-120 ms into the clip and
emit for 0.3-0.45 s. All of these are feel values from clip lengths, not from contact frames;
they are the first thing to tune once the effects are seen in game.

## Engine change: self-retiring ribbon trails

Blade arcs are the scout's signature, and a ribbon on a one-shot kit could not exist before:
`SpellVisualizationService` only tears ribbons down at cast end (cast-phase effects) or aura
removal, so a ribbon spawned by CAST_SUCCEEDED of a spell without an aura would follow the hand
for the rest of the session. The cleric ribbons are safe only because they sit on CASTING kits.

`RibbonTrailConfig` gains two fields (both proto copies, same numbers):

- `emit_duration = 14` -- seconds the trail adds segments. 0 (default) keeps the old behaviour.
  With a value, the trail stops emitting after that time and is destroyed once its last segment
  has faded (`spell_visual::TimedRibbonPhase`, unit-tested in `game_client_tests`), so its arc
  fades instead of popping.
- `segment_interval = 15` -- seconds between segments (default 0.05, the old hard-coded value). A
  weapon swing needs ~0.012 s or the arc is a visible polyline.

Wired in the client service, the projectile manager (interval only), and the editor's
visualization preview and kit UI. Visualization contents never cross the wire: no
`ProtocolVersion` bump.

Ribbons are given an explicit material (`Particles/FX/FX_Blade.hmi`). The default ribbon
materials (`Materials/RibbonTrail_Additive.hmat` and its fallback) do not exist in the data, so a
ribbon without a material has nothing to render with. Ribbon UVs run `u` along the trail and `v`
across it; the texture of `FX_Blade` is drawn for that, the thread materials of the particles are not.

## Sounds

21 layers, each generated on its own (one element per prompt, voice and music excluded), three
takes each, preselected on measurements (peak position, attack, spectral centroid, low-band
share), mixed by `tools/sfx_gen/layer.py` per the recipe's `MIXES` into 14 finals. Layers are
shared between finals where the element is the same, so the techniques sound like one fighter.
Rejected on measurement: `Smoke_Pop` takes 1-2 and `Slice_Flesh` take 3 (peak past half the
clip). Render all finals with
`py tools/sfx_gen/recipes/scout.py --render generated/scout_visuals/sfx/layers`; the audition reel
is `generated/scout_visuals/Scout_Audition.wav`.

## Verification

- `tools/tests/test_scout_visual_data.py` (data invariants, every scout spell on its own
  visualization, every ribbon timed, every particle validated) and `ScoutRecipeTests` in
  `tools/tests/test_sfx_recipes.py`.
- `game_client_tests "[spell_visual]"` covers the ribbon phase rule.
- A scripted client session (`-exec` with `inworld` + `script CastSpellById(...)`, Training Dummy
  40) showed Steady Hand and Fever Pitch rendering as intended. The run was disturbed (manual
  input in the same client), so the strikes, the knife and the ribbons still need an in-game look.

## Trickster talents (2026-11-02)

The Trickster rework (talent tree in `tools/talent_trees/author_talent_trees.py`) added proc
spells that fire on dodges and on Knockout. Their presentation follows the rules above, plus
one colour rule: **violet** (the path's accent, 0xA389FF) marks what comes *from a dodge*.
Recipes: `tools/particle_gen/recipes/scout_trickster.py` (8 effects). Visualizations 113-117,
sound entries 253-255. The talent script pins each proc spell's `visualization_id`, because it
rebuilds those spells from scratch.

| Spell (ids) | Cast (CAST_SUCCEEDED, caster) | Impact / aura |
|---|---|---|
| Riposte (buff 1429) | `RiposteReady` at `hand_r` (a violet cut runs once round the hand), quiet cloak-flick + glint | AURA_IDLE `RiposteAura` at `hand_r`: a thin violet arc turning while primed |
| Slip the Blade (buff 1434) | `SlipTheBladeReady` at `hand_r` (violet smoke, threads, a glint) + violet light, shimmer + glint | AURA_IDLE `SlipTheBladeAura` at `hand_r`: violet twinkle and a thread of smoke |
| Opportunist / Slippery (energize 1431, 1432) | `EnergyGain`: a few amber sparks and threads at the chest, **no sound** (fires every 2 s) | -- |
| Cheap Shot (debuff 1433) | -- | IMPACT `CheapShotApply` (crimson shards + cracked ring, +180 ms with Knockout's impact) + tint pulse; AURA_IDLE `CheapShotAura`: crimson flakes falling off the chest |
| Counterstrike (1435) | `Attack_1H_02`, blade arc, parry clang + return cut | `CounterstrikeImpact` at `spine_03` (+280 ms): violet-edged cut, sparks, blood, violet light |

Sounds: five new layers (`Cloak_Flick`, `Blade_Glint`, `Shadow_Shimmer`, `Parry_Clang`,
`Counter_Slash`), four takes each, preselected on measurements and mixed into `Riposte`,
`SlipTheBlade` and `Counterstrike`. The arming cues sit 2-3 dB below the strikes.

## Remaining work

- In-game acceptance of the blade arcs and impact timing on both human rigs; the 280/180 ms
  delays and the arc windows are guesses from clip lengths.
- Twin Slash's second target gets no impact: instant IMPACT uses the explicit target only (the
  same confirmed-hit-list limitation as Cleave).
- `Throwing Knife` uses a particle "knife" (spinning glint + stretched blade streak). A real knife
  mesh on the projectile (`ProjectileVisual.mesh_name` works in the client) would need a suitable
  model; `SM_hc_Knife` is a kitchen prop.
- Orc rigs lack `Attack_1H_*` and `CastRelease`; the service skips the animation and still plays
  particles, ribbons and sound.
- Stealth (234, "Stealth Test") is not granted to the class and was left alone.
