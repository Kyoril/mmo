# Tutorial

New players get short hints instead of a manual: a guided start through the first quest, and after that
one hint whenever something comes up for the first time (first death, first vendor, first talent point ...).
Background and design decisions: [the tutorial design](superpowers/specs/2026-12-22-tutorial-design.md).

## How it behaves

- **Guided start** (lesson 1): walk, talk to Farmer Haldor, find the marked area, fight, loot, return.
  It runs for characters below level 3 on an account that has not completed it, and ends when quest 1
  ("The Boar Problem") is handed in. "Skip" switches the whole tutorial off.
- **Contextual hints** (lessons 20 and up): one at a time, at least 20 seconds apart, not in combat, and
  never while a cutscene, a title card, the chat input, the options, the game menu or the world map has the
  player's attention. Lessons about something the player just opened or needs right now ignore the gap.
  A hint ends with "Got it", when the player does what it is about, or after 30 seconds on screen.
- **Bags and realm bags** (lessons 34 and 35) are explained while the inventory is open, realm bags after
  bags have been read about. Closing the window hides such a hint without completing it
  (`onlyWhileWanted`); it comes back with the window.
- **Progress belongs to the account.** A second character does not see what the first one has learned.
- **Options > Interface > Tutorial** switches the hints off and on and resets the progress. Both are
  greyed out while the realm has not sent the state, and absent on the login screen.

The guided start stores no step. Its step follows from the quest log, so a relog or `/reload` continues
where the character really is.

## Where things are

| Part | File |
|---|---|
| What is taught: texts, conditions, order | `data/client/Interface/GameUI/Tutorial/TutorialLessons.lua` |
| When a hint is shown (no frame access) | `.../Tutorial/TutorialEngine.lua` |
| Panel, outline, events, windows that are watched | `.../Tutorial/Tutorial.lua`, `Tutorial.xml` |
| Client state and Lua functions | `src/mmo_client/systems/tutorial_client.*`, [Lua API](lua_api.md#tutorial-functions) |
| Storage | `src/realm_server/modules/tutorial_module.*`, tables `account_tutorial`, `account_tutorial_lessons` |

The realm validates only that a lesson id is sensible; what an id means is up to the UI. While it could not
load an account's progress it sends no state, and the client shows no hints at all. `subsystem TUTORIAL off`
switches the feature off at runtime.

## Adding a hint

1. Add an entry to `TutorialLessons`. The fields are described above the table. **Never reuse or renumber
   an id**: it is what the accounts have stored. The position in the table is the priority.
2. Keep `condition` cheap and free of side effects; it is asked several times a second. If the reason is an
   event, take a note in `onEvent` and look at the note in `condition`.
3. If the condition asks for a window, add the window to `WATCHED_WINDOWS` in `Tutorial.lua`. An event that
   is not listed there does not reach the engine either.
4. `target` is the name of a frame, or the tooltip key of a menu bar button.
5. Add `TUTORIAL_<NAME>_TITLE` and `TUTORIAL_<NAME>_TEXT` to all four locales. With a `binding`, the text
   has one `%s` for the key and there is a second text, `TUTORIAL_<NAME>_TEXT_NOKEY`, for when no key is
   bound. At most two sentences, no dashes, no colour codes (coloured text does not wrap).
6. Add a test to `src/tests/client_ui_tests/test_tutorial_lessons.cpp`.

A new class needs `TUTORIAL_CLASS_<id>_TITLE` and `_TEXT`, and a higher `TUTORIAL_CLASS_COUNT`.

## Checking it

- `client_ui_tests "[tutorial]"` runs lessons and engine without a UI.
- `python tools/tests/test_tutorial_texts.py` checks the texts of all locales against the lessons, and
  `test_default_bindings.py` that every action a hint names is bound and does something.
- `ui_test` scenarios `tutorial_*` show the panel, the outline and the options.
- E2E scenario `tutorial_progress` covers storage: complete, switch off, reset, each across a login.
