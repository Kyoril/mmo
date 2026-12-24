# Building blocks

The blocks live in `tools/particle_gen/recipes/fx_common.py` (`import fx_common as fx`). Read its docstrings before you write
an effect, and `docs/particle_style.md` for the look they serve. Every block returns one emitter that loops. Any field of
`hpar.Emitter` can be overridden by name.

| Block | Shows | Typical size |
|---|---|---|
| `threads` | ribbons that circle the emitter, wind and rise | width 0.015-0.04 |
| `spirits` | wide torn veils that wind upwards; pair with `threads` | width 0.2-0.4 |
| `flight` | ribbons that spiral around the path of a projectile | width 0.02-0.05, life 0.3 s |
| `splinters` | tumbling shards that flash | 0.03-0.08 |
| `sparks` | points of light that drift and twinkle | 0.02-0.06 |
| `embers` | sparks thrown outwards that fall in a curve | width 0.015-0.05 |
| `flames` | tongues of flame that burn away from the edge | 0.2-0.6 |
| `crystals` | ice spikes that shoot out of the ground | 0.5-1.5 |
| `halo`, `core` | light in the air, the bright point in it | 1-3, 0.1-0.3 |
| `mist`, `smoke`, `dust` | torn wisps: light, dark, lit by the scene | 0.6-2, alpha 0.05-0.35 |
| `shafts` | light that falls from above | width 0.15-0.4 |
| `feathers`, `bubbles`, `skull` | motifs of the cleric and the acolyte | |
| `slash`, `sweep` | a blade cut in the air, the arc of a weapon swung around the body | one-shot |
| `glare`, `flash` | the first moment of a hit | one-shot, under 0.2 s |
| `front`, `ground_front` | a thin front that runs outwards, in the air or on the ground | one-shot |
| `sigil`, `lasting_sigil` | a circle of hairlines on the ground: SIGIL, HOLY_CIRCLE, VOID_CIRCLE, MARK, SCRIPT, INK | |
| `blood`, `chips` | strings of blood, chips of stone, bone, wax or metal | one-shot |

`fx.once(block, count, delay=0.0, spread=0.0)` turns a loop into a one-shot of `count` particles that are born within
`spread` seconds. `fx.write(system, folder, filename)` writes the file.

## Composition

```python
def fireball_impact():
    """A flash, tongues of flame that burst apart, embers that fly in arcs, smoke that lingers."""
    return ParticleSystem(emitters=[
        fx.flash("Flash", 2.2, FIRE, 0.8, 0.16),
        fx.once(fx.flames("Burst", 0.6, 1.0, RAMP, 0.45, min_start_speed=1.0, max_start_speed=4.0), 26),
        fx.once(fx.embers("Embers", 0.05, FIRE_HOT, 1.0, 1.0, 9.0), 34, delay=0.02),
        fx.once(fx.smoke("Smoke", 0.9, 1.0, SOOT, 0.3, 1.4), 8, delay=0.12, spread=0.2),
    ])
```

Order the layers by how long they last: onset, body, detail, air. The effect then dissolves from the inside out and never
visibly stops. A long core with a short tail is the most common reason why an effect "just ends".

The emitters of an effect are drawn in the order of its list, not particle by particle: what belongs on top comes last. Layers that have to interpenetrate cleanly should have a
similar extent and a low alpha.

Worked examples: `mage_frost.py` (one school with casts, projectile, impact, aura), `interaction_sparkles.py` (fitted to
objects by the client), `campfire.py` (ambient fire).

## Projectile trails

They loop, because the projectile manager destroys the emitter on impact. `fx.flight` marks the way through the world, and its
particles ride along with the projectile. Give the head a `core` and a `halo`, and let something fall behind with
`simulation_space=hpar.SIM_WORLD`. `RENDER_STRETCHED` does not work here: the particles hardly move, so the direction of
the stretch is noise.
