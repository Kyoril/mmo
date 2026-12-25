# Language of the client and the launcher

**Why:** Someone who downloads the game should see it in their own language from the first screen on.
Before this, every new installation started in English and the launcher knew nothing else.

## What it does

- **One place for the choice:** `set locale <code>` in `Config/Config.cfg`, the file the client
  already uses. The launcher reads and writes the same line (`src/launcher/game_language.*`).
- **Client:** the default of the `locale` cvar is the display language of the operating system
  (`GetSystemLocale`, `src/shared/base/system_locale.*`), English if the game is not translated to it.
  A saved choice always wins, so existing players keep their language.
- **First start of the launcher:** no saved choice means the launcher asks, with the system language
  selected. Updates run in the background; Play and the tabs wait for the answer. Closing the launcher
  without answering asks again next time.
- **Later:** the settings page of the launcher changes the launcher at once and the game at its next
  start. A game that was still running during the change overwrites the file when it saves its own
  settings, so the launcher stores the choice again right before it starts the game.
- **Launcher texts:** compiled into `src/launcher/launcher_strings.cpp` for enUS, deDE, frFR and ruRU,
  because the launcher runs before any game data exists. A status is kept as text id plus arguments
  (`LocalizedText`), so it follows a language change.
- **Font:** the two launcher fonts have no Cyrillic letters. `font_cyrillic.ttf` (the font of the
  Russian game client) fills in for characters they lack.
- **News:** `launcher.json` takes optional `translations`, see
  [the publishing guide](../../launcher_content/README.md). The nightly patch notes stay English.

## Approaches considered

| Approach | Why (not) |
|---|---|
| Shared line in `Config.cfg` | **Chosen.** Launcher and options of the game cannot disagree, and it works without the launcher. |
| Own setting in `launcher.ini` | A second truth: a change in the game's options would be undone or ignored. |
| Start parameter for the client | Same problem, and the client started directly would not know the language. |

Russian is chosen automatically on Russian systems although about a third of the interface is still
English there; decided by the user on 2026-12-25.

## Adding a language

Add it to `LocaleIndex`, `LocaleFromLanguageTag`, `GameLanguages`, the columns in
`launcher_strings.cpp`, `GetLanguageName` and the list in `OptionsFrame.lua`. The two rows of language
buttons in the launcher have room for four.
