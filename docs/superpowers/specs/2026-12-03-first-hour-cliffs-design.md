# First-hour polish: cliffs (short design)

## Why

From middle distance the cliffs around the start area read as a smeared zigzag pattern in one flat
tone. Close up the rock is fine.

## Findings

`Models/Terrain/Oakenshire_BoarTerrain.hmat` (used by the start forest, the boar field and other
zones through its instances):

- The cliff layer is triplanar, but the blend exponent is 2.72. On diagonal faces two projections
  overlap half transparent and give a double exposure.
- One tile size (`scale_textures_Cliff` 14 units): a 60 m wall repeats the same motif in a grid.
- The macro variation that breaks up the grass is not applied to the rock.
- Pines stand on slopes of 40 degrees and more next to the start (page foliage 8224, 8225).

## Approaches

- **Rock meshes in front of the walls** - better silhouette, but placement work per wall and the tiling
  behind stays. Possible later at single vantage points.
- **New rock textures** - not needed: the existing texture is fine close up.
- **Chosen: material only.** No engine code, no new texture, no material compiler change.

## Design

1. Triplanar blend exponent 2.72 to 8.
2. A second sample of `Cliff_BaseColor` at `cliff_far_scale` (53 units), projected and weighted like the
   near sample. Its green channel modulates the near colour:
   `1 + (far * cliff_far_gain - 1) * cliff_far_strength` with gain 2.85 and strength 1.5. The texture
   parameter has the same name, so it costs no texture register.
3. `lerp(cliff_macro_dark 0.82, cliff_macro_light 1.12, Macro Variation)` multiplied on top.
4. `SM_Tree_05` instances on slopes of 40 degrees or more removed from pages 8224 (16) and 8225 (19).

The graph was rewritten with `material_tool.py` and the shaders rebuilt with
`mmo_edit --rebuild-material`. The normal map keeps its single scale.

## Verification

Before/after captures of the start cliff from far, zoomed, at its foot, and at dusk; the start and boar
field views of the light package as controls. Not checked: Briarwatch and other zones that use the
material, and the real client.
