# Emote window: categories, search, translated names, tutorial hints

Approved by the user on 2026-12-31. Follows the own icons for every emote (feedback ticket 6b355094) on the same branch.

## Why

Players should find an emote quickly, also when there are many more of them, and new players should learn that
emotes exist and that they fit on the action bar like spells.

## What the player gets

- One scrolling list instead of pages, two emotes per row, below a header per category: Gestures, Poses, Moods.
  A click on a header folds the category in or out. The state lasts until logout.
- A search field above the list. It finds parts of a name, and beginnings of chat commands, keywords and category
  names; several words must all match. While searching, categories with hits are unfolded and the others are hidden.
- Emote names and keywords in the language of the client (window, tooltips, action bar, quest rewards, chat link).
- Two hints of the tutorial: from level 3 on, what an emote is, pointing at the menu bar button; and when the
  window opens, that emotes can be dragged onto the action bar like spells.

## Decisions

- **The category follows from `emotetype`** (one shot = gesture, pose / pose variant / cycle pose = pose, mood =
  mood). A field of its own was the alternative: freer, but one more thing to fill in, for eleven emotes.
- **Names and keywords are data** (`name_loc`, `keywords`, `keywords_loc` of `EmoteEntry`), edited in the emote
  editor and carried by its translation export. The client strings file was the alternative; it would split an
  emote over two places.
- frame_ui cannot clip, so the list scrolls by whole rows. Rules for rows, search and scrolling are in
  `EmoteCatalog.lua`, which touches no frame and is tested without a UI.
- The search field comes from the Wayfinder theme like that of the spell book.

Not part of this: own categories per emote, favourites, translated chat commands and chat lines.

## Plan

1. `emotes.proto` (server and client): `keywords = 16`, `name_loc = 203`, `keywords_loc = 204`. Editor field, translation
   export and import. One function builds the emote table for Lua (`emote_lua.h`): `id, name, command, icon, type, keywords`.
2. Data: names and keywords in enUS, deDE, frFR, ruRU. `test_emote_icons.py` becomes `test_emotes_data.py` and also
   checks that every usable emote has a name and keywords in every language.
3. `EmoteCatalog.lua` with `test_emote_catalog.cpp`: grouping, folding, search (parts of names, several words, `/wave`,
   case of non-ASCII letters), scroll range, position of an emote.
4. `EmoteList.xml/.lua` and the Wayfinder layout use it; following a chat link clears the search and unfolds the category.
5. Lessons 34 and 35, texts in all locales, cases in `test_tutorial_lessons.cpp`.
6. `ui_test` scenario `emotes`, then the fast gate.
