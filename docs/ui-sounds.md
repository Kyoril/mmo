# User interface sounds

Buttons, windows, drag and drop, loot and social events play short sounds. They are ordinary entries of the
sound catalog (`sounds.data`) whose names start with `UI_`, in the category `Interface`, so the switch and the volume
slider "Interface" in the options apply.

## How a sound gets played

| What happens | Who reports it | Catalog entry |
|---|---|---|
| The cursor moves onto or off a button, a button is clicked | the button itself | `UI_<SET>_HOVER`, `UI_<SET>_HOVEREND`, `UI_<SET>_CLICK` |
| A window opens or closes | the frame itself | `UI_<SET>_SHOW`, `UI_<SET>_HIDE` |
| Something is picked up or put down with the cursor | `Cursor` | `UI_ITEM_PICKUP`, `UI_ITEM_DROP`, `UI_SPELL_PICKUP`, `UI_SPELL_DROP` |
| Anything else | Lua: `PlayUISound("FRIEND_ONLINE")` | `UI_FRIEND_ONLINE` |

`<SET>` is the frame's `SoundSet` property:

```xml
<Frame name="InventoryFrame" ...>
	<Property name="SoundSet" value="Bag" />
```

- Buttons and combo boxes have the set `Button` without being told. Slots with an icon use `Slot`, which is quieter.
- Other frames have none and are silent. A window needs the property.
- `None` makes a button silent. Slider and scroll bar thumbs have it by default.
- A name without a catalog entry is silent. That is how slots have no sound for the end of a hover.
- A frame that hides itself while another window is open, such as the tutorial panel, gets no set: its show would drown the
  other window's hide. It plays its sound from Lua when it has something new to say.

A new group of windows is a new value and two catalog entries, no code.

## What is not heard

`FrameManager::NotifyFrameSound` stays silent while the interface is being loaded, while it is hidden for a cutscene, and
for the hover of a button that is disabled or gone.

`FrameSoundQueue` collects what one rendered frame brought and keeps the most telling part:

- Moving from one button straight to the next plays only the new hover.
- A click that opens or closes a window, or plays a sound of its own, is not heard as a click.
- A window that replaces another plays only the opening. An invitation plays without its dialog.
- Putting something down where something else lay plays only the put down.
- Repeated sounds keep a minimum gap: hovers 40 ms, looted items 90 ms, errors 400 ms, online and offline 1 s.

Spell and attack errors have a voice line of the character and therefore no error sound.

## The sounds

Their character is wood, leather and paper with a quiet glass or bell note on top. Opening something has the shimmer of the same
glass chime, closing is shorter, darker and quieter. Notes stay in C major.

`tools/sfx_gen/recipes/ui.py` holds the prompts and says which takes a sound is layered from. To add or change one:

1. Generate four takes with the prompt (ElevenLabs, `eleven_text_to_sound_v3`), named `<SoundKey>_take<n>.mp3`.
2. Add it to `SOUNDS` and `MIXES`. A second list of layers is a variant, the game picks one at random.
3. `py -3.14 tools/sfx_gen/build_ui_sounds.py <folder with the takes>` writes the files to `data/client/Sound/Interface/UI/`. All
   have the same peak; the volume is set in the catalog. `--only <NAME>` builds one, which is enough when only its takes are at hand.
4. Add volume and pitch range to `tools/sfx_gen/wire_ui_sounds.py` and run it. It writes both copies of `sounds.data`.

Volumes follow the loudness that is heard: hovers are barely there, clicks and windows sit 8 to 10 dB above them, messages from other
players a little higher, and everything stays below the quest and level-up fanfares.

## Checks

`tools/tests/test_ui_sounds.py` compares the names used in XML, Lua and C++ with the catalog, in both directions. The rules above
are covered by `frame_ui_tests "[frame_sound]"` and `frame_ui_input_tests "[frame_sound]"`.
