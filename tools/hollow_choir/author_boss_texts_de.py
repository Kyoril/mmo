# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
German chat texts for the yells and announcements of the first three Hollow Choir bosses.

The yells are what the German voices say (tools/sfx_gen/recipes/npc_voices_de.py), so text and voice stay
the same.

    python tools/hollow_choir/author_boss_texts_de.py            # says what would change
    python tools/hollow_choir/author_boss_texts_de.py --apply    # writes triggers.data

Running it again changes nothing.
"""

import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / "tools/attributes"), str(ROOT / "tools/sfx_gen/recipes")]
import data_io  # noqa: E402
import npc_voices_de as recipe  # noqa: E402

DEDE = 1
YELL, ANNOUNCE = 2, 32
BOSS_VOICES = ("oswin", "mereth", "veyr")

ANNOUNCEMENTS = {
    "Brother Oswin calls the dead from their biers!": "Bruder Oswin ruft die Toten von ihren Bahren!",
    "The seal to the nave breaks.": "Das Siegel zum Kirchenschiff zerbricht.",
    "Sister Mereth calls the mourning voices!": "Schwester Mereth ruft die trauernden Stimmen!",
    "The Mourning Voice falls silent. The way to the apse lies open.":
        "Die Trauernde Stimme verstummt. Der Weg zur Apsis ist frei.",
    "The Hollow Choir rises!": "Der Hohle Chor erhebt sich!",
    "Cantor Veyr begins the final verse!": "Kantor Veyr stimmt die letzte Strophe an!",
    "Cantor Veyr is silenced. The Hollow Choir falls quiet.": "Kantor Veyr ist verstummt. Der Hohle Chor schweigt.",
}


def author(triggers, sounds):
    files = {entry.id: list(entry.files) for entry in sounds.entry}
    spoken = {recipe.path(recipe.VOICES[key], name): text for key in BOSS_VOICES for name, _, text in recipe.LINES[key]}
    for trigger in triggers.entry:
        for action in trigger.actions:
            german = None
            if action.action == YELL and action.data:
                german = next((spoken[name] for name in files.get(action.data[0], []) if name in spoken), None)
            elif action.action == ANNOUNCE and action.texts:
                german = ANNOUNCEMENTS.get(action.texts[0])
            if german is None:
                continue
            entry = next((text for text in action.texts_loc if text.locale == DEDE), None)
            if entry is None:
                entry = action.texts_loc.add(locale=DEDE)
            entry.value = german


def main():
    tables = {name: table for name, table in data_io.read_all() if name in ("triggers", "sounds")}
    before = tables["triggers"].SerializeToString(deterministic=True)
    author(tables["triggers"], tables["sounds"])
    data = tables["triggers"].SerializeToString(deterministic=True)
    print("Nothing to change." if data == before else "triggers: changed")
    if data != before and "--apply" in sys.argv:
        (data_io.EDITOR / "triggers.data").write_bytes(data)


if __name__ == "__main__":
    main()
