# The inns: guests, fires and chimney smoke

The inns of Oakenshire, the Crossroads and Haven have guests who sit, talk, get up and walk about. The story they
tell together is in [the world bible](world/bible.md), section 3.11 ("The jug at the Crossroads").

## People

| Inn | Who | What they do |
|---|---|---|
| Oakenshire | Nessa Thrale | sits by the fire, now and then fetches something at the bar |
| | Bryn Colley | serves: bar, tables, back |
| | Dunstan Rook, Tamsel Birch | talk at a table |
| Crossroads | Wat Tarrow | sits beside the empty chair with the jug (`data/world/kits/crossroads_inn_chair.json`) |
| | Lina Coldwell | serves |
| | Osk Fennimore | draws maps at a table, gets up to look at them |
| Haven | Rosalind Tull | behind the bar (she used to stand on the square) |
| | Jory Pell, Mabeth Crane | play dice at the window |
| | Dickon Sprule | serves |
| | a stonemason, a carpenter | 21:00 to 06:00, switched by the triggers `Haven - Daytime` and `Haven - Nighttime` |

Spawns are named `<Inn> - <Name>`. A conversation is one trigger per exchange (say, wait, the partner answers) and a
timer trigger on the first speaker's unit that picks one of them (`<Inn> - <A> and <B> - Talking`).

## Sitting at a waypoint

A waypoint of a patrolling creature can hold more than a waiting time (`Waypoint` in `maps.proto`, editable in the
world editor below "Edit Patrol Waypoints"):

- **Face** (`rotation`): the direction to look in while waiting. The creature is also put exactly on the point. That
  matters for chairs, because the navigation mesh ends in front of them.
- **Stand state** (`standstate`): sit, sleep or kneel while waiting. The creature gets up, takes a moment
  (`CreatureAIIdleState::GetUpTime`) and walks on. A fight or a reset also makes it get up.

Put a waypoint without a waiting time on the floor beside the seat, at most 1.5 m away, before the seat and once more
after it. The step between the two is taken at once. Without them the creature walks over the bench or gets up standing
on the chair.

Both need a waiting time. **Sitting / Sleeping Pose** (`defaultemote`) of the spawn picks how it sits. Without one a unit
sits on the ground. For chairs there are three pose variants, each a loop of about 15 seconds with looks, shifts of
weight and gestures, on both human rigs:

| Emote | Clip | For |
|---|---|---|
| 13 Chair Sit | `SitChairLoop` | leaning back; needs a backrest |
| 14 Chair Lean Forward | `SitChairLeanLoop` | elbows on the knees, by a fire or on a bench |
| 15 Table Sit | `SitTableLoop` | forearms on a table; the edge about 0.3 m in front of the middle of the seat |

Give the position on the floor in the middle of the seat; the client lifts the figure onto the seat. The clips fit
seats of about half a metre. Players cannot choose these poses.

## Fires and smoke

`data/world/kits/hearths.json` adds the fires, chimneys and smoke to the building models, so every placement of a
building has them:

- fire in the hearths of the inn (Oakenshire and Crossroads share the model), the Town Hall and the Haven inn;
- smoke on their chimneys and on eight more houses of Haven, which got a chimney for it;
- the furniture of the Haven inn, which was empty.

```
mmo_edit --apply-prop-kit data/world/kits/hearths.json
```

The particles come from `tools/particle_gen/recipes/hearth_and_chimney.py`: `Hearth_Fire`, `Hearth_Fire_Large` for
Oakenshire's big hearths, `Chimney_Smoke`. The light of a hearth flickers (`flicker`). The crackle belongs to the
meshes `SM_hc_Inn`, `SM_hc_TownHall` and `Haven_Hearth` (see [mesh ambient sounds](mesh-ambient-sounds.md)).

After a change to furniture with collision, bake the navigation of its page again.
