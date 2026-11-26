# The Skywright questline (quests 95-99)

Placement survey for the glider questline (plan `docs/superpowers/plans/2026-11-27-skywright-questline.md`).
Heights come from the `Development` nav mesh (worldkit `NavQuery`) and terrain (`worldkit query`).

## What the survey found

- No walkable high point in Haven reachable on foot: the town wall walk (y ≈ 13.5-14) and the Keep roof
  (y ≈ 24.1, plus towers at 32 / 40 / 48.7) have no path from the ground. The Keep's walkable levels
  at 0, 8.4 and 16.4 are interior floors.
- So q98 (First Flight) starts with an updraft: Elowen's "launch thermal" on Gate Island lifts the
  player, who then glides north over the harbour bridge and the gate into the lower court.
- q99 (On Warm Air) rides a second column in front of the Keep onto the Keep roof. The roof has no way
  down on foot; the player glides down (the roof counts as ground, so Vigor regenerates there).

## Placement

| What | Position (x, y, z) | Size / notes |
|---|---|---|
| Master Elowen Marsh (u151) | (-662, 0.2, 890) | Gate Island, east house |
| Sailmaker (u152) | (-705, 0.4, 895) | Gate Island, west side |
| Ash stave piles (object 24) ×6 | (-533, 5.2, 650), (-509, 1.0, 705), (-534, 0.8, 698), (-551, 2.6, 680), (-558, 5.4, 656), (-534, 7.4, 614) | River Valley |
| q98 updraft (area trigger) | centre (-683, 22.5, 880) | box 8 × 45 × 8, strength 8 (ground to 45 m) |
| q98 marker 1 | centre (-683, 38, 910) | box 12 × 16 × 4 (y 30-46), over the harbour |
| q98 marker 2 | centre (-683, 30, 940) | box 12 × 16 × 4 (y 22-38), over the gate |
| q98 marker 3 | centre (-686, 24, 966) | box 12 × 16 × 4 (y 16-32), over the lower court |
| q99 updraft (area trigger) | centre (-689, 16, 1043) | box 8 × 32 × 6, strength 8 (ground to 32 m), Keep terrace |
| Skywright Flag (object 25) | (-689, 24.1, 1070) | Keep roof |

Marker rule: every marker box is at least 14 m above the ground and the (unwalkable) wall below it, and
lies on the glide line from the q98 updraft's top (10 m forward per 2.5 m of sink).
