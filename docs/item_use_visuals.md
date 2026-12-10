# Item-use visuals

Every item a player can click has a "Use" animation, a particle effect and a sound.

| What | Where |
|---|---|
| Particles (17) | `data/client/Particles/Items/`, built by `tools/particle_gen/recipes/item_use.py` |
| Sounds (16) | `data/client/Sound/Spells/Items/`, prompts and mixes in `tools/sfx_gen/recipes/item_use.py` |
| Visualizations 170-184, sounds 470-485, spell links | `tools/item_visuals/author_item_visuals.py` (`--apply` writes the editor and ClientDB copies) |
| Guard | `tools/tests/test_item_visual_data.py`: a new on-use item without a visualization and a sound fails it |

## Adding a usable item

Link its spell to a fitting visualization (a new health potion uses 173), or add an entry to
`VISUALIZATIONS` in the author script.

* **Cast bar** (`use_cast`): UseStart, then UseLoop until the cast ends; the release plays UseEnd.
* **Instant** (`use_instant`, `potion`): UseStart, then UseEnd. A potion's effect waits 600 ms, after
  the gulp.
* **Food and drink** seat the player. They get no Use clip on purpose: a full-body clip would make
  them stand up again.

## Tome of Rebirth

The attribute points come back to the player. During the cast, points in experience violet collect on
a sphere around the caster. On release the sphere hangs for a moment, then every point rushes
into the chest with a comet tail, and a violet flash answers. The first wave arrives 1.15 s after the
release (`RETURN_LIFE`); the sound's swell ends and its chord strikes at the same time (`ABSORB`
in the sound recipe), and the light and body tint follow (`ABSORB_MS`). Change the three together.

The cast's particles are destroyed on the release frame, and the waves need a third of a second to get
out to the sphere, so "Held Points" stand in for them.

## Colours

The particle material is emissive and goes through the tone curve: a plain gold
`(1.0, 0.84, 0.46)` comes out orange-red in the client. `shown()` in the recipe turns the colour
you want to *see* into the emitter value. `preview.py` draws the raw value, so these effects look
paler there than in the game. Judge colours in the client.
