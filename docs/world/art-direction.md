# Art direction of the world

Read this before you build, dress, light or repaint any part of the world: terrain, forests, water, roads, places,
models and textures for them, zone light. It holds for people and agents alike.

The rules come from the project owner's reviews (last: 2026-12-31). Lines marked *(working value)* are numbers that
worked in the approved sample or are planned from a review; change them when a better one is found, but not the rule
above them. What stands where, and why, is in the [world bible](bible.md).

## The look in one paragraph

A warm, painted, stylized fantasy world. **Oakenshire as it is today is the reference**: warm wood, simple large shapes,
painted surfaces instead of photographic detail, strong light and clear shade. Not cold, not "grown-up" realism, not as
plain as the real world, and not garish either. When in doubt, put a picture of the new place next to one of Oakenshire
at the same time of day; they have to look like one game.

Colours are **stylized, strong, saturated and soft**: clear hues with gentle transitions, never pale and never harsh. This holds
for models and textures as well as for the ground.

## Shapes and surfaces

- **Murrow, Queen of the Gale** (review 2027-01-01): a powerful raven with close, swept-back plumage. Keep the
  chest strong and the neck short. Both a fluffy silhouette and a thin, long-legged one missed the mark. The
  head, throat and breast flow together. Give the toes joints, scales and curved talons. The storm concept pairs
  icy luminous eyes with blue wing markings and lightning between the flight feathers during a wingbeat.

- **Wood is warm red-brown**, never grey or beige. *(working value: mean colour of the bark texture about 96, 62, 37)*
- **Trunks need form.** Deep dark grooves, broad bands of light and dark along the trunk, grooves in the occlusion
  channel. A trunk with an even colour looks flat however good its shape is.
- **Leaves are large painted clusters in round crowns.** Light yellow-green on the outside, clearly darker and cooler
  leaves on the underside. No fine photographic twigs.
- **Stone is warm** and made of large leaning masses with chipped faces. Rounded blocks with a net of joints read as
  masonry.
- **A group of rocks is one formation**: a main mass, a second one leaning on it, lower blocks at the foot, all tilted the
  same way, with large clear faces. Single blocks thrown together look broken instead of intended.
- **A cliff is closed on every side.** Players walk above and behind it. Walls that were open at the back looked hollow
  from a mountain path; that was one of the clearest complaints of a review. Behind the edge comes a shoulder, then a flank,
  both overgrown, and they run into the ground. *(working values: shoulder 6 to 15 degrees over 4 to 6 m, flank 28 to 38 degrees
  over 6 to 8 m, then steep)* A back must not come out of the ground again on the other side of a ridge.
- **What grows on a rock is what grows beside it**: the same grass texture at the same size as the meadow, moss only where
  the ground is moss.
- **The stone runs on over the whole wall.** Texture islands in many small, turned pieces look cut up, and so does a drawn net
  of cracks. Large upright islands, few seams that fade out, and one painted stone (`Ring_Fels`) for the wall **and** for the
  steep ground beside it, at the same size and in world space, so that nobody sees where the model ends.
- Moss lies softly on top of things. No hard stripes.
- Nothing ends in the air: roots, trunks and rocks reach into the ground on every side, also on a slope.
- **A wall is no wider than the face it covers.** An end that stands free beside the slope shows a flat cut side. Use a narrower
  stone there or move it until both ends disappear in the land.
- **Where carts, rails, stacks and houses stand, the ground is level.** On tilted ground one end of them floats. A yard is cut into
  the slope, and the cut shows as bare earth or rock.

## Ground and plants

- **Ground plants take on the colour of the ground they stand on.** Grass, ferns and herbs that stand out in colour look
  artificial; this was one of the clearest complaints of a review. They are darker than the leaves of the trees and get
  darker towards the foot.
- No single bright tufts on dark ground. High grass belongs to the meadow grass of the terrain (`GrassBlade`), which
  takes its colour from the ground by itself.
- No material setting that lights plants in the shade (`AmbientFill` 0 on ground plants).
- Banks are moss and grass with a few bare spots, not bare earth.
- **Nothing grows upright on a steep bank.** Grass blades standing on a slope look wrong; there it is moss, ivy that lies
  on the ground and small ferns. *(working value: from about 33 degrees)*
- Flowers grow in patches of one kind, at edges and in clearings.
- **A new ground never thins out what grew there.** Moss under the trees carries as much grass and as many flowers as the meadow beside
  it ("very little grass now compared with before"). Count the plants per square metre before and after when a ground is replaced.
- **No crossed cards for flowers and low plants.** Seen from above they form an X, and players look down on them all the
  time. Build small real shapes: single stalks, leaves and heads turned in all directions. Look at every plant from above.

- **Regions change gradually towards their neighbours.** A dry region may be golden where it borders on the plains, but towards
  Oakenshire it is green and wooded like Falwyn (user, 2027-01-01, about the Leeward Heath). Falwyn is a lush green wood: a region
  that is dry from edge to edge looks like another country. Use the trees of the neighbour at the border and let them thin out.
- **No seam between two regions.** Where both let their ground fade out to plain lawn, a smooth, straight band stays between
  them that shows from above and from every hill. The ground goes on across the border: cushions, shade of the wood, moss and
  dry grass reach over it in uneven patches that get fewer on the other side. No patch ends on the straight edge of a tile.
  A bank between them never runs straight for long, and neither does a colour: where only one of the two regions has gold grass or
  heather, it begins in bays and tongues, somewhere between 0 and 130 m behind the border. A ragged edge of 20 m is not enough, from
  above it still reads as a line. Look at every finished border on the minimap, without the trees.

## Light

![Left: much ambient light, flat. Right: strong warm sun, quiet sky, calm beams](reference/art-direction-light.jpg)

- **A strong warm sun against a quiet sky.** Form comes from the difference. If a shaded place is too dark, do not lift
  the ambient light of the zone by much: that makes everything flat and "unlit". *(working values, Northwood by day: sun
  (1.0, 0.90, 0.72) x 1.9, ambient around (0.09, 0.10, 0.11), contrast 1.15, saturation 1.0)*
- **Haze separates the layers of a forest, it never lies over what is near.** Trunks in the foreground stay clear.
- **Light beams are subtle**: few, soft, wide. They must not catch the eye or veil a trunk. *(working values: `light_beam_strength` 0.38, `light_beam_width`
  2.8, `canopy_haze_density` 0.0018; the beams grow with the strength of the sun)* The light patches on the
  ground may be strong; they get a strength of their own (zone field `light_patch_strength`, there 1.25; comes with the
  branch `feature/falwyn-ring`).
- Saturation comes from the paint and the sun, not from the zone's colour filter.
- Places of one region share a family of colours. Moods shift the region's light a little and blend slowly
  (14 to 16 s); at most one place in an area may stand out.
- Judge every light in the morning, at noon, in the evening and at night.

## Composition of land and forests

- **Design the playable floor first**: rooms and lanes wide enough to fight in. *(working value: free circles of 25 to
  65 m per room, nothing solid within 2.5 m of the middle of a way)*
- **Bound it with land**: banks, hollow ways, rock walls, roots. Smooth land without edges is boring and gives no
  orientation.
- **Density stands behind the bounds and overhead**, not on the floor. A few very large trees carry the space, small
  trees stand in groups in front of them, shrubs at the edges.
- Never fill an area with evenly spaced trees.
- Every room has one thing to look at.
- **This is a fantasy world.** Each region has one large landmark that could not exist in reality, where a road runs
  towards it. Beyond that stay measured: strong at a few places, not everywhere.
- Regions differ. Make variants of meshes and plants where they are missing instead of using the same ones everywhere.

## Mountains and the horizon

- **A wide view ends at mountains, not at a flat edge of grass and sky.** The world was too flat: outside of Oakenshire's
  basin hardly any land rose above 45 m. Where it suits the place, a road, a field or a market has a mountain or a range
  behind it, as in the concept arts.
- **Work in three distances.** Close: a slope with rock, wood and a way. Middle: one massif with a shape of its own that tells
  the player where they are. Far: ranges that fade into blue haze, one behind the other.
- **A range has a line, not a row of cones.** One main ridge, spurs that run down from it, saddles between the peaks, one
  peak that stands out. Lower hills lead up to it; it never stands on flat land like a heap of sand.
- **Every range is built in its own way**, so that its outline tells a player which way they look: the Greycrown in the west is a
  crown of spires, the Greystones in the east are tilted beds of rock, steep to the west and grassy to the east.
- Mountains need a reason in the world: they divide regions, carry a pass, send down a brook, shelter a village. They stand
  where the [world bible](bible.md) and the map have room for them, not everywhere.
- Slopes a player can see up close are dressed: wood up to the tree line, meadows on the shoulders, rock models on steep
  faces. No bare terrain, no smooth ramps.
- Say for every slope whether players may go up. Either a way leads up and there is something to find, or the slope is too
  steep to climb (more than 55 degrees) and looks it.
- Check a mountain **from the places it is made for** (at least three, at eye height, 1 to 2 km away) and with the shortest
  view distance of the options. The far terrain has to show it on Low as well.

## Relief of the ground

- **A model and the terrain run into one another without a visible edge.** A crater rim, a bank or a slab that only stands on
  the ground was rejected ("does not fit into the terrain at all"). A model that carries on the ground takes the terrain's
  own material, its heights and its colours, and grass stands over the seam. Judge it from above.
- **The ground swells in soft cushions with shallow grooves between them**, slightly darker in the grooves. It keeps
  meadows and forest floors from looking flat, and it gives the minimap something to show away from the roads. World of
  Warcraft does the same. *(working values: cushions 15 to 25 m across, grooves 1 to 1.8 m deep, rooms to fight in get
  only a hint of it)*
- The pattern is in the real terrain, heights and vertex colours from one source. **Never paint it into the minimap.**
- **Trees follow the pattern**: giants stand on the cushions, smaller trees gather round them, the grooves stay open.
  Trees that ignore it make both look accidental.
- The minimap leaves the trees out on purpose, one could see nothing below them.

## Ways and bridges

- **A way is trodden, not drawn.** Straight, even bands of one texture with hard edges were rejected twice ("primitive, too
  straight, too little variation"). A way swings, gets wider and narrower, its two tracks come and go, grass stands in the
  middle and breaks into the edges, the ground beside it is a little lower and darker. The path through Oakenshire's
  valley is the reference.
- **The land carries the way.** On a mountain the slope is one hillside and the way lies in it: rock or a bank on the uphill
  side, trees below, bends where the land offers room, a place to look out where the view opens. No dams, no ramps heaped
  up from bend to bend.
- **A bridge grows out of its way.** Low wing walls open towards the traveller, the paving gets loose, then single slabs, then
  only trodden earth *(working value: over 10 to 15 m)*. The abutments stand in rock, the ends lie level with the way, no
  grass comes through the slabs, no crown of a tree hangs over the deck.
- Bridges and walls are of the same warm, mossy stone as the rocks around them.
- What stands beside a way needs its own room: rock 2.5 m from the middle of a small path, giants 6 m.
- Look at every way from eye height in both directions **and** from above, then walk it in the client.

## Water

- **Dare to build large and deep water.** Earlier rivers were too narrow and dainty, and hardly any lake was deeper than
  2 to 3 m. A border river is a real obstacle, a lake has a deep middle.
  *(working values: border river 25 m half width and 4.6 m deep; lakes 11 to 14 m deep; a forest lake 13 m deep and up to
  76 m wide)*
- **A lake must be seen from the road.** The land falls towards the water over the last 30 m: no bank, knoll or mound between
  the way and the shore. Check it from the way at eye height, not from above.
- Give a lake one thing that draws the eye, such as a giant tree on a peninsula, and a way all round it.
- Keep the contrast: a few large waters, and brooks that stay small.
- Shores have a shallow shelf with reed or gravel, then the ground drops.
- Look at water by day and at night. Shallows are never paler than the land beside them, and they do not glow in the dark.
- Reed stands in great masses with open water between them, not as an even hem along the shore.
- What stands at the edge of deep water stands on something: dive once and look at the shore from below.
- Fords stay shallow enough to wade, bridges are as long as the river needs.
- **A waterfall is judged from above, too.** Players stand at its edge. The brook runs over rock into a worn bed, round a few
  blocks and over a rounded lip; the falling water starts where the lip ends. No flat sheet of water that stops in a straight
  line, no moss showing through the brook. *(working value: bed 1 m deep or more, below 0.9 m the water turns white)*

## Objects and places

- Every object is placed on purpose. One sentence says who put it there and what for; without it, leave it out.
- **Never use a model for something it was not made for.** No house parts as scenery, no add-on parts (half roofs,
  awnings, inner walls) as freestanding buildings. If a model is missing, build it or report it.
- Buildings and tents stand on level ground, neither sunk into a slope nor floating. Look at each from all sides.
- Villages get rough houses, not the clean ones of Haven.
- Caves and other enclosed places are world models, not holes in the terrain.
- Places are connected by roads, paths and signposts; players travel on the ground.
- PCG does the land, water, ways and forests. Landmarks and rooms are set by hand.
- **A thing that lay in the ground shows how it came out of it.** Bones, ruins and wrecks do not lie in an untouched meadow: show
  the dig with its cut edge, steps, spoil heaps and tools, or let the thing stick half in the ground (user, 2027-01-01, about the
  dragon's skeleton). Ask of every find: how did it get here, who uncovered it, what is still buried?
- **A model that stands for ground has the colour of the ground beside it** and runs out to nothing. Banks, rims and heaps that are
  darker than the earth next to them or end like a cut brick look broken (user, 2027-01-01, about the banks round the same dig).
  Measure both colours in a picture from above instead of judging by eye.

## Performance

A new area may cost at most as much frame time as the square of Haven, measured on the same machine with nothing else on
the graphics card. Simplified trees must not look broken or pop.

## How to work

1. Build **one piece** to final quality and show it before you roll it out over a region.
2. Compare pictures at eye height, before and after, and next to Oakenshire. When a finished piece is built again for a
   technical reason, the picture as a whole has to stay as good: same spots before and after, and take the change back if
   the wood got thinner or lost its composition.
3. Ask of every picture: Is it warm? Do trunks and crowns have a light and a dark side? Does anything on the ground
   stand out in colour? Is there room to fight? Is there something to look at? Does anything float or end in the air?
4. Look at it at four times of day, walk it in the real client, measure it.
5. Never show bare terrain without plants and paint as a result.
