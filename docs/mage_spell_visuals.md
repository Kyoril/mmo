# Mage spell presentation

Date: 2026-10-02, particles and sounds rebuilt on 2026-12-24 (design:
[2026-12-24-mage-vfx-design.md](superpowers/specs/2026-12-24-mage-vfx-design.md)).

The first version was built from soft blobs and star sprites and looked coarse and cartoonish. The rebuild
keeps kits, spell links and file names and replaces the content of all 27 effects and 23 sounds.

Follows the warrior pass ([warrior_spell_visuals.md](warrior_spell_visuals.md)) and keeps its
rules: no kit sets `duration_ms`, kits use `sound_ids` (catalog entries) rather than raw paths,
one identity per school. The warriors' rule to build brightness from density at low alpha does not apply
here any more: the mage's particles use a glow material that emits light and blooms.

## What was there before

Class 0 (Mage) has 14 active abilities across 17 spell entries (three Frostbolt ranks, the Fire
Barrage projectile, and the Chilled slow from Frost Armor). Before this pass:

- Frostburn, Aether Flow, Frost Nova, Arcane Disruption and Arcane Pulse used the shared
  "Default Spell Visualization" (9): a cast animation and nothing else.
- Fireball used "Default Projectile Spell Vis" (8): an untextured sphere mesh.
- Sleep, Conjure Lesser Manastone, Fire Barrage and Chilled had no visualization at all.
- Frostbolt and Ice Lance shared one entry (3) whose trail was `Particles/Testing.hpar` and whose
  impact used `FrostImpact.hpar`, which renders as opaque rectangles (`Additive.hmat` is Unlit).
- Every sound was a legacy file path; none went through the sound catalog.

## Art direction

One identity per school, visually and sonically, so spells are distinguishable at a glance and
with eyes closed:

| School | Particles | Audio |
|---|---|---|
| Frost | hair-thin cold threads, tumbling splinters that flash, fibrous low mist, ice spikes on the ground | glassy chimes, cracking ice, cold wind, bell-like tails |
| Fire | licking flames that burn away from the edge, embers that fly in arcs, little smoke | ignition whoosh, crackle, deep explosive body |
| Arcane | threads of light that wrap balls and bodies, a hairline rune circle on the ground, dust of light | resonant tonal chimes, choral-synth pad, glitter |

Rules that keep the effects fine:

- Threads are 0.015 to 0.04 units wide, splinters and sparks 0.01 to 0.06. A weak effect gets more particles
  or more light, never larger ones. Only mist is large, in several faint wisps on top of each other.
- Everything moves: ribbons (`RENDER_TRAIL`) circle and rise, splinters tumble, flames burn off.
- No star shape and no round blob as the visible motif.
- Ribbons behind a projectile live 0.3 s. Longer ones draw a ring where the projectile stopped.
- Judge every effect at night and by day, with `mmo_edit --capture-particles` and in the client.

Recipes: `tools/particle_gen/recipes/mage_{common,frost,fire,arcane}.py` on top of `fx_common.py`, output in
`data/client/Particles/Mage/`; material and sprites in `data/client/Particles/FX/`. Sounds:
`tools/sfx_gen/recipes/mage_layers.py`, output in `data/client/Sound/Spells/Mage/`.

## Installed presentation

Visualizations, sound entries and spell links are written by
`tools/mage_visuals/author_mage_visuals.py` (validate by default, `--apply` writes the editor
and ClientDB copies of `sounds.data`, `spell_visualizations.data` and `spells.data`). Unlike the
warrior script it writes `spells.data`, but only `visualization_id`: most mage spells pointed at
shared default entries that clerics and creatures also use. The superseded mage-only entries 1,
3, 10 and 24 are left in place, unreferenced.

| Spell (ids) | Cast | Release / impact | Aura |
|---|---|---|---|
| Frostbolt (3, 18, 158) | CastLoop + FrostHandChannel + frost channel loop | Frostbolt projectile trail; FrostboltImpact at `spine_03` + shuffled impact pair + flash light | cold tint while slowed |
| Ice Lance (187) | -- | IceLanceTrail projectile; IceLanceImpact | -- |
| Frostburn (5) | frost channel | ChilledBurst + sound on the primary target | FrostburnVeil loop |
| Frost Nova (68) | -- | FrostNova ground burst + sound + light | icy tint + FrozenRoot loop |
| Frost Armor (6) | -- | FrostArmorBurst + sound + light | FrostArmorAura loop (30 min, deliberately sparse) |
| Chilled (22) | -- | -- | ChilledBurst + sound + tint on apply |
| Fireball (4) | CastLoop + FireHandChannel + fire channel loop | FireballTrail projectile; FireballImpact + shuffled impact pair + light | FireballBurn loop during the DoT |
| Fire Blast (7) | -- | FireBlastHand at `hand_r`; FireBlastImpact eruption at the target's feet + sound + light | -- |
| Fire Barrage (150) | CHANNELING: `Channel` loop pose + FireHandChannel + fire channel loop, held until the channel ends | -- | none (see below) |
| Fire Barrage Projectile (152) | -- | per wave: FireBlastHand flare at `hand_r` + shot sound, three arcing FireBarrageTrail comets; FireBarrageImpact + quiet impact sound | -- |
| Aether Flow (11, visualization "Mage - Arcane Intellect") | -- | ArcaneIntellectBurst + sound on the target | -- |
| Sleep (72) | CastLoop + ArcaneHandChannel + arcane channel loop | SleepApply at `head` + sound | SleepAura loop above the head |
| Arcane Disruption (75) | -- | ArcaneDisruptionCast at `hand_r` + sound; ArcaneDisruptionImpact at `head` + light | -- |
| Arcane Pulse (198) | -- | ArcanePulse ground burst + sound + light | -- |
| Conjure Lesser Manastone (124) | arcane channel | ManastoneConjure + sound + light | -- |

Every instant also plays `CastRelease`. Orc rigs have neither `CastLoop` nor `CastRelease`; the
service skips the animation and still plays particles, light and sound.

### Rules the data follows, and why

- **No sound on AURA_APPLIED or AURA_IDLE** (validated). AURA_APPLIED fires again whenever a unit
  carrying the aura comes into view, so a buff sound there would replay for every buffed player
  who walks past. Buff feedback with sound sits on CAST_SUCCEEDED or IMPACT. Chilled is the one
  exception by design: it lasts 5 s and is the only feedback the attacker gets.
- **Only CASTING kits loop.** The channel kit carries CastLoop, the hand particles, a hand light
  and a looping catalog sound; CAST_SUCCEEDED / CANCEL_CAST tear all of it down. Looping
  *particles* elsewhere (trails, aura states) need no kit flag -- the `.hpar` loops and the
  engine destroys it on projectile impact or aura removal.
- **Fire Barrage uses CHANNELING, not CASTING.** It is channeled: the server sends SpellStart,
  ChannelStart and SpellGo in the same tick, so a CASTING kit would be spawned and destroyed by
  the SpellGo in the same frame. CHANNELING kits start on ChannelStart and are held until
  ChannelUpdate(0), which every channel end sends (expiry, movement, interrupt, target loss).
  Every triggered 152 wave additionally flares the casting hand.
- **Aura kits are TARGET-scoped** (validated). Aura events pass the aura holder as the target; a
  CASTER-scoped aura kit would be keyed on the caster and never torn down.
- **Fire Barrage has no AURA_IDLE kit.** It applies spell 150 auras to both the caster and the
  target, and an aura-scoped kit plays on whoever holds the aura -- the target would get the
  caster's hand effect.
- **Fire Barrage impacts are quiet.** The projectile manager raises one IMPACT per projectile,
  so a wave produces three impact sounds and particles at once.

## Engine changes

1. **Aura visuals survive the cast ending.** CAST_SUCCEEDED and CANCEL_CAST used to clean up
   every effect the caster had for that spell, including AURA_IDLE effects, so recasting Frost
   Armor stripped its idle visual for the remaining 30 minutes. This branch first fixed it with an
   `auraBound` flag; the cleric branch, merged to develop first, fixed the same bug more generally
   by splitting effects into cast phase and non-cast phase (`spell_visual_rules.h`,
   `IsCastPhaseEvent`), which also protects self-impact effects. The merge keeps only the cleric
   mechanism.
2. **Projectile trails fade instead of popping** (`projectile_manager`). The trail particle
   system was destroyed in the frame of impact, deleting every world-space particle it had left
   behind. On impact the trail now stops emitting and stays at the impact point until its
   particles have died (3 s safety limit).
3. **Visualization state is reset on world leave** (`SpellVisualizationService::Reset`, called
   from `WorldState`). The service is a process-lifetime singleton holding raw pointers into the
   world scene; a record that outlived the scene was dereferenced as soon as the same
   character's guid resolved again after re-login. This predates the branch, but a long-lived
   aura record (Frost Armor) that now survives recasts made it the common path.

4. **Projectiles launch from the hand and fly at the torso** (`projectile_manager`). The client
   ignored `ProjectileVisual.spawn_bone` and started every projectile at the caster's feet,
   aimed at the target's feet; only the editor preview resolved the bone. Projectiles now start
   at the spawn bone's world position as posed at launch (spawning is already delayed to the
   cast animation's release) and aim at the target's `spine_03`, with height fallbacks (1.2 /
   1.0) for models without those bones.
5. **CHANNELING visualization event** (`SpellVisualEvent` 9, both proto copies). Started by
   `SpellVisualizationService::BeginChannel` on ChannelStart, ended by `EndChannel` on
   ChannelUpdate(0). Channel effects are keyed by `spell_visual::ChannelKey` so neither the
   spell's cast-end nor its aura removal touches them, and while a caster channels, terminating
   events (the channel spell's own SpellGo, and every SpellGo of the spells it triggers) leave
   its locked loop animation and loop sound alone. Triggers cannot play it: the trigger editor
   and the world server stop at AURA_IDLE. Not every server path sends ChannelUpdate(0) (a
   caster despawning mid-channel; consumption failing after ChannelStart is sent), so a channel
   also ends when its caster is destroyed client-side and is treated as over 2 s past its
   duration -- a stale record would keep suppressing the loop cleanup of the unit's later casts.

None of these touch the wire: visualization contents and event values never cross it; no
`ProtocolVersion` bump.

## Sounds

See `tools/sfx_gen/recipes/mage_layers.py`. 23 sounds, each mixed with `tools/sfx_gen/layer.py` from two to
five separately generated layers (attack, body, detail, tail; ElevenLabs `eleven_text_to_sound_v2`). One prompt
that lists several elements comes back as one dominant sound, so every element has its own prompt. Balance and
level were set by measurement; the three channel loops have different peak targets because they are matched by
loudness. `recipes/mage.py` holds the prompts of the first version.

The three channel sounds are mixed from layers that are seamless loops already (`"loop": True`). Such layers are
generated with the model's `loop` option and fetched with `fetch.py --loop` (`postprocess.process_loop`): no
trimming or one-shot fades, only
a 40 ms *linear* seam crossfade and normalisation. Linear because the two ends of a near-seamless
loop are strongly correlated, and an equal-power blend of correlated signals swells by up to
3 dB mid-fade.

## Remaining work

- The sounds have been checked by measurement and mix, not yet by ear in a fight.
- Frost Nova and Arcane Pulse play their ground effect from CAST_SUCCEEDED on the caster; there
  is no per-target impact for AoE spells (the same confirmed-hit-list limitation as Cleave).
- Projectile ribbon trails and projectile lights still pop on impact; only particle trails fade.
  The editor's preview uses its own projectile manager and does not show the fade.
- One looped sound per actor: an aura expiring on a casting mage can still affect its channel
  loop, depending on whether the aura's visualization owns the loop.
- Orc rigs need cast animations.
