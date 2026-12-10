# First-hour polish: Haven fountain water (short design)

## Why

The fountain in the middle of the Haven plaza was dry: two empty stone basins.

## Design

- Two placements of `Models/Desert/Water/SM_WaterPlane.hmsh` (no collision) in entity page 7713:
  the lower basin (square, turned 45 degrees, 5.2 m wide) and the bowl (1.7 m wide). The Haven WMOs,
  which are edited by hand, are untouched.
- Material `Models/Haven/Fountain_Water.hmat`: a copy of `Worlds/Water_River.hmat` with glitter, shore
  foam, flow streaks and swell switched off and a short edge fade, so it reads as still, clear water.

`Worlds/Water_Base.hmat` was tried and dropped: a flat pale-blue sheet by day, black at night.

## Known issues

- At night the water is brighter than the plaza around it. Setting the water colours, caustics and
  reflection to zero does not change that, so it comes from the refraction path of the river material
  and probably shows on rivers too (not checked).
- The square leaves narrow dry corners next to the four planters.
- The pedestal under the bowl looks white under water.
- Not checked in the real client.
