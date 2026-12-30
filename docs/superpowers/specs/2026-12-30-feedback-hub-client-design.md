# Feedback hub, part 1: the client window

Status: approved 2026-12-30, implemented on feature/feedback-hub

## Intent

The in-game bug reporter only asks what is broken. Players should instead feel invited to say what
they wish for, and still be able to report problems in the same place. A wish must be recorded as a
wish from the start, so that nobody has to guess it from the text later.

This is part 1 of 3:

1. **This document:** the window, its texts, and the kind of an entry carried into the database.
2. Bug loop and web UI become the feedback hub: new names, wishes on equal terms with bugs.
3. The loop works on several entries in parallel and posts screenshots for the maintainer's decision.

## Goals

- The window opens on "idea or wish"; "problem" is one click away.
- Every text the player sees speaks of feedback, not only of bugs, in all four languages.
- Each entry stores its kind: `wish` or `problem`.
- A wish is not closed as "not a bug", fixed as a defect, or flagged as abuse merely for asking.

## Not in this part

- Renaming the loop, the web UI, `/api/bugs`, the `BUG_REPORT` subsystem, opcodes, classes or files.
- Implementing wishes automatically; today's "Implement as feature" decision stays as it is.
- Screenshots, voting, a list of the player's own entries, replies to players.

What would make it a failure: a promise to players that their wish will be built, or more effort than
today to report a problem while playing.

## Approaches

- **One window with a switch (chosen by the user).** Fast, builds on the existing window. Someone who
  types at once may file a problem as a wish; triage may correct that.
- A page with two large cards, then the form. More inviting and unambiguous, but one more click for
  every entry, also with F6 in the middle of play.
- Two menu buttons. Unambiguous, but needs more room in the menu bar and a second key, and does not
  feel like one hub.

## The window

```
+ Feedback: Wolf Pelt Cloak ------------- X +
| [ Idea or wish ]  [ Problem ]             |
| (icon) What would you wish for with       |
|        this item?                         |
| +---------------------------------------+ |
| |                                       | |
| +---------------------------------------+ |
|                                  0 / 1000 |
|              [ Submit ]                   |
+-------------------------------------------+
```

- The switch is two tab buttons in the current theme's style. Exactly one is active.
- Each opening starts on "idea or wish", whatever was chosen last time.
- Switching changes the prompt only. Typed text, the subject and the input focus stay.
- While an entry is being sent the switch is locked.
- Each kind has its own prompt per subject (generic, item, spell, creature, quest, aura, object).
- The thank-you line in the chat depends on the kind. For wishes: thanks for the idea, every entry is
  read. No promise to build it.
- F6, the menu button and the quest log button stay. Tooltip hint: "Press F6 to give feedback". The
  quest log button reads "Feedback". The menu tooltip invites wishes first, then explains problems,
  and still says what is collected automatically.
- The beetle icons (window and menu bar) become a sealed letter; the file names stay.
- The key binding keeps its internal name `BUGREPORT`, so changed key bindings survive.
- German addresses the player as Ihr/Euch.

## The kind on its way to the database

| Step | Change |
|---|---|
| `game/bug_report.h` | `bug_report_kind`: `Problem = 0`, `Wish = 1`; field `kind` in `BugReportPayload` |
| Lua | `SubmitBugReport(kind, subjectType, ...)`; an unknown kind is refused |
| Realm | forwards the payload as today; rate limit is shared by both kinds |
| World | refuses an unknown kind as `Invalid`; writes `"kind": "wish"` or `"problem"` |
| API | stores `kind`; a missing kind means `problem`, so old entries and old servers keep working |
| Triage | sees the kind, see below |

The payload changes on both links, so `game::ProtocolVersion` goes to 61 and `auth::ProtocolVersion`
to 25, with the fingerprint and `docs/protocol_versions.md` updated. If develop has moved on by then,
the next free numbers are used.

The document's `schemaVersion` stays 1: the field is optional. An API without this change ignores it,
so the order of deployment is free, but wishes sent before the API is updated are stored without a kind.

### Triage in the meantime

New wishes arrive before part 2 is built, so the triage gets the smallest useful change:

- The metadata names the kind; the prompt explains it as the player's own choice, a strong hint and
  not proof.
- A wish normally becomes `design_request`, which parks it for the maintainer.
- A wish that clearly describes a defect may still be classified as one.
- Asking for something in the game, even something generous, is not abuse by itself. Attempts to
  weaken checks, to get items for one's own account or to steer the AI still are.

## Tests

- Unit: the payload keeps its kind through write and read; the document contains the right kind; the
  world refuses an unknown one.
- API: stores `wish`, defaults to `problem`, refuses other values.
- Loop: the triage input contains the kind, with and without the field in the entry.
- E2E: the existing `bug_report.lua` gets the new argument and one more assert. No new scenario.
- Look: `ui_test` scenarios for both kinds, generic and with a subject, in English and German.
- `python tools/localization/name_check.py` stays clean.

## Rollout

The API lives in its own repository (`mmo-error-report`) and is published by the maintainer. Best order:
API first, then develop, then a restart of the loop so that it picks up the new triage prompt.

## Left to the builder

Exact wording within the rules above, the size and position of the switch, and the names of new
localization keys. Existing `BUGREPORT_*` keys are kept where only the text changes.
