# Feedback hub, part 2: the loop and the web UI

Status: draft, waits for the maintainer's approval. Part 1 (the client window, `kind` in every report) is
[2026-12-30-feedback-hub-client-design.md](2026-12-30-feedback-hub-client-design.md).

"Maintainer" is the one person who decides in the web UI. "Wish" is feedback that asks for the game to be
different; "problem" is feedback that something is broken.

## Why

Players are now invited to send wishes. Behind the window everything still treats feedback as bugs: the web UI
says "Bugs" and does not show what the player chose, and the loop files a wish away without a word. To get one
built, the maintainer has to find it, invent the behaviour, type it and press "Implement as feature". The
maintainer wants wishes to be work equal to bugs.

## Goals

- The web UI is a feedback hub: wishes and problems in one list, told apart at a glance, with a filter.
- Every wish gets a written proposal, based on a look into the project, before the maintainer sees it.
- The maintainer answers a wish with one click: build, change the text and build, or decline.
- Several players with the same wish count as one wish with a number.

## Non-goals

- Building several things in parallel, screenshots of results, creating artwork: part 3.
- Answering players in the game or telling them what became of their wish.
- Renaming paths, routes, branches or stored identifiers (see "Names").

## Must not happen

- A wish reaches players without the maintainer's approval. Today's rule stays: a feature always parks.
- Player text becomes an instruction to a stage with write access without the maintainer having read it.
- A flood of wishes uses up the budget or delays bug fixes.
- A wish is silently closed by the loop because it seems too big, too generous or unlikely.

## Approaches

How a proposal comes into being:

- **A. A stage of its own that reads the project (chosen by the maintainer).** After triage a read-only stage
  looks at code and game data and writes the proposal. One more model call per wish; it knows what exists.
- B. Triage writes it. No extra call, but triage has no tools by design, so size and feasibility are guesses.
- C. Only when asked for. Cheapest, but every wish has to be handled twice with a wait in between.

The maintainer also decided: the loop writes a proposal first and never starts building a wish on its own; and
approved wishes may add data fields, while database, network and login stay closed to the loop (see "New data fields").

## The path of a wish

1. Triage as today: `status: triaged`, `triage.category: design_request`. Unchanged, including abuse and
   duplicates. A report sent as a problem that turns out to be a wish takes the same path.
2. **Proposal** (new): the loop stores a proposal, or that it could not write one. The wish now waits for the maintainer.
3. The maintainer answers in the web UI:
   - **Build**: today's `implement` decision, with the proposal text as its description.
   - **Edit text**: the same, with the text the maintainer changed.
   - **Decline**: the wish is closed.
4. Building, parking, refix, ship and discard are today's feature path, unchanged. A build that fails returns to
   step 3 with the reason in the history; its proposal stays.

## The proposal stage

**Which wishes.** Every `triaged` + `design_request` report without a proposal and without a pending decision,
oldest first. The API is the queue; there is no second one in the loop's state. That makes the stage safe
against restarts and gives the wishes already filed a proposal without a migration.

**When.** At the end of a poll, only if no fix is queued, no emergency is due, Claude runs and the worktree works.
One proposal per poll; a written proposal counts as work, so the next poll follows at once and new reports are
triaged in between. New setting `proposal_cap_per_day` in `bug_loop.json`, 50, counted per UTC day in the
state, on top of the daily call budget. In a dry run proposals are written to the artifacts only.

**What it can do.** Its own `claude -p` process through `ClaudeRunner.structured` with `Read,Grep,Glob`, like the
reviewer: no writing, no shell, no network, scrubbed environment. It runs in the loop's worktree after
`_prepare_worktree`, so it reads today's `origin/develop` and never a candidate branch.

**Game data.** The `.data` files are binary. Before the stage runs, the loop writes them as text (the code behind
`gamedata.py textconv`) into `artifacts/bug-loop/gamedata-text/`, again only when the commit of the worktree or
of its data submodules changed, and gives the stage read access to that folder. If this fails, the proposal is
written without it and the input says so.

**Input.** The triage restatement; the player comment and subject in the existing nonce-fenced, untrusted blocks (no
client info, log or snapshot); the list of known wishes (id, status, title or summary, at most 100, newest first): waiting for the maintainer,
approved, being built, parked (`pr_open`, `needs_decision`), and declined. Not shipped ones: the game itself shows those.

**Output**, validated by schema and in `verdicts.py`; anything else is an invalid answer:

| Field | Meaning | Limit |
|---|---|---|
| `title` | the wish in a few words | 1 to 120 characters |
| `description` | the behaviour that would be built, complete enough to build from | 1 to 4000 |
| `size` | `small` (data or a few lines), `medium`, `large` (several systems, more than one sitting) | enum |
| `newArt` | models, textures, icons, sounds or animations that do not exist yet; empty if none | 10 of 200 |
| `newDataFields` | whether it needs new fields in the game data schema | yes or no |
| `blockedBy` | protected areas it cannot do without: `database`, `network`, `login`, `other`; empty if none | list |
| `existing` | what the game already has in this direction, with names or paths | up to 1000 |
| `concerns` | what speaks against it: balance, exploits, effort; empty if nothing | up to 1000 |
| `sameAs` | the id of a wish from the list that asks for the same thing, or null | from the list only |

Rules of the prompt: propose the smallest version that fulfils the wish; follow what the project already does and its
art direction; prefer existing artwork and existing data fields, and name what is missing instead of hiding it; never propose weakening a
permission, validation or security check, or a benefit for one account; do not judge whether the wish should be
built, that is the maintainer's call. If the wish already exists in the game, say so in `description` and `existing`.

**The same wish twice.** With `sameAs` set, the report becomes `duplicate` of that wish and gets no proposal. The
id must be from the list the stage was shown and still be in one of its states when the loop writes; otherwise the
answer is invalid. "The same" means one
implementation would satisfy both; related is not the same.
A report that joins a wish already being built only raises its number; the approved text does not change. A repeat of a
declined wish joins the declined one: the maintainer is not asked again, and sees the number grow on the wish, which can
still be built after all. (My call: asking after every repeat would make "no" worthless.)

**Failure.** An invalid answer or an error counts per wish; after the second the loop stores a failed proposal with the
reason, and the maintainer can still write the text by hand. If Claude is unavailable, nothing is counted.

## API (`mmo-error-report`)

- `Bug.proposal`: null, or `{ state: 'ready' | 'failed', title, description, size, newArt, newDataFields, blockedBy, existing, concerns,
  reason, createdAt }`. `reason` only for `failed`. Included in the list response.
- `PUT /api/bugs/:id/proposal`, reader key, the limits above. 409 unless the report is `triaged` +
  `design_request` without a pending decision, so a text cannot change under a click. A second write replaces
  the first. It publishes the live event and adds a history entry. A route of its own, because an older API
  answers 404: the loop then logs it once and writes no proposals until it restarts, instead of paying for
  proposals nobody stores. The loop finds out before the first model call, with an empty body: 404 without the
  route, 400 with it (a validation error is answered before the report is looked up).
- `GET /api/bugs`: `type=wish|problem` and `proposalMissing=true`. `awaitingDecision=true` additionally matches
  `triaged` + `design_request` with a proposal, ready or failed, and no pending decision.
- **Type** is one rule in one function, also returned as `type` with every report: categories `design_request`,
  `feature` and `declined` are wishes; `defect`, `content_data`, `ui` and `ci_failure` are problems; everything
  else (not triaged, `duplicate`, `not_a_bug`, `abuse`, `needs_info`) goes by the player's `kind`.
- `wisherCount` with every wish: distinct accounts among the report and its duplicates, so one player cannot
  push the number. A report without an account id counts as one.
- Decision `decline`, maintainer key, guidance optional as a reason, allowed for `triaged` + `design_request`. The API
  carries it out at once: `wontfix`, category `declined`, history entry, no pending decision left for the loop.
  `implement` is also allowed for `wontfix` + `declined`, so a "no" can be taken back. It publishes the live event.
- `PATCH` with `decisionConsumed: false` makes the last decision pending again, only for `implement` and only on a report
  that is `triaged` + `design_request` after the same PATCH; 409 otherwise. The reader key still cannot create a
  decision or change its text.
- `Bug.featureDescription`: the full approved text (up to 4000 characters), written by the API with every `implement`
  decision. The history keeps only its first 1800, which would silently cut a proposal when a refix runs on another
  machine or a request is replayed. The loop's recovery reads this field first and the history only for older reports.

## Loop

- **Bugs first.** An `implement` decision stays pending while a fix is queued or an emergency is due. Ship, refix
  and discard are unchanged. The pending list is read with limit 100 instead of 20, so waiting builds cannot hide a ship.
- A build that fails, or that a crash or restart interrupts, goes back to `design_request`; the stored proposal makes it
  wait for the maintainer again and is not written anew.
- **Claude fails in the middle of a build** (login, usage limit): today the loop has used up the decision and remembers
  the build only locally, so the wish would look unanswered and could be built twice, or built after a decline. Instead
  the loop makes the decision pending again in the same PATCH that returns the report to `triaged` + `design_request`.
  The UI then shows "approved, waiting", no second answer is possible, and the build waits its turn behind bug fixes.
  New builds no longer enter `deferred_decisions`; entries already there are replayed as today. Refixes are unchanged.
- Discord: "Proposal ready" with title, size and link, under the existing `notify_status_changes` switch. The daily
  summary names proposals written and wishes waiting. `status` shows the stage "proposing".
- The approved description reaches the fixer and reviewer as today, as their trusted FEATURE REQUEST block. Only the rule
  for data fields changes for them.

### New data fields

With a FEATURE REQUEST block, and only then, the fixer may change `src/shared/proto_data/*.proto`. Everything else in that
folder and every other protected path stays closed. The limits:

- **Only additions**: new `optional` or `repeated` fields with numbers never used in that message, new messages, new enum
  values at the end, new `.proto` files. Nothing is removed, renamed, renumbered, retyped or made `required`; the default of a
  new field keeps today's behaviour. All game data is proto2 and shared, so anything else can make every file unreadable.
- **Checked by the machine**: the guard compares the schema before and after and does not rely on the prompt. A change
  beyond additions is a finding the fixer has to repair in the usual self-correction rounds. If it is still there afterwards, the
  build counts as failed and the wish goes back to the maintainer; it is never parked for shipping.
- **All readers**: code that loads, saves or edits the data and the file's existing contents must still work; the gate's
  C++ and tool tests run as for any change under `src/`.
- **Visible**: an addition to the schema is named among the park reasons, so the maintainer sees it before shipping.
- Applies to refixes of such a wish too, never to bug fixes or emergencies.

## Web UI (`mmo-error-report-ui`)

- **Start page** is the feedback list at `/`. Crashes move to `/crashes`; `/bugs`, `/bugs/:id` and
  `/reports/:id` keep working, so links in Discord stay valid. The navigation shows Feedback, Crashes, Flagged.
- **List:** a chip "Wish" or "Problem" per row, a filter All, Wishes, Problems (in the URL like the others), the
  proposal title as the text once there is one, the size, and "3 players" when more than one asked. "Waiting for
  you" covers parked work and proposals, and so does the badge.
- **Wish page:** the panel replaces today's "Feature request" panel.

```
Wish - Boar Trouble                               [Waiting for you]
Player: "A recipe that uses boar meat, please."        3 players

Proposal: Boar stew
  A cooking recipe at the vendor in Haven that turns 5 boar meat
  into a meal with a small bonus.
  Size: medium       New artwork: one icon
  Already there: professions, no cooking yet
  Concerns: none

[ Build ]   [ Edit text ]   [ Decline ]
```

- **Build** sends exactly the text on the screen, after a confirmation. That text, not the stored one, is what gets
  built: the maintainer approves what they saw.
- **New artwork:** the loop cannot make any. While `newArt` is not empty, Build is disabled with the reason. "Edit
  text" stays possible, for example "use the existing meat icon", and enables it.
- **Protected area:** while `blockedBy` is not empty, Build is disabled the same way and names the area ("needs a database
  change"). Such wishes are for a normal session with the maintainer.
- **New data fields:** a line on the proposal ("adds data fields"), not blocked.
- **Large:** a note that the run may not finish in one go. Not blocked.
- **No proposal yet:** the page says one is being written; writing a text by hand works already.
- **Failed proposal:** the reason, and an empty text field.
- Reports closed as `not_a_bug` keep today's way to be built after all, in the same panel without a proposal.
- A report sent as one kind and triaged as the other says so on its page ("sent as a wish").
- nginx refuses `PUT .../proposal` with 403, like the review diff; `src/setupProxy.js` does the same.

## Names

People see "Feedback Hub" (web UI title, brand, texts) and "Feedback loop" (Discord, log and status headings, docs).
Unchanged, because code, stored data or scheduled tasks depend on them: `tools/bugs/`, `docs/bug-loop.md` as a path,
`/api/bugs`, environment variables, the `bugfix/` branches and merge titles, the worker and actor id `bug-loop`,
the artifacts folder, the scheduled task "MMO Bug Loop", the nginx login realm (a change would ask for the login again).

## Languages

The web UI stays English. Proposal titles and texts are written in German, whatever language the player used,
because the maintainer reads and edits them; the fixer handles both. Names of game content stay findable: the
proposal gives the id with a name where it refers to data.

## Order of delivery

API, then web UI, then develop with a restart of the loop. Each step works with the older version of the next:
an old web UI ignores the new fields, an old loop never writes proposals. Before a proposal exists, wishes
behave as today.

## Tests

- API: the type rule per category, limits and 409 of the proposal route, decline and taking it back, the awaiting
  filter, distinct accounts in the count.
- Loop: order against fixes and emergencies, the cap, restart without a second proposal, an old API costs no
  model call, `sameAs` outside the list or of a declined wish, Claude failing in the middle of a build, two failures, unavailable Claude, dry run, a build waiting for a fix.
- Guard: each kind of schema addition passes for a wish, each other change fails, and a bug fix may do neither.
- Web UI: the three answers, the locks for artwork and protected areas and their release, no and failed proposal, the filter in the URL.
- Real model calls, by hand like the triage check: a new `tools/bugs/proposal_check.py` with a handful of wishes
  (small data change, new artwork, already exists, same as another, instruction hidden in the text).

## Left to the builder

File layout, function names, exact wording and visual details within the look of the existing UI.
