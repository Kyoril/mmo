# The Skywright questline (quests 95-100)

Placement survey for the glider questline (plan `docs/superpowers/plans/2026-11-27-skywright-questline.md`).
Heights come from the `Development` nav mesh (worldkit `NavQuery`) and terrain (`worldkit query`).

## What the survey found

- No walkable high point in Haven reachable on foot: the town wall walk (y ≈ 13.5-14) and the Keep roof
  (y ≈ 24.1, plus towers at 32 / 40 / 48.7) have no path from the ground. The Keep's walkable levels
  at 0, 8.4 and 16.4 are interior floors.
- So q98 (First Flight) starts with an updraft: Elowen's "launch thermal" on Gate Island lifts the
  player to about 26 m, who then glides west over open water towards the Trading Basin.
- Vigor bounds every glide: a full pool (100) lasts about 12 s of gliding, roughly 30 m of height.
  The first plan (thermal to 45 m, glide over the gate) would have run players out of Vigor 20 m above
  the lower court, and a lower thermal does not clear the 14 m town wall. The westward route has no
  obstacle and ends in the harbour water or on the basin quay about when Vigor runs out.
- q99 (On Warm Air) rides a second column in front of the Keep onto the Keep roof. The roof has no way
  down on foot; the player glides down (the roof counts as ground, so Vigor regenerates there).

## Placement

| What | Position (x, y, z) | Size / notes |
|---|---|---|
| Master Elowen Marsh (u216) | (-662, 0.2, 890) | Gate Island, east house |
| Sailmaker Bram Tollen (u217) | (-705, 0.4, 895) | Gate Island, west side |
| Ash stave piles (object 24) ×6 | (-533, 5.2, 650), (-509, 1.0, 705), (-534, 0.8, 698), (-551, 2.6, 680), (-558, 5.4, 656), (-534, 7.4, 614) | River Valley |
| q98 updraft (area trigger 17) | centre (-683, 13.25, 880) | box 8 × 26.5 × 8, strength 8 (ground to 26.5 m) |
| q98 marker 1 (area trigger 14) | centre (-700, 22.5, 880) | box 12 × 17 × 20 (y 14-31), over the island's west shore |
| q98 marker 2 (area trigger 15) | centre (-725, 16.5, 880) | box 12 × 17 × 20 (y 8-25), over the harbour |
| q98 marker 3 (area trigger 16) | centre (-750, 11, 880) | box 12 × 16 × 20 (y 3-19), over the Trading Basin water |
| q99 updraft (area trigger 18) | centre (-689, 16, 1043) | box 8 × 32 × 6, strength 8 (ground to 32 m), Keep terrace |
| Skywright Flag (object 25) | (-689, 24.1, 1070) | Keep roof |

Marker rule: every ribbon lies on the glide line from the thermal's top (10 m forward per 2.5 m of sink)
with room above and below for a player who left the column early or late, and its bottom is out of
reach of a jump from the ground or out of the water. Ribbons are 12 m deep along the flight: the
client reports its position (and checks area triggers) every 500 ms while gliding, 5-7.5 m at glide
speed, so a thinner ribbon could be flown through between two reports.

## Ids (after merging develop, 2026-12-10)

Units 216 (Elowen), 217 (Bram), 218-220 (never-spawned ribbon credit units); items 255-258 (stave,
sailcloth, folio, gull feather) plus 181 (prototype); objects 24/25; object display 21 (flag); item
display 256 (feather); unit loot 63/64 (folio); conditions 27/28; triggers 215-218; area triggers
14-18; gossip menu 33; quests 95-100. The ids first used on the branch (units 151-155, items 182-185,
triggers 144-147, loot 37/38) were taken on develop by the Falwyn animals in the meantime.
