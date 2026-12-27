# Zones inside buildings, zone sound by day and night

Zones are looked up by the client only. They decide the name on screen, music, ambience and the look of the sky.

## Which zone counts

1. **Areas of world models.** A world model (`.hwmo`) can hold areas: a name, volumes and a zone. An area overrides whatever
   is painted on the terrain below it. Among several areas around the character the one with the smallest volume wins.
2. **The terrain**, painted in the world editor (33 m tiles), where no area is.

An area names its zone in one of two ways:

- **a zone of its own**, for a building that stands once (the inn of Haven, a child of the town's model);
- **none**, for a model that is placed several times. Then the zone set on the *placement* counts, so the Oakenshire Inn and
  the Crossroads Inn share a model and are two places. If the placement has none either, the area does nothing.
  Child world models take the zone of the placement they belong to.

The client asks at chest height (1 m above the feet), so an area may begin right at the floor. Areas have nothing to do with
rooms (groups) and portal culling: a building without rooms can have areas.

**Volumes** should end inside the walls, or the music starts in front of the house. They must overlap where one walks from one into
the other, also on stairs between storeys: a gap of a few centimetres starts the music anew.

## Setting it up

- *World model editor*, "World Model Settings" -> **Areas**: add an area, its zone and its volumes (orange lines), or take over the
  volumes of the selected group.
- *World editor*, details of a placed world model -> **Zone inside**.
- Unattended: `mmo_edit --apply-prop-kit <job.json>` with `worldModelAreas` and `assign[].zone`, see
  [world-model-prop-kits.md](world-model-prop-kits.md). The inns are in `data/world/kits/inn_areas.json`.

In the files: chunk `MOAR` of the `.hwmo`, chunk `WZON` of the `.wobj`. Both are written only where they are used.

## Day and night

A zone (`zones.data`, zone editor -> Audio) has four sounds: music, ambience, night music, night ambience. An empty night sound means
"as by day". Per zone the night sound comes first, then its day sound, then the parent zone, unless the zone does not inherit
(`ResolveZoneSound` in `src/shared/client_data/zone_sounds.h`).

Night lasts from **19:00 to 06:00** game time (`IsNight` in `src/shared/game/time_of_day.h`). At these times the old and the new sound crossfade
over the fade times of their sound entries, 3 seconds each, exactly like at the border of two zones. A sound that stays the same plays
on without a break. To hear it: `settime 18:59` and wait, or `settime 23`.

| Zone | Day | Night |
|---|---|---|
| Falwyn Forest and its sub zones | `ForestNormalDay.ogg` | `ForestNormalNight.ogg` |
| Haven and its sub zones | `HavenTownDay.ogg` | `HavenTownNight.ogg` |
| Briarwatch March | `BriarwatchFieldsDay.ogg` | `BriarwatchFieldsNight.ogg` |
| The three inns | tavern music, no ambience | the same |

No zone has night music yet. The tavern music is one sound entry with two files; each visit plays the one that was not
heard last.

The night loops were made with ElevenLabs (sound effects v3, 30 s, loop). They are only matched in level and cleaned of a 200 Hz hum;
they must not be trimmed or faded, or the loop gets a seam.
