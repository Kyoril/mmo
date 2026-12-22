# Tutorial: guided first quest and contextual hints

Status: approved 2026-12-22
Branch: `feature/tutorial`

## Intent

New players are overwhelmed: the UI explains nothing, nobody reads a manual, and loading tips are
rare because the world streams (they only appear at login and when entering an instance). The game
should teach itself while it is played.

Success: a player who has never seen Alestia finishes "The Boar Problem" (quest 1) without outside
help, and meets every later system together with one short explanation of it.

## Goals

- Guide the first quest step by step, then explain each further system once, when it first matters.
- Progress is stored per account on the server. Alts do not repeat what the account has learned.
- The tutorial can be skipped at once, switched off, switched on again and reset.
- Hints name the key that is really bound.

## Non-goals

- No guide character, no voice-over.
- No editor window or proto data for lessons.
- No tutorial zone, no tutorial-only quests or rewards, no changes to what quest 1 asks or gives.
- No account progress shared between realms.

## Anti-goals

- Locking controls, or forcing an order on a player who runs ahead.
- Several hints at once, hints during a fight that are not about the fight, repeated nagging.
- Walls of text. A hint has a title and at most two short sentences.

## Approaches

| | Approach | Trade-off |
|---|---|---|
| **A (chosen)** | Lessons as a Lua table in the GameUI, texts in `Localization.txt`, progress in a realm module | Triggers, windows and bindings already exist in the UI; hot reload in `ui_test`. New lessons are written in code. |
| B | Lessons as proto data with an editor window (like loading tips) | Texts can be edited without code, but needs schema, mirror, export and editor window, and conditions are still code. Not worth it for about 20 lessons. |
| C | Server decides when a lesson shows | The server does not know which windows are open. |
| D | Progress stored locally | Lost on another PC. |

## Decided by the user

- Mixed form: tightly guided start, everything else on demand.
- Plain hints that point at the matching UI element, no guide character.
- Lessons in Lua (approach A).
- Account-wide progress that can be reset and skipped completely.

Everything below fills this in; the points marked **(call)** are the author's.

## What the player sees

### Hint panel

One panel shows title, text and, where useful, the bound key. While it points at a UI element, it sits
next to that element and the element gets a pulsing gold outline. Without a target it sits at the
right of the character, so that it never covers what stands ahead (changed after the first client run; at first it was the upper centre). Only its buttons take the mouse; clicks everywhere
else reach the world.

- Guided steps show progress ("2 / 6") and the button **Skip tutorial**.
- Contextual hints show the button **Got it**.
- The look follows the active theme (Wayfinder). The first panel is shown to the user as a `ui_test`
  screenshot for approval before the lessons are built on it.

Skipping asks no confirmation. A short system message says where to switch the tutorial on again.
There is no question up front **(call)**: a prompt before the first step would be one more thing to
read, and the first panel already offers the way out.

### Part 1: guided start

Runs for a character below level 3 that has not been rewarded for quest 1, as long as the account has
not finished the guided start. It begins after the intro cutscene and the arrival title card.

The account stores only "guided start finished" (lesson 1), not the single steps. The current step
follows from the character's own state (quest 1 not taken / in the log / complete), so a second
character or a relog never lands on a step that does not fit. Walking and looting are remembered for
the session only.

| No. | Step | Points at | Done when |
|---|---|---|---|
| 1 | Look around (hold right mouse button) and walk | – | the character moved about 5 m |
| 2 | Talk to Farmer Haldor (right click) | – | a quest or gossip window opened, or quest 1 is in the log |
| 3 | Accept the quest and find the target area | quest tracker | the world map was opened with quest 1 in the log, or the player stands in the quest area |
| 4 | Fight, with the text of the active class | first action button | the first boar counts for quest 1 |
| 5 | Loot the corpse (right click) | – | any loot was received |
| 6 | Return to Haldor when the tracker says so | quest tracker | quest 1 was rewarded |

Rules:

- A step whose condition is already met is completed without being shown. If quest 1 progresses past a
  step, that step is completed too (nobody is told to loot at 10/10).
- Between step 5 and "10/10" no guided hint is visible; step 6 appears when the objective is complete.
- Being rewarded for quest 1 or reaching level 3 finishes the guided start for the account.
- Abandoning quest 1 returns the display to step 2.
- `ArrivalHint` ("Farmer Haldor could use a hand ...") is shown only while the tutorial is off, so the
  two never say the same thing at once.

### Part 2: contextual hints

| Id | Lesson | Trigger | Points at | Done when |
|---|---|---|---|---|
| 20 | Attribute points | attribute points available (first at level 2) | character button | character window opened |
| 21 | Class rank and talents | talent point available (first at class rank 2) | talent button | talent window opened |
| 22 | Equip an upgrade | a usable item in the bags fits an empty slot or beats the worn one in armour or damage | inventory button | an item was equipped |
| 23 | Rest and food | out of combat with less than 50 % health | – | character sits or eats |
| 24 | Death | the player died | death dialog | revived |
| 25 | Other classes | level 5 | – | "Got it" |
| 26 | New spell | an active class ability was learned that is not on an action bar (rare: new abilities fill the first free slot) | spellbook button | spellbook opened |
| 27 | Vendor | first vendor window | vendor window | window closed |
| 28 | Trainer | first trainer window | trainer window | window closed |
| 29 | Professions | first profession learned | professions button | professions window opened |
| 30 | Group | joined a group | party frame | "Got it" |
| 31 | Dungeon | entered an instanced map for the first time | – | "Got it" |
| 32 | Dash | Dash learned | – (the Vigor bar is hidden while full) | Dash used |
| 33 | Glider | Glider spell known and a glider equipped | – | first glide |
| 40-44 | Fighting as class 0-4 | hostile target selected while that class is active | first action button | an ability of the class was used |

Class ids are 0-4. Lesson 40 + class id is also the text of guided step 4, and completing step 4
completes the lesson of the active class. An alt or an unlocked class with a new playstyle therefore still gets its fighting hint,
and nothing else that the account knows.

Rules:

- One hint at a time. Guided steps come first, except that lesson 24 always may interrupt.
- While in combat only lessons 24 and 40-44 may appear; others wait.
- No hint during cutscenes, the arrival title, loading, or while the player types in chat.
- At least 20 seconds between two contextual hints, except for lessons 24, 27, 28 and 40-44, which
  belong to a moment.
- A waiting hint is dropped (not completed) when its reason is gone.
- A contextual hint fades after 30 visible seconds and then counts as done **(call)**: a player who
  ignores it should not see it again.

### Options

The interface category of the options dialog gets two entries: the toggle **Show tutorial hints** and the button
**Reset tutorial**. Both are offered only in the world, not in the login screen, because the progress
is only known there. The toggle behaves like every other option: Okay applies it, Cancel discards it,
Defaults sets it to on. Reset acts at once, asks for confirmation first and is not undone by Cancel. It
clears every completed lesson and switches the tutorial on. The guided part then returns only for
characters that qualify for it.

The dialog has to learn three things for this: a button row, a toggle that is not a console variable,
and hiding an entry in the login screen (today `dependsOn` only greys it out).

## How it works

### Client

- `GameUI/Tutorial/TutorialLessons.lua` holds the lesson table: id, title and text keys, trigger
  events, condition, target frame, completion. `GameUI/Tutorial/Tutorial.lua` holds the engine: queue,
  rules, display. `Tutorial.xml` holds panel and outline. Loaded near the end of `GameUI.toc`.
- State lives in Lua tables, never on frames (`self.x` does not survive between handler calls).
- `TutorialClient` (C++, `src/mmo_client/systems/`) keeps the state received from the realm, so it
  survives a UI reload, and exposes it to Lua: is the state known, is the tutorial on, is lesson N
  done, complete lesson N, switch on/off, reset. It raises `TUTORIAL_STATE_CHANGED`.
- Changes apply locally at once and are sent to the realm without waiting.
- Until the state is known, nothing is shown. If it never arrives (database error, subsystem off), the
  tutorial stays silent for the session and the options entries are disabled.
- Texts use the key through `GetKeysForBinding`. Each lesson with a key has a second text for "no key
  bound" that names the button or the options instead.
- Texts go into all four locales; deDE uses Ihr/Euch.
- Missing Lua functions are added to the client API and mocked in `ui_test`: distance moved, "in quest
  area", kill progress by quest id, gliding, sitting, in combat, instanced map, spell known by id. The
  quest events additionally pass the quest id.
- Attribute and talent points are checked on entering the world too, not only on level up.
- Panel and outline are direct children of `GameParent`, above windows and below tooltips and the
  cutscene. The outline follows its target and hides with it. Menu bar buttons get a lookup by name.

### Realm server

- New `TutorialModule` (`RealmModule`) with its own `game::Subsystem`, so it can be switched off.
- It loads the account's state when a character enters the world and sends it once per login.
- The state also says whether this character was already rewarded for quest 1. The realm keeps the
  rewarded quests; the client only knows the current quest log.
- State is keyed by account id. Requests are routed by account id so that they stay in order.
- Lesson ids are opaque to the server. It accepts ids below 1024 and ignores others, which bounds the
  rows per account. Completing a lesson twice is harmless.

### Database (realm, additive migration)

- `account_tutorial`: `account_id` (primary key), `enabled`.
- `account_tutorial_lessons`: `account_id`, `lesson_id` (primary key over both).
- No row means: on, nothing completed.
- The migration inserts `enabled = 0` for every account that already has a character of level 5 or
  higher **(call)**: existing players should not get 20 hints about things they know. They can switch
  the tutorial on in the options.
- The schema file and its history table are updated too.

### Protocol

Realm to client: tutorial state (enabled, completed ids, quest 1 rewarded). Client to realm: lesson completed, set
enabled, reset. New opcodes and the new subsystem change the wire, so `game::ProtocolVersion` goes up
by one from whatever `develop` has at that time (50 today), with the entry in
`docs/protocol_versions.md`.

## Found along the way

- **Elves cannot take quest 1.** Elf is an enabled race that starts at the same place as Human, but 54
  of the 105 quests, including quests 1-10, are limited to Humans (`requiredraces = 0x80000000`). An
  Elf would be sent to Haldor and get nothing. Assumption for approval: these quests are opened to
  Elves as the first step of this work, after checking each for a reason to stay Human only.
- **X does nothing.** `SITORSTAND` is bound to X, but its handler in `Bindings.xml` is commented out,
  while loading tip 1 tells players to press X to rest. Lesson 23 needs it, so making X sit and stand
  is part of this work. The server already toggles sitting when the Sit pose emote is repeated, so X can
  use that emote.
- **Dash has no default key.** It is taught by a quest reward. Proposal: bind `F` by default. Players
  who already use F keep their binding; those who bound Dash themselves get F as a second key.

## Testing

- Catch2, realm: state per account, order of completion and reset, id limit, subsystem off, load
  failure. Protocol: packet round trip.
- A tool test checks that lesson ids are unique and that every lesson key exists in all locales.
- `ui_test`: a scenario for the guided flow and one per kind of hint (with target, without target, no
  key bound), with screenshots in English and German.
- E2E: complete lessons, log in with a second character of the account, find them completed; reset;
  switch off. The E2E client must not depend on the tutorial.
- One full run in the real client with a new character, from arrival to handing in quest 1.

## Order of work

1. Quest race masks for Elves.
2. State: migration, module, protocol, client state, tests.
3. Panel, outline and engine, with the screenshot for approval.
4. Guided start, replacing the arrival hint; X to sit.
5. Contextual hints and the Dash key.
6. Options entries, remaining locales, full playthrough.

## Left to the builder

Exact opcode and function names, panel measurements and animation, wording of the hints, how upgrades
are compared in detail, and which existing window functions report "opened".
