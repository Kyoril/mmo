# Voices of the player characters: elves and German

Approved by the user on 2026-12-25, voice by voice after two rounds of samples.

## Goal

Elves used the human voices. They get their own, one per gender, for every error line and for the
sounds in combat. Players with the German client hear German lines instead of nothing. The voices
have to sound like a game, not like a documentary.

## Cast

| Character | English | German |
|---|---|---|
| Human man | Liam (unchanged) | Wayne |
| Human woman | Laura (unchanged) | Raya, directed older and lower |
| Elf man | Henry | Henry, directed low |
| Elf woman | Elariel | Elariel, directed low and calm |

## Approach

- **Same file name in every language (chosen).** The client mounts the folder of the active locale, so a
  German file at the path of its English twin is found without a change to code or data.
- Sound entries per language would need a second set of ids and code to choose between them.

The elves have a wording of their own ("Patience. Not yet.") and new sound entries (653 to 680), to which
race 3 and the models 101 and 102 point. Humans keep their entries.

Recording, casting notes and texts: `tools/sfx_gen/recipes/player_voices.py`. Cutting:
`tools/sfx_gen/cut_takes.py`. Game data: `tools/sfx_gen/recipes/author_player_voices.py`.
`tools/tests/test_player_voices_data.py` fails when a line is missing in one of the two languages.

## Not part of this

French and Russian lines, and German greetings of the villagers.
