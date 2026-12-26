#!/usr/bin/env python3
# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Tests for the fast gate's selection by changed files (tools/gate/select_steps.py). A wrong
"skip" lets a change merge untested, so the cases that must run everything are pinned down."""

import os
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.normpath(os.path.join(os.path.dirname(__file__), "..", "gate")))

import select_steps  # noqa: E402


class SelectTests(unittest.TestCase):
	def setUp(self):
		folder = tempfile.TemporaryDirectory()
		self.addCleanup(folder.cleanup)
		self.tests = os.path.join(folder.name, "tests")
		self.tools = folder.name
		os.makedirs(self.tests)
		# The bugs area reads src/, the world area does not.
		for area, text in (("bugs", 'SUITES = os.path.join(ROOT, "src", "tests")\n'), ("world", "import json\n")):
			os.makedirs(os.path.join(self.tools, area))
			with open(os.path.join(self.tools, area, "tool.py"), "w", encoding="utf-8") as handle:
				handle.write(text)
		self.write("test_bug_loop_x.py", 'sys.path.insert(0, os.path.join(ROOT, "tools", "bugs"))\n')
		self.write("test_world_y.py", "import world_fixtures as fx\n")
		self.write("world_fixtures.py", 'sys.path.insert(0, str(REPO / "tools" / "world"))\n')
		self.write("test_checker.py", "import protocol_version_check\n")
		self.write("test_other.py", "import json\n")

	def write(self, name, text):
		with open(os.path.join(self.tests, name), "w", encoding="utf-8") as handle:
			handle.write(text)

	def select(self, *files):
		return select_steps.select(list(files), self.tests, self.tools)

	def test_a_source_change_builds_and_runs_the_tests_of_tools_that_read_sources(self):
		self.write("test_reads_sources.py", 'HEADER = os.path.join(ROOT, "src", "shared", "x.h")\n')
		result = self.select("src/shared/game/spell.cpp")
		self.assertTrue(result["cpp"])
		self.assertEqual(result["tool_tests"], ["test_bug_loop_x", "test_reads_sources"])

	def test_a_source_change_does_not_hide_a_build_file(self):
		result = self.select("src/shared/game/spell.cpp", "deps/catch/catch_main.cpp")
		self.assertEqual((result["cpp"], result["tool_tests"], result["deployer"]), (True, "all", True))

	def test_a_scenario_needs_no_cpp_build(self):
		self.write("test_harness.py", 'RUN = os.path.join(ROOT, "tools", "e2e", "e2e_run.ps1")\n')
		result = self.select("e2e/scenarios/a.lua")
		self.assertEqual((result["cpp"], result["tool_tests"]), (False, ["test_harness"]))

	def test_build_files_and_unknown_files_run_every_step(self):
		for path in ("CMakeLists.txt", "cmake/mmo_macros.cmake", "deps/json", ".github/workflows/ccpp.yml",
				"bruno/x.bru"):
			result = self.select("tools/bugs/bugloop/loop.py", path)
			self.assertTrue(result["cpp"], path)
			self.assertEqual(result["tool_tests"], "all", path)
			self.assertTrue(result["deployer"], path)

	def test_git_trouble_runs_every_step(self):
		result = select_steps.select(None, self.tests)
		self.assertEqual((result["cpp"], result["tool_tests"], result["deployer"]), (True, "all", True))

	def test_documentation_alone_runs_nothing_more(self):
		result = self.select("docs/bug-loop.md", "README.md", "src/shared/game/README.md")
		self.assertEqual((result["cpp"], result["tool_tests"], result["deployer"]), (False, "none", False))

	def test_a_tool_area_runs_its_tests(self):
		self.assertEqual(self.select("tools/bugs/bugloop/loop.py")["tool_tests"], ["test_bug_loop_x"])
		self.assertFalse(self.select("tools/bugs/bugloop/loop.py")["cpp"])

	def test_a_helper_counts_for_its_importers(self):
		self.assertEqual(self.select("tools/world/worldkit/query.py")["tool_tests"], ["test_world_y"])
		self.assertEqual(self.select("tools/tests/world_fixtures.py")["tool_tests"], ["test_world_y"])

	def test_a_top_level_script_counts_for_its_importers(self):
		self.assertEqual(self.select("tools/protocol_version_check.py")["tool_tests"], ["test_checker"])

	def test_a_changed_test_runs_itself(self):
		self.assertEqual(self.select("tools/tests/test_other.py")["tool_tests"], ["test_other"])

	def test_data_and_the_gate_run_every_tool_test(self):
		for path in ("data/client", "data/editor", "tools/gate/verify.ps1"):
			result = self.select(path)
			self.assertEqual(result["tool_tests"], "all", path)
			self.assertFalse(result["cpp"], path)

	def test_deploy_runs_the_deployer_tests(self):
		result = self.select("deploy/deployer/mmo_deployer/app.py")
		self.assertEqual((result["cpp"], result["tool_tests"], result["deployer"]), (False, "none", True))

	def test_the_texture_limits_run_their_data_test(self):
		self.write("test_texture_limits.py", "")
		result = self.select("deploy/patch/texture_limits.txt")
		self.assertEqual((result["cpp"], result["tool_tests"], result["deployer"]), (False, ["test_texture_limits"], True))


class DefaultBaseTests(unittest.TestCase):
	def setUp(self):
		folder = tempfile.TemporaryDirectory()
		self.addCleanup(folder.cleanup)
		self.repo = folder.name
		self.git("init", "-q", "-b", "develop")
		self.commit("first")

	def git(self, *args):
		subprocess.run(["git", "-c", "user.name=t", "-c", "user.email=t@t", *args], cwd=self.repo, check=True, capture_output=True)

	def commit(self, message):
		self.git("commit", "-q", "--allow-empty", "-m", message)

	def test_a_branch_is_compared_with_the_local_develop(self):
		self.git("switch", "-q", "-c", "feature/x")
		self.commit("second")
		self.assertEqual(select_steps.default_base(self.repo), "develop")

	def test_develop_itself_is_compared_with_the_pushed_one(self):
		self.assertEqual(select_steps.default_base(self.repo), "origin/develop")

	def test_without_a_local_develop_the_pushed_one_counts(self):
		self.git("branch", "-q", "-m", "main")
		self.assertEqual(select_steps.default_base(self.repo), "origin/develop")


class ChangedFilesTests(unittest.TestCase):
	def test_a_moved_submodule_counts_although_the_checkout_ignores_submodules(self):
		with tempfile.TemporaryDirectory() as repo:
			def git(*args):
				subprocess.run(["git", "-c", "user.name=t", "-c", "user.email=t@t", *args], cwd=repo, check=True, capture_output=True)

			def point_data_at(digit):
				git("update-index", "--add", "--cacheinfo", "160000," + digit * 40 + ",data/editor")
				git("commit", "-q", "-m", digit)

			git("init", "-q", "-b", "develop")
			git("config", "diff.ignoreSubmodules", "all")
			point_data_at("1")
			git("switch", "-q", "-c", "feature/x")
			point_data_at("2")
			self.assertIn("data/editor", select_steps.changed_files("develop", repo))

	def test_unknown_base_means_no_answer(self):
		self.assertIsNone(select_steps.changed_files("refs/heads/does-not-exist-anywhere"))


if __name__ == "__main__":
	unittest.main()
