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

## Checks

`tools/tests/test_ui_sounds.py` compares the names used in XML, Lua and C++ with the catalog, in both directions. The rules above
are covered by `frame_ui_tests "[frame_sound]"` and `frame_ui_input_tests "[frame_sound]"`.
