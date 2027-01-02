# particle_gen

Python tooling for the client's `.hpar` particle systems
(`data/client/Particles/*.hpar`).

| File | Purpose |
|---|---|
| `hpar.py` | read/write library, mirrors `src/shared/scene_graph/particle_emitter_serializer.cpp` |
| `inspect_hpar.py` | dump an effect as text, or as an editable Python recipe (`--as-recipe`) |
| `preview.py` | CPU-simulate an effect and render a contact sheet PNG |
| `make_fx_sprites.py` | generate the fine sprites of the glow material (`Particles/FX/T_FX_*.htex`); all shape is in the alpha |
| `make_fx_material.py` | generate the glow material `Particles/FX/FX_Glow.hmat` and its instances (`--instances` writes only these, which needs no shader compile) |
| `fx_shapes.py` | the drawn motifs among them: cuts, circles, light shafts, feathers, skull, drops, leaves |
| `make_sprites.py` | generate the coarser sprites `Particles/T_Particle_*.htex`, among them the fire simulation of the campfires |
| `recipes/fx_common.py` | building blocks of all effects: threads, splinters, embers, flames, mist, cuts, fronts, blood, dust |
| `recipes/` | mostly one script per authored effect, each writing its own `.hpar`; some scripts write several related effects (e.g. `warrior_abilities.py` writes seven), and shared helper modules such as `scout_common.py` write nothing themselves |

Requires `numpy` and `Pillow` (already needed by `tools/terrain_gen`).

```bash
# inspect
python tools/particle_gen/inspect_hpar.py data/client/Particles/LevelUp.hpar

# rebuild an effect from its recipe
python tools/particle_gen/recipes/level_up.py

# preview it (then look at the PNG); prints each emitter's resolved blend mode
python tools/particle_gen/preview.py data/client/Particles/LevelUp.hpar --figure

# validate structure, particle budgets, fade-out and material blend modes
python tools/particle_gen/inspect_hpar.py data/client/Particles/LevelUp.hpar --check --one-shot
```

`hpar.py` round-trips every v2.0 file in `data/client/Particles/` byte-for-byte, except
that files written before the trailing `mesh_name` field grow by the 2 bytes of an empty
string. Legacy v1.0 files are read and upgraded to v2.0 on write.

`preview.py` is a rough CPU preview. `mmo_edit --capture-particles job.json` renders effects with the engine
(HDR, bloom, trails) next to a character; the keys are listed in `src/mmo_edit/particle_capture_job.h`. It writes its
log next to the job file, so several captures can run at the same time.

### Effects carried by animated units

The optional `PART` chunk of a 0x302 mesh lists a bone name, particle system path and bone-local
offset per attachment. A living unit plays these systems continuously. Use local simulation for
arcs that should move with a feather even after emission. The unit scale affects the offsets and
velocities, while billboard sizes are in world units.

For Murrow, regenerate the shared sprite with `make_fx_sprites.py T_FX_StormArc` and the material
instance with `make_fx_material.py --instances` if their definitions changed. Run
`recipes/murrow_storm.py` after rebuilding Murrow's mesh. It replaces the attachment list and
writes the four systems. To check the actual sockets in the editor, omit standalone effects and
include this character in a capture shot:

```json
{"character":{"mesh":"Models/Creatures/Crow/Murrow.hmsh","animation":"Fly","scale":13,"mesh_particles":true}}
```

What effects should look like: `docs/particle_style.md`.

See the `particle-author` skill (`.agents/skills/particle-author/`) for the authoring
workflow, the field reference, effect recipes, and how effects get triggered in game.
