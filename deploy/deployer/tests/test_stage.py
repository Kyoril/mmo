# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

import os
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path
from unittest import mock

from mmo_deployer.patchdir import PatchDir
from mmo_deployer.stage import COMPILER_TIMEOUT_S, GIT_TIMEOUT_S, MACOS_LAUNCHER_ENTRY, StageError, Stager, add_macos_launcher, select_release
from mmo_deployer.state import State

from .fakes import CAN_SYMLINK, MACOS_CLIENT, MACOS_LAUNCHER, FakeGitHub, make_config, make_git_repo, make_launcher_assets, make_overlay, make_release_assets

FAKE_COMPILER = [sys.executable, os.path.join(os.path.dirname(__file__), "fake_update_compiler.py")]
COMMIT = "c" * 40


def _releases(*commits):
	return [{"tag_name": "nightly-{}".format(c[:8]), "target_commitish": c, "created_at": "2026-10-0{}".format(i)} for i, c in enumerate(commits)][::-1]


class SelectRelease(unittest.TestCase):
	def test_newest(self):
		self.assertEqual(select_release(_releases("a", "b"), State())["target_commitish"], "b")

	def test_nothing_published(self):
		self.assertIsNone(select_release([], State()))

	def test_newest_already_live_or_staged(self):
		self.assertIsNone(select_release(_releases("a", "b"), State(live="b")))
		self.assertIsNone(select_release(_releases("a", "b"), State(staged="b")))

	def test_bad_newest_release_does_not_fall_back_to_older(self):
		self.assertIsNone(select_release(_releases("a", "b"), State(live="z", bad=["b"])))


class PatchDirTests(unittest.TestCase):
	def setUp(self):
		self.tmp = tempfile.TemporaryDirectory()
		self.dir = PatchDir(self.tmp.name)
		for sha in ("one", "two", "three", "four"):
			self.dir.release_path(sha).mkdir(parents=True)
			time.sleep(0.01)
		self.dir.tmp_path("five").mkdir()

	def tearDown(self):
		self.tmp.cleanup()

	def test_prune_keeps_newest_and_protected(self):
		removed = self.dir.prune(2, {"one"})
		self.assertEqual(sorted(removed), ["two"])
		self.assertTrue(self.dir.has_release("one"))
		self.assertTrue(self.dir.tmp_path("five").exists())

	def test_flip_missing_release(self):
		with self.assertRaises(FileNotFoundError):
			self.dir.flip_current("nope")

	def test_no_current_link(self):
		self.assertIsNone(self.dir.current_sha())

	@unittest.skipUnless(CAN_SYMLINK, "needs symlink support")
	def test_flip_is_relative_and_replaces(self):
		self.dir.flip_current("one")
		self.dir.flip_current("two")
		self.assertEqual(self.dir.current_sha(), "two")
		self.assertEqual(os.readlink(os.path.join(self.tmp.name, "current")), os.path.join("releases", "two"))
		self.assertFalse(os.path.lexists(os.path.join(self.tmp.name, "current.new")))


class StagerTests(unittest.TestCase):
	def setUp(self):
		self.tmp = tempfile.TemporaryDirectory()
		root = Path(self.tmp.name)
		self.data_commit = make_git_repo(root / "mmo-data", {"Worlds/map.txt": "terrain"})
		self.cfg = make_config(root, data_repo_url=str(root / "mmo-data"))
		self.github = FakeGitHub()
		self.patchdir = PatchDir(self.cfg.patch_root)
		self.stager = Stager(self.cfg, self.github, self.patchdir, FAKE_COMPILER)

	def tearDown(self):
		self.tmp.cleanup()

	def _release(self, **kwargs):
		assets = make_release_assets(kwargs.pop("commit", COMMIT), kwargs.pop("data_commit", self.data_commit), **kwargs)
		return self.github.add_release("nightly-20261007-cccccccc", COMMIT, assets, "2026-10-07T00:50:00Z")

	def _assert_nothing_left(self):
		self.assertFalse(self.patchdir.has_release(COMMIT))
		self.assertFalse(self.patchdir.tmp_path(COMMIT).exists())

	def test_stage_builds_release(self):
		manifest = self.stager.stage(self._release())
		self.assertEqual(manifest["commit"], COMMIT)
		listing = (self.patchdir.release_path(COMMIT) / "list.txt").read_text(encoding="utf-8")
		self.assertIn('"mmo_client.exe"', listing)
		self.assertIn('"source.txt"', listing)
		self.assertFalse(self.patchdir.tmp_path(COMMIT).exists())
		self.assertTrue((self.stager.data_checkout / "Worlds" / "map.txt").is_file())

	def test_nightly_launcher_ships_until_a_launcher_release_exists(self):
		manifest = self.stager.stage(self._release())
		self.assertIsNone(manifest["launcher_version"])
		self.assertEqual((self.stager.patch_source / "Launcher.exe").read_bytes(), b"launcher")

	def test_newest_launcher_release_replaces_the_nightly_build(self):
		self.github.add_release("launcher-v1.0.0", "e" * 40, make_launcher_assets("1.0.0", b"old launcher"), "2026-09-01T00:00:00Z")
		self.github.add_release("launcher-v1.1.0", "f" * 40, make_launcher_assets("1.1.0"), "2026-10-01T00:00:00Z")
		manifest = self.stager.stage(self._release())
		self.assertEqual(manifest["launcher_version"], "1.1.0")
		self.assertEqual((self.stager.patch_source / "Launcher.exe").read_bytes(), b"pinned launcher")
		self.assertTrue(self.patchdir.has_release(COMMIT))

	def test_launcher_checksum_mismatch_fails_staging(self):
		self.github.add_release("launcher-v1.0.0", "f" * 40, make_launcher_assets("1.0.0", sha_override="0" * 64), "2026-10-01T00:00:00Z")
		with self.assertRaises(StageError) as ctx:
			self.stager.stage(self._release())
		self.assertIn("Launcher.exe", str(ctx.exception))
		self._assert_nothing_left()

	def _launcher_release(self, **kwargs):
		self.github.add_release("launcher-v1.1.1", "f" * 40, make_launcher_assets("1.1.1", **kwargs), "2026-10-01T00:00:00Z")

	def test_macos_launcher_is_shipped_to_macs_only(self):
		self._launcher_release(macos=MACOS_LAUNCHER)
		self.stager.stage(self._release(macos=MACOS_CLIENT))
		binary = self.stager.patch_source / "Launcher.app" / "Contents" / "MacOS" / "Launcher"
		self.assertEqual(binary.read_bytes(), b"mac launcher")
		source = (self.stager.patch_source / "source.txt").read_text(encoding="utf-8")
		self.assertEqual(source.count(MACOS_LAUNCHER_ENTRY), 1)
		self.assertIn('condition = "OSX"', MACOS_LAUNCHER_ENTRY)
		self.assertTrue(self.patchdir.has_release(COMMIT))

	def test_launcher_release_without_macos_bundle_leaves_the_manifest_alone(self):
		self._launcher_release()
		self.stager.stage(self._release())
		self.assertFalse((self.stager.patch_source / "Launcher.app").exists())
		self.assertNotIn("Launcher.app", (self.stager.patch_source / "source.txt").read_text(encoding="utf-8"))

	def test_macos_launcher_checksum_mismatch_fails_staging(self):
		self._launcher_release(macos=MACOS_LAUNCHER, macos_sha_override="0" * 64)
		with self.assertRaises(StageError) as ctx:
			self.stager.stage(self._release())
		self.assertIn("launcher-macos.zip", str(ctx.exception))
		self._assert_nothing_left()

	def test_macos_launcher_zip_with_other_entries_is_refused(self):
		self._launcher_release(macos=dict(MACOS_LAUNCHER, **{"mmo_client.exe": b"overwrite"}))
		with self.assertRaises(StageError) as ctx:
			self.stager.stage(self._release())
		self.assertIn("only Launcher.app", str(ctx.exception))
		self._assert_nothing_left()

	def test_list_missing_the_macos_launcher(self):
		self._launcher_release(macos=MACOS_LAUNCHER)
		with mock.patch.dict(os.environ, {"FAKE_COMPILER_OMIT": "Launcher.app"}):
			with self.assertRaises(StageError) as ctx:
				self.stager.stage(self._release())
		self.assertIn("Launcher.app", str(ctx.exception))
		self._assert_nothing_left()

	def test_macos_launcher_entry_fits_the_real_manifest(self):
		real = (Path(__file__).resolve().parents[2] / "patch" / "source.txt").read_text(encoding="utf-8")
		self.assertNotIn(MACOS_LAUNCHER_ENTRY, real)
		changed = add_macos_launcher(real)
		self.assertEqual(changed.replace(MACOS_LAUNCHER_ENTRY, "", 1), real)
		self.assertLess(changed.index(MACOS_LAUNCHER_ENTRY), changed.index('from = "Launcher.exe"'))

	def test_manifest_without_a_root_is_refused(self):
		with self.assertRaises(StageError):
			add_macos_launcher("version = 0\n")

	def test_restage_replaces_existing_release(self):
		self.stager.stage(self._release())
		marker = self.patchdir.release_path(COMMIT) / "stale"
		marker.write_text("x")
		self.stager.stage(self.github.releases[0])
		self.assertFalse(marker.exists())

	def test_checksum_mismatch(self):
		with self.assertRaises(StageError) as ctx:
			self.stager.stage(self._release(sha_override="0" * 64))
		self.assertIn("checksum", str(ctx.exception))
		self._assert_nothing_left()

	def test_manifest_commit_mismatch(self):
		with self.assertRaises(StageError):
			self.stager.stage(self._release(commit="d" * 40))
		self._assert_nothing_left()

	def test_compiler_failure(self):
		with mock.patch.dict(os.environ, {"FAKE_COMPILER_FAIL": "1"}):
			with self.assertRaises(StageError) as ctx:
				self.stager.stage(self._release())
		self.assertIn("simulated compiler failure", str(ctx.exception))
		self._assert_nothing_left()

	def test_list_missing_a_binary(self):
		with mock.patch.dict(os.environ, {"FAKE_COMPILER_OMIT": "Launcher.exe"}):
			with self.assertRaises(StageError) as ctx:
				self.stager.stage(self._release())
		self.assertIn("Launcher.exe", str(ctx.exception))
		self._assert_nothing_left()

	def test_unknown_data_commit_fails_cleanly(self):
		with self.assertRaises(StageError) as ctx:
			self.stager.stage(self._release(data_commit="e" * 40))
		self.assertIn("git", str(ctx.exception))
		self._assert_nothing_left()

	def test_zip_without_source_txt(self):
		with self.assertRaises(StageError):
			self.stager.stage(self._release(source_txt=None))
		self._assert_nothing_left()

	def test_macos_client_is_unpacked_next_to_the_windows_binaries(self):
		self.stager.stage(self._release(macos=MACOS_CLIENT))
		binary = self.stager.patch_source / "mmo_client.app" / "Contents" / "MacOS" / "mmo_client"
		self.assertEqual(binary.read_bytes(), b"mac client")
		listing = (self.patchdir.release_path(COMMIT) / "list.txt").read_text(encoding="utf-8")
		self.assertIn('"mmo_client.app"', listing)

	def test_list_missing_the_macos_client(self):
		with mock.patch.dict(os.environ, {"FAKE_COMPILER_OMIT": "mmo_client.app"}):
			with self.assertRaises(StageError) as ctx:
				self.stager.stage(self._release(macos=MACOS_CLIENT))
		self.assertIn("mmo_client.app", str(ctx.exception))
		self._assert_nothing_left()

	def test_macos_client_checksum_mismatch(self):
		with self.assertRaises(StageError) as ctx:
			self.stager.stage(self._release(macos=MACOS_CLIENT, macos_sha_override="0" * 64))
		self.assertIn("client-macos.zip checksum", str(ctx.exception))
		self._assert_nothing_left()

	def test_macos_zip_with_other_entries_is_refused(self):
		with self.assertRaises(StageError) as ctx:
			self.stager.stage(self._release(macos=dict(MACOS_CLIENT, **{"mmo_client.exe": b"overwrite"})))
		self.assertIn("only mmo_client.app", str(ctx.exception))
		self._assert_nothing_left()

	def test_release_without_macos_client_still_stages(self):
		self.stager.stage(self._release())
		self.assertFalse((self.stager.patch_source / "mmo_client.app").exists())
		self.assertTrue(self.patchdir.has_release(COMMIT))

	def _data_with_overlay_targets(self):
		root = Path(self.tmp.name)
		self.data_commit = make_git_repo(root / "mmo-data-2", {"Models/a.hmat": "repo shaders", "Worlds/x.wobj": "entity"})
		self.cfg = make_config(root, data_repo_url=str(root / "mmo-data-2"))
		self.stager = Stager(self.cfg, self.github, self.patchdir, FAKE_COMPILER)

	def test_overlay_replaces_and_deletes_files(self):
		self._data_with_overlay_targets()
		self.stager.stage(self._release(overlay=make_overlay({"Models/a.hmat": b"cooked shaders"}, delete=["Worlds/x.wobj"])))
		self.assertEqual((self.stager.data_checkout / "Models" / "a.hmat").read_bytes(), b"cooked shaders")
		self.assertFalse((self.stager.data_checkout / "Worlds" / "x.wobj").exists())
		self.assertFalse((self.stager.data_checkout / "overlay.json").exists())

	def test_overlay_path_outside_checkout_is_refused(self):
		with self.assertRaises(StageError) as ctx:
			self.stager.stage(self._release(overlay=make_overlay({}, delete=["../../etc/passwd"])))
		self.assertIn("outside", str(ctx.exception))
		self._assert_nothing_left()

	def test_overlay_entry_outside_checkout_is_refused(self):
		with self.assertRaises(StageError) as ctx:
			self.stager.stage(self._release(overlay=make_overlay({"../escape.txt": b"x"})))
		self.assertIn("outside", str(ctx.exception))
		self._assert_nothing_left()

	def test_overlay_unknown_schema_is_refused(self):
		with self.assertRaises(StageError) as ctx:
			self.stager.stage(self._release(overlay=make_overlay({}, schema=2)))
		self.assertIn("schema", str(ctx.exception))
		self._assert_nothing_left()

	def test_overlay_checksum_mismatch(self):
		with self.assertRaises(StageError) as ctx:
			self.stager.stage(self._release(overlay=make_overlay({}), overlay_sha_override="0" * 64))
		self.assertIn("client-overlay.zip checksum", str(ctx.exception))
		self._assert_nothing_left()

	def test_release_without_overlay_stages(self):
		manifest = self.stager.stage(self._release())
		self.assertEqual(manifest["cook_warnings"], [])
		self.assertTrue(self.patchdir.has_release(COMMIT))

	def test_cook_warnings_reach_the_staged_manifest(self):
		warnings = [{"asset": "Models/b.hmat", "message": "VS3 failed"}]
		manifest = self.stager.stage(self._release(overlay=make_overlay({}, warnings=warnings)))
		self.assertEqual(manifest["cook_warnings"], warnings)

	def _recording_run(self, timeout_on=None):
		calls = []

		def run(command, **kwargs):
			calls.append((command, kwargs))
			if timeout_on and timeout_on in command:
				raise subprocess.TimeoutExpired(command, kwargs.get("timeout"))
			return subprocess.run(command, **kwargs)

		self.stager.run = run
		return calls

	def test_git_runs_without_prompts_and_with_timeouts(self):
		calls = self._recording_run()
		self.stager.stage(self._release())
		git_calls = [(c, k) for c, k in calls if c[0] == "git"]
		self.assertGreaterEqual(len(git_calls), 3)
		for command, kwargs in git_calls:
			self.assertEqual(command[1:5], ["-c", "http.lowSpeedLimit=1000", "-c", "http.lowSpeedTime=300"])
			self.assertEqual(kwargs["env"]["GIT_TERMINAL_PROMPT"], "0")
			self.assertEqual(kwargs["timeout"], GIT_TIMEOUT_S)
		compiler = [(c, k) for c, k in calls if c[0] != "git"]
		self.assertEqual(len(compiler), 1)
		self.assertEqual(compiler[0][1]["timeout"], COMPILER_TIMEOUT_S)

	def test_git_timeout_is_a_stage_error(self):
		self._recording_run(timeout_on="fetch")
		with self.assertRaises(StageError) as ctx:
			self.stager.stage(self._release())
		self.assertIn("git fetch timed out after {} s".format(GIT_TIMEOUT_S), str(ctx.exception))
		self._assert_nothing_left()

	def test_compiler_timeout_is_a_stage_error(self):
		self._recording_run(timeout_on="zlib")
		with self.assertRaises(StageError) as ctx:
			self.stager.stage(self._release())
		self.assertIn("timed out after {} s".format(COMPILER_TIMEOUT_S), str(ctx.exception))
		self._assert_nothing_left()

	def test_ungated_release_is_refused(self):
		import json as json_module
		assets = make_release_assets(COMMIT, self.data_commit)
		release = self.github.add_release("nightly-20261007-cccccccc", COMMIT, assets, "2026-10-07T00:50:00Z")
		# Patch the release.json bytes to have no gate
		manifest = json_module.loads(assets["release.json"].decode("utf-8"))
		manifest["gate"] = None
		self.github.assets[(release["tag_name"], "release.json")] = json_module.dumps(manifest).encode("utf-8")
		with self.assertRaises(StageError) as ctx:
			self.stager.stage(release)
		self.assertIn("gate", str(ctx.exception))
		self._assert_nothing_left()


if __name__ == "__main__":
	unittest.main()
