# Character height in character creation

Approved 2026-12-18.

**Why:** players should be able to look a little smaller or taller than others of their race.

**What they see:** a "Height" row with a slider under the other customization choices, in 1 % steps,
from 85 % to 120 %, starting at 100 %. The preview changes live and shows the whole body meanwhile.

## Approaches

1. **Server sets the object scale (picked).** The height is a scalar customization value. The world
   server writes it to `object_fields::Scale`, which clients already apply to units.
2. Scale only in the client: every view would have to work it out, and the server would not know it.
3. Limits in the `.char` files: the servers do not load those, so they could not check the value.

## Design

- `game/character_customization/character_height.h` owns the reserved property group id, reading,
  clamping and storing the value. 100 % is not stored, so existing characters need no migration.
- Limits are `min_height_scale` / `max_height_scale` of the race, defaulting to 0.85 and 1.2, and are
  edited in the race editor. Keep both race messages (server, client) equal.
- The realm server forces a requested height into the limits on creation. The world server and the
  client do so again when they use it, so tighter limits reach existing characters.
- Height is cosmetic: melee reach ignores the scale of players and the collision capsule does not use it.
- The camera's view point follows the height, its distance stays in world units.
- The packet layout and the database schema are unchanged: both already carry scalar values.

**Not included:** changing the height of an existing character.
