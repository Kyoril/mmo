# User Interface Sounds: Design

Date: 2026-12-25. Approved by the user in the session, with one condition: an audition of the sound
character comes before the full set is generated.

## Intent

The interface is almost silent: only coins, paper, level up and quest stingers exist. Every common action
gets a short, soft sound, so the interface feels finished.

The character of the sounds follows the UI theme: a classic fantasy game with a modern, clean interface.
Muted wood, leather and cloth, with fine glass and bell tones. No electronic beeps, no hard metal,
nothing rough.

## What gets a sound

| Area | Sounds |
|---|---|
| Buttons | hover, end of hover (very quiet), click; a quieter variant for bag and action bar slots |
| Windows | open and close, per group: general window, bag, book/paper, map, dialog |
| Loot | window open and close, item received (a richer sound from "rare" upwards) |
| Drag and drop | pick up and put down, items and spells/emotes |
| Social | friend or guild member online, offline, invitation, whisper |
| Other | enter world, error message |

The coin, paper, level up and quest sounds stay. Coin and paper sounds are played through the new path.

## Rules

- Moving from one button straight to the next plays only the new hover.
- A window that replaces another plays only the opening.
- A click that opens or closes a window, picks something up or puts it down plays only that sound.
- Friend and guild member at once: one ping, not two.
- "Enter world" sounds on the click in the character selection, not on arrival, where zone music and the
  intro cutscene start.
- Nothing sounds while UI files load or while a disabled button is hovered.
- Spell and attack errors keep their voice lines and get no additional error sound.
- Everything runs in the `Interface` category, so the existing switch and volume slider apply.

## Approaches

1. **Central in the UI library (chosen).** Frames carry a `SoundSet` property and report hover, click, show and
   hide. The client resolves set and event to a sound catalog entry. New buttons sound without extra work.
2. Lua handlers per button. Frames have one handler per event, so well over a hundred places need a call,
   and every new button is silent until somebody remembers it. Rejected.
3. Sound file paths as XML attributes per frame. No volume, pitch or variants, and the same path repeated
   everywhere. Rejected.

## Builder's calls

- Names link the parts: set `Bag` and event `Show` play the catalog entry `UI_BAG_SHOW`. Lua plays named
  sounds with `PlayUISound("FRIEND_ONLINE")`, entry `UI_FRIEND_ONLINE`. A new window group is a
  property value and two catalog entries, without code.
- A test compares the names used in XML and Lua with the catalog.
- Takes come from ElevenLabs (`eleven_text_to_sound_v3`), 4 per sound. Frequent sounds keep two or three takes as
  variants, with a slight pitch range.
