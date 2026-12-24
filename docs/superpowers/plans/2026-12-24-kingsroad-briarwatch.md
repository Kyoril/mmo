# Kingsroad and Briarwatch rebuild

Implements sections 6.1 and 6.3 of `docs/superpowers/specs/2026-12-08-falwyn-valley-concept-design.md`
(agreed 2026-12-08) and the requests of 2026-12-24: Captain Vane out of the bandits' reach, a richer
marauder quest line, points of interest on the road, a livelier Briarwatch, lanterns that give light, and
more use for the glider.

## Rules

- One material family per site, few props, a composition tied to the ground. No bare mud.
- Hostiles stay at least 24 m plus their roam radius away from townsfolk.
- The road offers something to see about every 150 m.
- **The glider starts at level 10 (quests 95-100).** Nothing below level 10 needs it or points a quest at a
  place that needs it. Glider places are optional extras: a chest, an optional quest, a rare boss.
- Quest ids are never reused: 42 is retired, new quests start at 135.
- Every quest pays class xp equal to its xp, ends with a turn-in, and has its target within 250 m.

## Sites (x, z; north is -Z)

| # | Place | Where | What the player sees |
|---|---|---|---|
| 1 | Briarwatch | (-61, 540) | House in timber frame, sawyer's yard, trading stall, common table at the fire, pigs in a paddock, practice yard for the class trainers, a kept spot for the binding stone. Dirt only on lanes and the yard; grass comes back everywhere else. |
| 2 | Kingsroad Waypost | (-206, 456) | A house with an open stable, a notice board, a parked wagon and a flag. Levelled shoulder north of the road. |
| 3 | Plundered wagon | road between 1 and 2 | Plundered wagon, spilled load, three clues. First stop of Vane's line. |
| 4 | Ruined watchtower | (-290, 415) | Broken tower with stairs to a platform, fallen wall, the marauders' camp at its foot, a beacon at the top. The reserved climb to `vista_watchtower` stays free. |
| 5 | Gale Eyrie (glider, 10+) | plateau (50, 800), 68 m | Reached by an updraft at the cliff foot south of Briarwatch. Windwatcher's camp, old standing stones, a great nest. |
| 6 | Falconer's Ledge (glider, 10+) | north cliff (-125, 205), 48 m | A small ledge with a chest and a view, own updraft. |

The plateau is not connected to the ground on the navmesh (checked from Briarwatch, seven points), so it
is a real secret and needs no wall.

### Glide budget

100 Vigor; 5 to open, 4/s in an updraft (8 m/s up), 8/s in free glide (10 m/s forward, 2.5 m/s down).
A 65 m column costs about 38 Vigor and leaves about 75 m of glide with 19 m of sink. An updraft must
therefore end at least 10 m above the edge and lie at most 40 m in front of it.

## Quests

| Id | Name | Giver → end | Task |
|---|---|---|---|
| 135 | The Wagon That Never Came | Vane | Search the plundered wagon: three clues |
| 136 | One Short, Two Long | Vane | Put out the three signal lanterns around the tower, kill 6 marauders |
| 137 | The Man Who Counts | Vane | Take the tally book from Lorcan Vetch, on the lookout of the tower |
| 138 | A Light on the Tower | Vane | Light the beacon on the platform; what is left of the gang attacks |
| 139 | A Roof Before Winter | Wilmot Ansell, carpenter | Mark three storm-felled ash trunks in the woods |
| 140 | What the Wind Carries (10+) | Isbel Rowan, Windwatcher on the Eyrie | Five storm feathers from the plateau |
| 141 | Queen of the Gale (10+, 5 players) | Isbel Rowan | Kill Murrow; reward: Windwatcher's Glider |

42 goes. 41 leads to 135; 43, 44 and 78 stay. 27 and 39 keep their targets.

## Rare boss: Murrow, Queen of the Gale

Giant crow on the Eyrie, level 12, tuned for five players (reference: Cantor Veyr, level 14, five players).
Comes 1.5 to 3 hours after the last check without her, no respawn of her own. Exactly one rare item per kill (`docs/loot_design.md`), plus a chance for
a glider with glide stats, the first in the game. How she works: [docs/kingsroad.md](../../kingsroad.md).

## Order

1. Lantern light, Vane's move, data tests. Commit.
2. Terrain paint and pads. 3. Waypost, wagon, tower. 4. Briarwatch. 5. Eyrie and ledge.
6. Units, spawns, quests, boss, loot. 7. Nav pages, lint, tests, client check. One fast gate at the end.
