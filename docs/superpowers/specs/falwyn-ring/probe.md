# Falwyn ring: results of the technique probe (2026-12-26)

Built in a throwaway copy of the data: pages 28_33 to 29_34 west of Haven with rolling ground, one brook, four roads and
paths, one field and wood by noise on 500 x 500 m, in two graph instances side by side.

| Question | Result | Decision |
|---|---|---|
| Time per editor job | 14 s for 8 controls and 2 instances in one run (before: about 20 s per control) | Everything goes through `mmo_edit --pcg-batch <world> <job.json>` |
| Same job, same look? | Ids seed paths and water and were random | The batch job keeps ids; two runs give the same pages bit for bit |
| Rebuild near many rivers | 13 s per instance, nearly all of it river flow of the whole region | Pages only look at rivers that can be nearest: 6 s, same bits |
| Border between two instances | Not visible: wood, brook, road and ground run on | Instances of about 250-500 m with `borderFade 0`, all from one graph and one seed |
| Steepness of roads | King's road 14 %, country roads 7-11 %, path 24 % | Limits of the plan hold (13 % / 13 % / 22 % on the profile, a little more after bending) |
| Straight lines | Roads and brook through few points look drawn with a ruler | Every line gets a sideways bend (9 m on 190 m for roads, 9 m on 95 m for brooks), ends and junctions fixed |
| Ground colour | New pages are white (255), Falwyn is 136: a hard bright edge at the page border, also today at the south edge of the built land | `"untouchedColor": "FF888888"` in every height import of the ring |
| Field beside a path | A tile has one material; the path switched it to one without soil and left a hole in the field | Ring materials share one scheme: grass, trodden earth, region texture, worn middle |
| Frame time of wood (2560x1440, five rounds) | Haven 12.6 ms GPU / 12.5 ms CPU; ring wood 10.2-11.9 ms GPU / 4.8-7.9 ms CPU | Density of the probe is allowed; budget stays "not above Haven" |
| Nav mesh | A page half covered with wood 0.6-0.9 MB, empty 0.11 MB | Tree trunks block, shrubs do not; about 75 pages add some 50 MB, to be checked against the world node's memory |
| Nav build | 4:20 min for the whole map | Once per finished region, not while shaping |

Controls and instances are single files below `Editor/Pcg/Worlds/Development/`, not in the world file: two branches that
add different places do not conflict there.
