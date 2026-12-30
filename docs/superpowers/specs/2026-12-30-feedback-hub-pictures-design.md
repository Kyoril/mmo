# Feedback hub, part 3a: pictures of what was built

Follows [the client window](2026-12-30-feedback-hub-client-design.md) and [the loop](2026-12-30-feedback-hub-loop-design.md).
Later parts, each with its own design: creating missing artwork (3b), working on several entries at once (3c).

## Why

When the loop has built something, the maintainer decides between "Ship as is", "Refix" and "Discard" from a code diff.
For anything visible that is the wrong evidence. The page shows pictures from before and after the change instead.

## Goals

- An entry that waits for the maintainer's decision shows up to three before/after pairs of what changed, each with one
  German sentence.
- The pictures are worth looking at: an AI step checks them and corrects the framing.
- It works unattended, without a game server, without a visible window and without taking the focus.

## Not included

- The running game: fights, spells in action, movement, videos. Added later if such pictures are missed.
- Pictures for entries that ship on their own, and for builds already parked before this is delivered.
- Judging the build. The picture step never changes, blocks or releases a build.

**It would be a failure if** a picture problem delayed or lost a finished build, or if a picture suggested something that
is not in the build.

## Decisions

| Decision | By |
|---|---|
| Pictures before artwork and parallel work | user |
| Windows and views first, no running game | user |
| An AI step of its own orders the pictures, looks at them and may correct twice | user |
| For bugs as well as wishes; at most three pairs; replaced by a refix; only behind the web UI's login; a missing picture never holds a build | proposed, not objected to |

## Approaches

1. **Own step that orders and checks (chosen).** Usable framing; costs one to four AI calls and some minutes per build.
2. **The fixer writes a fixed list.** Simpler, but nobody sees the pictures before the maintainer. A trial with a blind
   camera gave a hillside with half a house.
3. **An AI operates the tools freely.** Needs write access to the worktree, and before/after are hard to keep equal.

## What was measured (2026-12-30, this machine)

- `ui_test --scenario inventory_sort --screenshot`: 5 s, 0.3 MB.
- `mmo_edit --capture-view` on the Development map: Release 25 s for the first picture, Debug 14 s for three (warm), 1.8 MB
  each at 1280x720. Debug is what the loop builds already, so nothing else has to be built twice.
- Two runs of the same commit, share of differing pixels: `ui_test` 0; places at most 0.000035, also with four editors at once;
  figures at most 0.000003. Before the fixed clock, the seeds and the grass without a time budget it was up to 0.147 (water).
  A pair counts as the same up to 0.0002, windows only when equal.
- A figure takes 1 s after 2 s of start, a place in Debug 15 to 30 s.
- Exit codes of both programs: 0 a picture, 1 errors, 3 what the picture is about does not exist.
- Not measured: a locked session or a monitor that is off.

## Course

```
gate -> parked (as today) -> pictures pending
                                  |
   next poll, after decisions     v
   order (AI, reads) -> take "after" -> look (AI) -- framing wrong, at most twice --> order again
                                          | good
                                          v
                         take "before" -> upload -> page shows them
```

- **Parking comes first.** `_park` works as today, tells the API that pictures are pending for this head, and notes `pictures: {branch, base, head, attempts}` for the entry in
  `state.json`. A crash or a failed picture can therefore never cost a build.
- **Place in the poll:** one entry per poll, after decisions and queued ships, before new fixes. A decision made meanwhile
  wins, and so does a red develop: no pictures while an emergency fix is due. Before every stage the loop re-reads the entry and drops the pictures if it no longer waits for a decision or the
  branch head moved.
- **"Feature ready" message:** sent when the pictures are there or given up, not at parking, and at the latest with the next
  daily report. It carries no pictures, only the link.
- **What needs no pictures:** a diff that touches only server code, tests, docs or tools gets none without an AI call. The
  page says "No picture: only server code changed".
- **Attempts:** a failed run (tool crashed, no display, Claude down) is tried again in later polls, three times in all.
  Claude being down does not count, as elsewhere in the loop.
- **Time:** at most 45 minutes per entry, counted from the moment the gate lock is held; then what exists is uploaded, the
  rest is given up. If another session holds the lock, the loop waits two minutes for it, moves on and tries in a later
  poll; that is no attempt. The very first build of the two programs is a warm-up of its own outside the limit. All
  builds run with `-j`, and every program has a timeout.
- **Budget:** the calls count towards the daily limit. When fewer than ten are left, pictures wait for the next day.

## The AI step

Prompt `prompts/pictures.md`, tools `Read, Grep, Glob` as in review and proposal. It gets the diff, the approved text or
the triage result, the readable game data diff, a full readable copy of the game data at `head` (in a folder separate from
the proposal's copy) and the list of scenarios; when looking, also the pictures in a folder of
their own. Player text stays marked as data, with the nonce, as in the other stages.

It answers with at most three orders or with the reason why nothing is to be seen. An order has a German `title` (at most
120 characters: what to look at) and one of three kinds:

| Kind | Fields | Taken by |
|---|---|---|
| `window` | an existing scenario, or up to 4000 characters of scenario Lua; the frame it must show; size | `ui_test` |
| `place` | map; a creature or object placed on it (by its entry id, the n-th one: spawns have no id of their own), an area trigger, or a point; distance, yaw, pitch; time of day | `mmo_edit --capture-view` |
| `figure` | creature id, or character model with up to 12 item ids; animation; `front`, `back` or `side`; whole body or upper body | `mmo_edit --capture-figures` (new) |

When looking it answers per picture: `good`; `reframe` with a new order; or `drop` with a reason. It may add a `remark` of
at most 300 characters when the picture contradicts the order the build was made from ("The button is there, but its text
is cut off"). The page shows it as a note; nothing acts on it. After the second correction it can only accept or drop.

The AI cannot see heights or walls, so it names a target instead of a camera position wherever it can. The editor resolves
the target's height, keeps the camera above the ground and moves it closer when something solid is in between.

It sees the "before" pictures once as well, but can only accept or drop them.

The loop checks every order before running it: numbers in range, map and scenario exist. Creatures, models and items are
checked by the editor, which names the one that does not exist. A wrong order is
dropped with its reason; it is never passed to a shell.

## Taking the pictures

- **After** at `head`, **before** at `base`, both with the final order. The loop's own worktree is used; the programs run in
  a folder outside it with their own configuration, so they leave nothing behind in it.
- **Programs:** `ui_test` and `mmo_edit` are built in the worktree in Debug, under the gate lock. For "before" they are
  rebuilt only if the diff touches `src/` outside the servers and tests; otherwise only the data changes.
- **Scenarios:** the scenario text always comes from `head`; interface, mocks and data from the commit that is shown.
- **No "before":** "New, did not exist before" only when the loop has checked that the creature, item, map or window is
  absent at `base`. Every other failure reads "The earlier state could not be taken".
- **Same picture twice:** the page says "No visible difference" next to the pair. For that both programs get a fixed time
  step and fixed random seeds while capturing. How much two runs of the same commit still differ is measured first, and the
  threshold is set from it.

### Changes to `ui_test`

- `--hidden`: no visible window, no focus.
- `--sandbox`: the whole Lua state, interface and mocks included, starts without `io`, `os`, `package` and `debug`; only
  `os.clock` and `os.time` remain, which the mocks use. `load` takes text only, `dofile` only files of the scenario folder,
  and screenshots go only below `--out`. Today scenarios have the full Lua library, so a scenario written by the AI would be
  a way out of a step that may only read.

`ui_test` shows sample data, not the real game data: a changed item price is not visible there. The prompt says so, and the
step must not build a scenario that merely claims the new value.

### New editor job `--capture-figures <job.json>`

Draws a creature or a dressed character the way the client shows it, in a neutral stage with a floor and daylight. Underwear is
always drawn. The camera is framed by what a first picture shows of the figure; mesh bounds were too rough.

It must use the client's own rules for item displays and appearance. They cannot be linked as they are: the client reads
`client_data`, the editor `proto_data`, and one program must not link both. So the rules (order of dressing, customization,
hidden and shown parts, attachments; today in `item_display_applier`, `GameUnitC` and `GamePlayerC`) move into a library that
knows neither schema and takes either message type or plain values. Client and capture use it; the editor's two copies follow if that is cheap. The
client must look the same afterwards.

Creatures and items come from the editor data, models and item displays from the client's exported copy
(`data/client/ClientDB`), because that copy is what players see. The export copies the files byte for byte, so the editor reads
them with its own types. When the diff changes a file whose two copies differ, the
pair carries the note "Editor and client data differ".

### Creatures and objects in place pictures

`--capture-view` draws no spawns today, and the editor shows creatures without clothes. A new or moved NPC would be
missing from its own picture. A new option `--spawns` draws the objects and the dressed creatures around the camera in
their pose, with the figure code above. Creatures stand at their spawn point; patrols are not shown. A spawn that is switched
off (guests of the night) is drawn only if the picture is about it.

## API

- `PUT /api/bugs/:id/pictures/files/:head/:name` takes one PNG or JPEG (reader key, at most 4 MB, at most six per entry and
  build). The type is checked by content, the name is `<index>-<before|after>`.
- `PUT /api/bugs/:id/pictures` publishes the set: `{ actor, head, state: pending|ready|none, reason, items: [{ title, kind, remark,
  before, after, note }] }`. 409 when the entry does not wait for a decision. Only published sets are visible.
- `GET /api/bugs/:id/pictures/files/:head/:name` returns one picture (reader key).
- Pictures lie in a collection of their own, so lists and entries stay small; the entry only holds the published set.
- Publishing `pending` for a new head removes the set of the old one, and so does a new review diff: those pictures belong to
  a build that is gone. With the head in the address no browser shows an old picture under a new build.
- Pictures of closed entries are deleted after 90 days.

An API without these routes answers 404; the loop then takes no pictures and logs it once. So the API is delivered first,
as with part 2.

## Web page

```
Built, waiting for you
┌──────────────┐  ┌──────────────┐
│   Before     │  │   After      │
└──────────────┘  └──────────────┘
Inventar mit neuem Sortierknopf
Note: Der Text im Knopf ist abgeschnitten.
[Ship as is]  [Refix]  [Discard]
```

- Above the decision buttons, the diff stays below. A click opens the picture in full size; there one can switch between
  before and after at the same position.
- On a phone the two stand below each other.
- States: "Pictures are being taken" (the maintainer may already decide), the pairs, or the reason why there are none. An
  entry parked before this feature has no set and shows nothing. The page updates by the existing live events.
- The proxy answers 403 to both PUT routes, as for the proposal. Pictures are served behind the login only.

## Order of work

Windows come first through the whole path (loop, API, page), then places, then figures and creatures in places. Each step is
usable without the next; the kinds that are not built yet are not offered to the AI.

## Tests

- Loop: parking without pictures works in every failure (tool, Claude, API, crash between stages); a decision or a new head
  stops them; two corrections at most; order checks; server-only diffs; the "Feature ready" message comes exactly once.
- `ui_test`: the sandbox refuses files, processes and `dofile` outside the folder.
- Figures and `--spawns`: which parts and attachments a creature and a dressed character get, tested without a graphics device.
- API: limits, content type, publishing, removal by a new diff, 409, deletion after 90 days.
- Web page: all states, missing before, identical pictures.
- By hand: a window, a place and a figure with the real AI on the throwaway stage from part 2, plus one run with a locked
  session and one with the monitor off. If a locked session yields no pictures, the attempts wait for an unlocked one, and
  this document gets the result.

## Delivery

API image, web UI image, `develop`, restart the loop. Nothing is pushed or delivered without the user's word.
