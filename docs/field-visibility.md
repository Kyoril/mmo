# Field visibility

Units and players replicate their state through an indexed field map (`object_fields` in
[object_type_id.h](../src/shared/game/object_type_id.h)). Each field declares who may be told its value.
The world server sends nobody else that field, and no packet at all to a client that may see none of the
fields that changed: selling an item in a busy town tells the seller's client about the money, not
everybody around.

This is a rule about what leaves the server. A client can be modified to show whatever it is sent, so
hiding a value in the UI protects nothing.

## Audiences

`field_audience` in [field_visibility.h](../src/shared/game/field_visibility.h):

| Audience | Who |
|---|---|
| `Everyone` | every client that knows the object |
| `Owner` | the player itself; for a pet or summon the player at the top of its owner chain |
| `Group` | members of the owner's group |
| `Friendly` | players the unit is friendly to |
| `Hostile` | players the unit is hostile to (neutral players are neither) |

They can be combined: `Group | Friendly` reaches both. The owner sees every field, whatever it is declared
for. Today all fields are declared `Everyone` or `Owner`; the other three work, but no field needs them yet.

## Adding a field

1. Add it to the enum in `object_type_id.h`.
2. Add it to `UnitFieldAudiences` or `PlayerFieldAudiences` in `field_visibility.h`, in the order of the
   fields. A missing, misplaced or doubly declared field does not compile.
3. Bump the game protocol version, see [protocol_versions.md](protocol_versions.md).

When in doubt, choose `Owner` and open the field up once a client really reads it from other players.
Changing the audience of an existing field is a change of its meaning on the wire, so it needs the bump too.

Client code that reads an `Owner` field of another unit gets 0. Use a field for everybody instead: other
players' equipment comes from `VisibleItem*`, not from the inventory slots.

Items, bags and world objects have no declarations. Items are only ever sent to the player who carries
them, and everything about a world object is public (its per-player flags are computed for each receiver).

## How it works

- `GameObjectS::GetFieldAudience(viewer)` gives the audiences a viewer belongs to. Relations no field is
  declared for (`UsedFieldAudiences`) are not worked out.
- `WorldInstance::UpdateObject` works out once per object which audiences the changed fields concern and
  leaves out every subscriber outside them. Changed auras always go to everybody.
- `Player` remembers for each object its client knows the audiences it had when it was last sent that
  object. If it gains one, the fields it could not see before are sent along with the next update, whether
  they changed or not. `Player::RefreshFieldAudiences` triggers this at once after a change of group or of
  the own faction.
- A client that loses an audience keeps the last value it was sent.
- Creation blocks keep their layout and carry 0 for hidden fields. Update blocks leave hidden fields out,
  including the fact that they changed.
