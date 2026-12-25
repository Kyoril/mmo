# PCG trail: paths that look walked on

Approved by the user on 2026-12-25 (voice request with a screenshot of the Old King's Road, then "Ja, so bauen").

## Intent

The Old King's Road outside the West Gate of Oakenshire is one flat, even band of the dirt layer, painted by hand. It reads as a road, but
it has no detail. It should look used: uneven edges, trodden tracks, dry spots, now and then a patch of grass, and
very small gravel. It is made with the PCG system, so the other roads can follow the same way.

## Goals

- A PCG node that paints a detailed path along a spline, without a repeating pattern.
- The Old King's Road, from the West Gate to just before Briarwatch, painted with it.
- Small loose stones on the path, spawned by the terrain layer exactly as the grass is.

## Non-goals and anti-goals

- No change to the course, the rough width, the lanterns or the fences. (The ground height was a non-goal at first,
  see "Second round".)
- Gravel must not collide, must not get in the way of play and must not catch the eye.
- The other roads stay as they are until the user has judged this one.

## Constraints

- Ground paint has one pixel per 0.53 m. Tracks from about 1 m wide work, narrow cart ruts do not.
- A terrain tile (33.3 m) has one material with four layers. The terrain grass and the gravel are foliage entries
  of that material, bound to a layer.
- Data lives in the `data/client` submodule; tiles are binary, so nobody else may edit pages 31_32 and 32_32 meanwhile.

## Approaches

1. **A new node that computes the paint per pixel (picked).** No repetition, works for every road, needs code.
2. Several hand-painted 20 m road sections laid by the existing road control. No code, but the pieces repeat, and
   section worlds cannot be painted unattended.
3. Only gravel on top of the existing paint. Cheap, but the band stays flat and even.

## Design

**Node `PaintTrail`** (terrain op `Trail`, open splines). Across the path, from the outside in:

| Zone | Texture | What it does |
|---|---|---|
| verge | ground | repaints a strip beside the path, which removes the old hand paint |
| edge | ground into trail | the border wanders by `wobble` metres |
| tracks | worn | two trodden tracks, broken up along the way |
| dry spots | worn | large soft spots |
| islands | ground | grass showing through, never on the tracks |
| cover | ground | a thin, uneven cover of grass beside the tracks, so that the tracks stand out |

All noise is anchored in the world, so paths that meet fit together. Trails of one node are joined before they are
painted: where two meet, neither paints its verge over the other. Both ends fade out over `endFade` metres into what
is painted there. Deleting the graph instance brings the old paint back, as with every PCG terrain op.

**Tile material `Oakenshire_Trail.hmi`**: a copy of `Oakenshire_Boars_Enhanced.hmi` with its own foliage list: the
existing grass and flowers, plus gravel on the path layer. Only the tiles the trail touches switch to it, so the gravel
stays on the Old King's Road. Rolling it out later means moving the entries to the base material.

**Control `Trail.hctl`, graph `Trails.hpcgg`** in the FalwynForest biome; one graph instance around the Old King's Road.

## Second round

The user judged the first version too primitive: tracks too straight, too little variation. They asked for more
detail, and allowed vertex shading of the terrain ("subtle, do not overdo it") and some variation in height.

- The tracks run independently of each other: own swing, width and gaps, joined and parted, with a crossing footpath.
- The path swings beside its spline, its edge frays, and bare patches lie in the grass next to it.
- PCG terrain has a vertex colour channel. A graph gives factors that are multiplied onto the painted colour, so hand
  shading stays visible. The instance record (version 3) keeps the old and new colours; undoing works as for the others.
- Relief: the path is trodden in and has soft bumps, blended with the same coverage as the paint.
  The navigation data of the two pages is rebuilt, and a lantern and two fences are set a little lower.
- An earth texture of its own for the tracks (`Trail_Worn_C`), with height for the blend, and short tufts of grass.

## Left to the builder

Noise scales, default values, which stone meshes, their size and density: tuned by looking at pictures.
