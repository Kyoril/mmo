#!/usr/bin/env python3
# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Guards the sound files the game data names: every file is there, and long recordings are not shipped as WAV.

A missing file is silent in the game: the client logs one line and plays nothing. A long loop as WAV costs
5 to 10 MB of download each, and as much memory while it plays, because an archive unpacks the whole file.
See "Sound files" in docs/threading.md.

Skips rather than fails when protoc or the data submodules are unavailable.

	python -m unittest tools.tests.test_sound_files -v
"""

import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parent))
import world_fixtures  # noqa: F401,E402
from test_data_file_case import CLIENT, PREFIXES, strings  # noqa: E402

SOUND_ENDINGS = (".wav", ".ogg", ".mp3")
# About 12 seconds of 44.1 kHz stereo. Short sounds stay WAV, they start at once and need no decoding.
MAX_WAV_BYTES = 2_000_000


def missing(names, exists):
	"""The sound files among the names that exist neither as named nor in the folder of a language."""
	paths = {name.replace("\\", "/") for name in names if name.lower().endswith(SOUND_ENDINGS)}
	return sorted(path for path in paths if not any(exists(prefix + path) for prefix in PREFIXES))


class MissingTest(unittest.TestCase):
	def test_only_sound_files_that_exist_nowhere_are_reported(self):
		files = {"Sound/Hit.wav", "Locales/Locale_deDE/Voice/Hello.wav"}
		names = ["Sound/Hit.wav", "Sound\\Hit.wav", "Voice/Hello.wav", "Sound/River.wav", "Models/Tree.hmsh"]
		self.assertEqual(missing(names, files.__contains__), ["Sound/River.wav"])


@unittest.skipUnless((CLIENT / "Sound").is_dir(), "data submodules not checked out")
class SoundFilesTest(unittest.TestCase):
	def test_every_sound_the_game_data_names_exists(self):
		sys.path.insert(0, str(ROOT / "tools" / "attributes"))
		try:
			import data_io
			tables = dict(data_io.read_all())
		except (ImportError, FileNotFoundError, OSError, SystemExit) as exc:
			self.skipTest(f"data or protoc unavailable: {exc}")
		finally:
			sys.path.pop(0)
		names = {name for table in tables.values() for name in strings(table)}
		self.assertGreater(sum(name.lower().endswith(SOUND_ENDINGS) for name in names), 100, "the sounds of the game data were not found")
		self.assertEqual(missing(names, lambda path: (CLIENT / path).is_file()), [])

	def test_long_recordings_are_not_wav(self):
		big = [path.relative_to(CLIENT).as_posix() for path in (CLIENT / "Sound").rglob("*")
			if path.suffix.lower() == ".wav" and path.stat().st_size > MAX_WAV_BYTES]
		self.assertEqual(sorted(big), [], "convert them to OGG Vorbis, see 'Sound files' in docs/threading.md")


if __name__ == "__main__":
	unittest.main()
