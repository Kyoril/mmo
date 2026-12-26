# Zones inside world models, zone sound by day and night

**Why.** Two tavern tracks lie unused. Playing them in the inns needs zones that end at the walls of a building, which the
zones painted on the terrain (33 m tiles) cannot do. The zone ambience was recorded for the day and plays at night as well.

**Goals**
- A world model can define zones that override the zone of the terrain. Each inn is a zone with its own name and music.
- A zone can have other music and other ambience at night. The change is a crossfade, like walking into another zone.
- Night ambience for the zones that have day ambience. Music stays the same by day and night for now.

**Non-goals.** No zones on the server (it knows none today), no painted interior zones on the world map.

## Approaches

1. **A zone per room (group).** What WoW does. But the Oakenshire Inn is one exterior group without rooms; making its hall a room
   would switch on portal culling for it. Rejected.
2. **Zone volumes in the zone table**, in world space. No engine format changes, but a moved building leaves its zone behind. Rejected.
3. **Areas of the world model**, volumes of their own next to the groups. Independent of culling, move with the building. **Chosen.**

## Design

- `WorldModelArea`: name, zone id, containment volumes (the type rooms use). Optional chunk `MOAR` in the `.hwmo`.
- Two inns share one model. An area without a zone of its own takes the zone of the **placement** (`WZON` chunk of the `.wobj`);
  child world models get the zone of the placement they belong to. Without either, the area does nothing.
- Lookup at the character's chest; among several areas the smallest volume wins. Where there is none, the terrain decides as before.
- `ZoneEntry.night_music_sound` / `night_ambience_sound`: 0 means "as by day". Per zone the night sound comes first, then its
  day sound, then the parent zone. Night is 19:00 to 06:00 (`IsNight`), when the sky has gone dark until the first light.
- The client asks for the zone's sounds again when the zone **or** day/night changes; `CrossfadingSoundLoop` fades over the
  entries' own fade times, the same as at a zone border.
- The inns: sub zones without the sounds of the outside, one sound entry with both tracks, so visits alternate between them.
- Editor: areas in the world model editor, the zone of a placement in the world editor, night sounds in the zone editor.
