# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Cut the long takes of a line table into one game-ready file per line.

    python tools/sfx_gen/cut_takes.py [--recipe npc_voices_de] <status.json> [<status.json> ...]

The table is :mod:`recipes.player_voices` unless ``--recipe`` names another one with the same functions.
``--voice <key>=<voice id> --out <folder>`` cuts the take of a candidate for a role without touching the
files of the game.

``status.json`` is what ``creative_get_flow_run_status`` answered for the runs. A take is recognised
by its voice and its text, so the order of the runs does not matter; a later take replaces an earlier
one. The word times in the answer say where a line lies, the quietest moment between two lines is
where they are cut.

Wordless takes need another way: the model also utters the direction ("[hurt, sucking in air]") as a
sound of its own, and the word times are off. There the audible sound nearest to the word is taken.
"""

import argparse
import importlib
import json
import re
import subprocess
import sys
import tempfile
import urllib.request
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parent / "recipes"))
import player_voices as recipe  # noqa: E402
import postprocess  # noqa: E402

LOCALES = ROOT / "data/client/Locales"
RATE = postprocess.RATE


def spoken_words(words):
    """The timed words without the directions in square brackets."""
    inside = False
    for word in words:
        text = word["text"]
        inside = inside or text.startswith("[")
        if not inside:
            yield word
        if text.endswith("]"):
            inside = False


def line_spans(take, words):
    """(start, end) in seconds of every line of the take."""
    words = list(spoken_words(words))
    spans, position = [], 0
    for name, _, text in take:
        expected = re.sub(r"\[[^\]]*\]", " ", text).split()
        part = words[position:position + len(expected)]
        if [word["text"] for word in part] != expected:
            raise ValueError(f"{name}: expected {expected}, the take says {[word['text'] for word in part]}")
        spans.append((part[0]["start"], part[-1]["end"]))
        position += len(expected)
    if position != len(words):
        raise ValueError("the take has more words than the recipe")
    return spans


def quietest(samples, begin, end, window=0.03):
    """The sample index of the quietest moment between two times."""
    size = int(window * RATE)
    first, last = int(begin * RATE), min(int(end * RATE), len(samples))
    starts = range(first, max(first + 1, last - size), size // 3)
    best = min(starts, key=lambda i: float(np.sum(samples[i:i + size] ** 2)))
    return best + size // 2


def cut(samples, spans):
    """The samples of every line, from one cut to the next."""
    middles = [(a[0] + a[1]) / 2 for a in spans]
    cuts = [0]
    for index in range(len(spans) - 1):
        # The times are only accurate to about a tenth of a second.
        begin = max(middles[index], spans[index][1] - 0.1)
        end = min(middles[index + 1], spans[index + 1][0] + 0.1)
        cuts.append(quietest(samples, begin, max(end, begin + 0.05)))
    cuts.append(len(samples))
    return [samples[a:b] for a, b in zip(cuts, cuts[1:])]


def audible_sounds(samples, threshold_db=-34.0, gap=0.12, shortest=0.05):
    """(start, end) in seconds of every sound that silence separates from the next one."""
    hop = RATE // 100
    smooth = np.sqrt(np.convolve(samples ** 2, np.ones(2 * hop) / (2 * hop), "same")[::hop])
    loud = np.flatnonzero(smooth > np.max(np.abs(samples)) * 10 ** (threshold_db / 20))
    groups = np.split(loud, np.flatnonzero(np.diff(loud) > gap * 100) + 1)
    return [(g[0] / 100, (g[-1] + 1) / 100) for g in groups if len(g) and len(g) / 100 >= shortest]


def cut_wordless(samples, spans):
    """The samples of the sound nearest to every word, each sound used once and in order."""
    sounds, parts = audible_sounds(samples), []
    for start, _ in spans:
        if not sounds:
            raise ValueError("the take has fewer sounds than words")
        index = min(range(len(sounds)), key=lambda i: abs(sounds[i][0] - start))
        begin, end = sounds[index]
        limit = sounds[index + 1][0] if index + 1 < len(sounds) else len(samples) / RATE
        parts.append(samples[int(max(0.0, begin - 0.03) * RATE):int(min(limit - 0.03, end + 0.15) * RATE)])
        sounds = sounds[index + 1:]
    return parts


def find_take(voice_id, text):
    plain = re.sub(r"\s+", " ", text).strip()
    for key, voice in recipe.VOICES.items():
        for take in recipe.takes(key):
            if voice.voice_id == voice_id and recipe.prompt(key, take) == plain:
                yield key, take


def write(key, name, samples):
    voice = recipe.VOICES[key]
    out = LOCALES / f"Locale_{voice.locale}" / recipe.path(voice, name)
    out.parent.mkdir(parents=True, exist_ok=True)
    if out.suffix == ".mp3":
        with tempfile.TemporaryDirectory() as folder:
            wav = Path(folder) / "line.wav"
            postprocess.write_wav(str(wav), samples)
            subprocess.run([postprocess._ffmpeg(), "-v", "error", "-y", "-i", str(wav), "-b:a", "192k", str(out)], check=True)
    else:
        postprocess.write_wav(str(out), samples)
    return out


def process_take(media):
    """Download one take and write its lines. Returns what was written, for the log."""
    found = next(find_take(media["voice"]["voice_id"], media["prompt"]), None)
    if not found:
        return []
    key, take = found
    with tempfile.TemporaryDirectory() as folder:
        raw = Path(folder) / "take.mp3"
        with urllib.request.urlopen(media["url"]) as response:
            raw.write_bytes(response.read())
        samples = postprocess.decode_to_mono(str(raw))
    wordless = take in (recipe.EFFORT, recipe.PAIN)
    targets = [key] + [other for other, source in recipe.SHARED_COMBAT.items() if wordless and source == key]
    spans, log = line_spans(take, media["words"]), []
    parts = (cut_wordless if wordless else cut)(samples, spans)
    for (name, _, text), part in zip(take, parts):
        line = postprocess.process(part, RATE, target_dbfs=recipe.TARGET_DBFS)
        if len(line) < 0.1 * RATE:
            raise ValueError(f"{key} {name}: nothing to hear")
        for target in targets:
            write(target, name, line)
        log.append(f"{key:16} {name:16} {len(line) / RATE:5.2f} s  {text}")
    return log


def main():
    global recipe, LOCALES
    parser = argparse.ArgumentParser(description="Cut long takes into one file per line.")
    parser.add_argument("status", nargs="+")
    parser.add_argument("--recipe", default="player_voices")
    parser.add_argument("--voice", action="append", default=[], metavar="KEY=VOICE_ID")
    parser.add_argument("--out", type=Path, default=LOCALES)
    args = parser.parse_args()
    if args.voice and args.out == LOCALES:
        parser.error("--voice needs --out")
    recipe, LOCALES = importlib.import_module(args.recipe), args.out
    for pair in args.voice:
        key, voice_id = pair.split("=")
        recipe.VOICES[key] = recipe.VOICES[key]._replace(voice_id=voice_id)
    takes = [media for path in args.status for media in json.loads(Path(path).read_text(encoding="utf-8"))["media"]]
    with ThreadPoolExecutor(8) as pool:
        for log in pool.map(process_take, takes):
            if log:
                print("\n".join(log))


if __name__ == "__main__":
    main()
