# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
German voices of the NPCs that already speak English: townsfolk, trainers, the people of Haven and
the bosses of the Hollow Choir.

A German file has the path of its English twin, so no sound entry changes. The callers in Haven and the
bosses also show their line in the chat: the text here is that chat text (triggers.data, texts_loc), and
``tools/tests/test_npc_voices_de_data.py`` keeps the two the same.

One take per character, model ``eleven_v4`` (Mereth ``eleven_v3``); ``cut_takes.py --recipe npc_voices_de`` cuts the lines.

Brother Oswin speaks with his German voice in English too (``oswin_en``). Sister Mereth keeps her English
voice in German.

Combat barks of human NPCs and the sounds of the Duskling have no words. Their German files are copies
of the English ones, see SHARED_FOLDERS.
"""

from collections import namedtuple

TARGET_DBFS = -4.0
MODEL_ID = "eleven_v4"

Voice = namedtuple("Voice", "voice_id folder prefix locale lead")


def _voice(voice_id, folder, prefix, locale="deDE", lead=""):
    return Voice(voice_id, "Voice/Npc/" + folder + "/", prefix, locale, lead)


VOICES = {
    # Townsmen, guards and villagers without a voice of their own
    "townsman": _voice("2OcnG4mH3jIMtWz3vKus", "HumanMale01", "HumanMale_Npc_"),
    "townswoman": _voice("9sjP3TfMlzEjAa6uXh3A", "HumanFemale01", "HumanFemale_Npc_"),
    "clarissa": _voice("iV1OKYxbmgRtpzJ2q8kx", "ClarissaWhiteshield", "Clarissa_Npc_"),
    "elira": _voice("KzAyD2tTf9r77ytc2bYC", "EliraHawke", "Elira_Npc_"),
    # Haven
    "tobias": _voice("LvlM6UD7pLIgPGDeuuxU", "Haven/TobiasWainwright", "TobiasWainwright_"),
    "hilda": _voice("vPFocGjG5CEBbSByU2UY", "Haven/HildaBrandt", "HildaBrandt_"),
    "corin": _voice("VatflTWtrbEh3nBzvwpy", "Haven/CorinHale", "CorinHale_"),
    "wenna": _voice("jT8mmBPqq9y1EwCWYWKS", "Haven/WennaThistle", "WennaThistle_"),
    "herald": _voice("89gcX1AeMGgcsN8ypHLu", "Haven/HeraldAldousPenn", "HeraldAldousPenn_"),
    "brannoc": _voice("2baru8J0e15nxuG3bzXy", "Haven/OldBrannoc", "OldBrannoc_"),
    "ned": _voice("aHb0rsWUX1Fsr1L8EX7f", "Haven/NedWickham", "NedWickham_"),
    "tipsy": _voice("YgfD7xnpDbkAqDwKKlOz", "Haven/TipsyPatron", "TipsyPatron_"),
    # The Hollow Choir
    "oswin": _voice("DUAKkudcC2PI6KEqJ60K", "BrotherOswin", "BrotherOswin_"),
    "oswin_en": _voice("DUAKkudcC2PI6KEqJ60K", "BrotherOswin", "BrotherOswin_", "enUS"),
    "mereth": _voice("fgDJOgmENIR82PueQrVs", "SisterMereth", "SisterMereth_"),
    "veyr": _voice("UFO0Yv86wqRxAt1DmXUu", "CantorVeyr", "CantorVeyr_"),
}

# voice -> (clip name, direction, text); a direction holds until the next one
LINES = {
    "townsman": [
        ("Hello_01", "friendly, gruff", "Seid gegrüßt."),
        ("Hello_02", "friendly, gruff", "Guten Tag."),
        ("Hello_03", "friendly, gruff", "Was gibt es?"),
        ("Hello_04", "friendly, gruff", "Ja, bitte?"),
        ("Annoyed_01", "annoyed", "Was denn noch?"),
        ("Annoyed_02", "annoyed", "Habt Ihr nichts Besseres zu tun, als mir die Zeit zu stehlen?"),
        ("Annoyed_03", "annoyed", "Redet, oder lasst mich meine Arbeit machen."),
        ("Annoyed_04", "annoyed", "Jetzt reicht es aber!"),
        ("Goodbye_01", "friendly, warm", "Gute Reise."),
        ("Goodbye_02", "friendly, warm", "Lebt wohl, Freund."),
        ("Goodbye_03", "friendly, warm", "Gebt auf Euch acht."),
        ("Goodbye_04", "friendly, warm", "Seid vorsichtig da draußen."),
    ],
    "townswoman": [
        ("Hello_01", "friendly", "Seid gegrüßt."),
        ("Hello_02", "friendly", "Einen guten Tag Euch."),
        ("Hello_03", "friendly", "Ja? Was gibt es?"),
        ("Hello_04", "friendly", "Oh, hallo!"),
        ("Annoyed_01", "annoyed", "Braucht Ihr nun etwas oder nicht?"),
        ("Annoyed_02", "annoyed", "Ich habe zu tun, wisst Ihr."),
        ("Annoyed_03", "annoyed", "Jetzt ist es aber genug."),
        ("Annoyed_04", "annoyed", "Geht bitte weiter."),
        ("Goodbye_01", "friendly, warm", "Gute Reise."),
        ("Goodbye_02", "friendly, warm", "Passt auf Euch auf."),
        ("Goodbye_03", "friendly, warm", "Lebt wohl."),
        ("Goodbye_04", "friendly, warm", "Bleibt auf der Straße."),
    ],
    "clarissa": [
        ("Hello_01", "calm, warm, dignified", "Das Licht leite Euch."),
        ("Hello_02", "calm, warm, dignified", "Ihr sucht die Lehren des Lichts?"),
        ("Hello_03", "calm, warm, dignified", "Friede sei mit Euch."),
        ("Hello_04", "calm, warm, dignified", "Seid willkommen im Glauben."),
        ("Annoyed_01", "strict, losing patience", "Auch Geduld ist eine Tugend, wisst Ihr."),
        ("Annoyed_02", "strict, losing patience", "Das Licht belohnt die Geduldigen. Versucht es einmal."),
        ("Annoyed_03", "strict, losing patience", "Genug. Meine Gebete warten."),
        ("Goodbye_01", "warm, blessing", "Geht mit dem Licht."),
        ("Goodbye_02", "warm, blessing", "Möge das Licht Euch behüten."),
        ("Goodbye_03", "warm, blessing", "Wandelt im Licht."),
    ],
    "elira": [
        ("Hello_01", "low, alert, dry", "Haltet da draußen die Augen offen."),
        ("Hello_02", "low, alert, dry", "Ihr bewegt Euch leise. Gut."),
        ("Hello_03", "low, alert, dry", "Habt Ihr etwas zu berichten?"),
        ("Hello_04", "low, alert, dry", "Ah. Ihr habt es geschafft."),
        ("Annoyed_01", "irritated, hushed", "Ich arbeite. Macht Euch nützlich."),
        ("Annoyed_02", "irritated, hushed", "So verratet Ihr noch unsere Stellung."),
        ("Annoyed_03", "irritated, hushed", "Genug geredet."),
        ("Goodbye_01", "low, serious", "Behaltet den Waldrand im Auge."),
        ("Goodbye_02", "low, serious", "Bleibt im Schatten."),
        ("Goodbye_03", "low, serious", "Gute Jagd."),
    ],
    "tobias": [
        ("1", "market crier, shouting cheerfully", "Taschen, Garn und Reisewasser! Alles, was ein Wanderer zu packen vergisst!"),
        ("2", "market crier, shouting cheerfully", "Frisches Quellwasser, kühl aus dem Brunnen! Zieht nicht durstig los, Freund!"),
        ("3", "market crier, shouting cheerfully", "Ranzen und Beutel, für die Ewigkeit genäht! Mehr tragen, weniger sorgen!"),
    ],
    "hilda": [
        ("1", "blacksmith, shouting proudly across the market", "Stahl aus meiner eigenen Schmiede! Schwerter, die scharf bleiben, Stäbe, die nicht splittern!"),
        ("2", "blacksmith, shouting proudly across the market", "Eine stumpfe Klinge ist die Klinge eines Toten! Kommt, prüft die Balance selbst!"),
        ("3", "blacksmith, shouting proudly across the market", "Stahl aus Haven, Freund! Nichts fürchten die Banditen auf der Königsstraße mehr!"),
    ],
    "corin": [
        ("1", "market crier, loud, gruff", "Kette und Platte, fest vernietet! Geht die Königsstraße mit etwas Eisen am Leib!"),
        ("2", "market crier, loud, gruff", "Schilde und Kettenhemden! Besser jetzt kaufen, als es später zu bereuen!"),
        ("3", "market crier, loud, gruff", "Jeder Ring von Hand verbunden! Feinere Kettenrüstung findet Ihr diesseits des Flusses nicht!"),
    ],
    "wenna": [
        ("1", "market seller, calling out brightly", "Geschmeidiges Leder, leise auf der Fährte! Späher und Jäger, hier entlang!"),
        ("2", "market seller, calling out brightly", "Stiefel, die dicht halten, Handschuhe, die nicht reißen! Lederwaren, frisch aus der Gerberei!"),
        ("3", "market seller, calling out brightly", "Leichte Rüstung für flinke Füße! Probiert eine Weste an, schauen kostet nichts!"),
    ],
    "herald": [
        ("1", "town herald, proclaiming loudly", "Hört, hört! Auf Befehl der Burg haben Reisende auf der Königsstraße nach der Dämmerung auf den beleuchteten Wegen zu bleiben!"),
        ("2", "town herald, proclaiming loudly", "Hört her! Die Wache sucht fähige Hände! Banditen tragen eine rote Armbinde mit einem schwarzen Dorn. Meldet jeden, den Ihr seht!"),
        ("3", "town herald, proclaiming loudly", "Hört, hört! Markttag in Haven! Die Händler im unteren Hof haben frische Waren aus dem ganzen Tal!"),
        ("4", "town herald, proclaiming loudly", "Hört her! Die Toten regen sich in den alten Hügelgräbern! Kaplan Osric Dawnmere bittet um tapfere Seelen im Lager an der Hügelgräberfront!"),
    ],
    "brannoc": [
        ("22", "old night watchman, calling out slowly into the night", "Zehn Uhr, und alles ist wohl!"),
        ("24", "old night watchman, calling out slowly into the night", "Mitternacht, und alles ist wohl in Haven!"),
        ("2", "old night watchman, calling out slowly into the night", "Zwei Uhr, und alles ist wohl!"),
        ("4", "old night watchman, calling out slowly into the night", "Vier Uhr, und alles ist wohl!"),
    ],
    "ned": [
        ("1", "calling out, friendly", "Lampen an, Lampen an! Die Nacht kommt, achtet auf Euren Schritt!"),
        ("2", "muttering contentedly to himself", "Noch eine für die Ecke... so. Es werde Licht, wie die Burg sagt."),
    ],
    "tipsy": [
        ("1", "drunk, slurring, cheerful", "Wirtin! Noch eine Runde... für meinen Freund hier!"),
        ("3", "drunk, slurring, defensive", "Ich bin nicht betrunken... die Straße ist nur... schief."),
    ],
    "oswin": [
        ("Aggro", "deep, menacing, slow", "Wer stört die Totenwache? Die Toten ruhen. Ihr werdet mit ihnen ruhen."),
        ("LastVigil", "commanding, dark", "Erhebt Euch, Brüder. Haltet mit mir die Wache."),
        ("Death", "dying, fading", "Die Kerzen... sie erlöschen..."),
    ],
    "oswin_en": [
        ("Aggro", "deep, menacing, slow", "Who disturbs the vigil? The dead are resting. You will rest with them."),
        ("LastVigil", "commanding, dark", "Rise, brothers. Keep the vigil with me."),
        ("Death", "dying, fading", "The candles... are going out..."),
    ],
    "mereth": [
        ("Aggro", None, "Still. Hört Ihr sie denn nicht weinen?"),
        ("Voices1", None, "Singt mit mir, Schwestern. Singt sie nieder."),
        ("Voices2", None, "Lauter! Die ganze Abtei soll trauern!"),
        ("Death", None, "Stille... endlich..."),
    ],
    "veyr": [
        ("MerethFalls", "cold, theatrical", "Meinem Chor fehlt eine Stimme. So kommt. Nehmt ihren Platz ein."),
        ("Aggro", "cold, theatrical", "Ihr kommt zu spät zur Messe. Der Choral hat längst begonnen."),
        ("ChoirRises", "shouting, ecstatic", "Stimmen! Tragt mich empor!"),
        ("Finale", "shouting, furious, ecstatic", "Die letzte Strophe! Ihr alle, SINGT!"),
        ("Death", "dying, broken", "Der Chor... ist... verstummt..."),
    ],
}

# Lines whose mood turns halfway, as they are given to the model. LINES keeps the text the chat shows.
PERFORMED = {
    "mereth": {
        "Aggro": "[whispers] Still. [sad, menacing] Hört Ihr sie denn nicht... weinen?",
        "Voices1": "[softly] Singt mit mir, Schwestern. [angry, shouting] Singt sie NIEDER!",
        "Voices2": "[shouting] Lauter! [crying, shouting] Die ganze Abtei soll TRAUERN!",
        "Death": "[trembling voice, whispers] Stille... [sighs] endlich...",
    },
}

# Wordless sounds: the German files are copies of the English ones
SHARED_FOLDERS = ["Voice/Npc/Human/Female/Combat", "Voice/Npc/Human/Male/Combat", "Voice/Pet/Duskling"]

# What cut_takes needs to know about wordless takes: there are none here
EFFORT = PAIN = None
SHARED_COMBAT = {}


def path(voice, name):
    """The locale relative path of a clip, as a SoundEntry names it."""
    # The English hellos of the townsman are mp3, and a German file needs the same name.
    suffix = "mp3" if voice.prefix == "HumanMale_Npc_" and name.startswith("Hello") else "wav"
    return f"{voice.folder}{voice.prefix}{name}.{suffix}"


def takes(key):
    performed = PERFORMED.get(key, {})
    return [[(name, direction, performed.get(name, text)) for name, direction, text in LINES[key]]]


def prompt(key, take):
    """The text to generate for one take."""
    parts, last = [], None
    for _, direction, text in take:
        parts.append(text if direction in (None, last) else f"[{direction}] {text}")
        last = direction
    return VOICES[key].lead + " [pause] ".join(parts)


def files():
    """(locale, locale relative path) of every recorded clip."""
    for key, voice in VOICES.items():
        for name, _, _ in LINES[key]:
            yield voice.locale, path(voice, name)


if __name__ == "__main__":
    for voice_key, one_voice in VOICES.items():
        print(f"{voice_key} ({one_voice.voice_id})\n{prompt(voice_key, takes(voice_key)[0])}\n")
