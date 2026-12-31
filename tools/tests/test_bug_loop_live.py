#!/usr/bin/env python3
# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Tests for `bug_loop.py live` (tools/bugs/bugloop/live.py): it reads files the loop, Claude Code and
the gate write, and must neither trip over them nor print what does not belong on a screen."""

import datetime
import json
import os
import sys
import tempfile
import unittest

sys.dont_write_bytecode = True

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(REPO_ROOT, "tools", "bugs"))

from bugloop import live, status  # noqa: E402

START = datetime.datetime(2026, 12, 30, 19, 0, tzinfo=datetime.timezone.utc)


def record(*blocks, kind="assistant"):
	return json.dumps({"type": kind, "timestamp": "2026-12-30T19:09:47.000Z", "message": {"content": list(blocks)}})


def tool(name, **given):
	return {"type": "tool_use", "name": name, "input": given}


class DescribeTests(unittest.TestCase):
	def test_shows_words_and_tool_calls_but_no_results(self):
		lines = live.describe_record(record({"type": "text", "text": "Looking at\nthe quest client."}, tool("Bash", command="git log", description="Show history")))
		self.assertEqual([line.split("  ", 1)[1] for line in lines], ["says: Looking at the quest client.", "Bash: Show history"])
		self.assertEqual(live.describe_record(record({"type": "tool_result", "content": "MMO_E2E_MYSQL_PASSWORD=x"}, kind="user")), [])

	def test_control_characters_do_not_reach_the_terminal(self):
		line = live.describe_record(record({"type": "text", "text": "a\x1b[2Jb\u202ec"}))[0]
		self.assertTrue(line.endswith("a [2Jb c"), ascii(line))

	def test_unknown_records_are_skipped(self):
		for line in ("", "{half", "[]", '"x"', "{}", record(5), record({"type": "thinking", "thinking": "x"}), json.dumps({"type": "assistant"})):
			self.assertEqual(live.describe_record(line), [])

	def test_gate_lines(self):
		self.assertEqual(live.describe_log_line("  game_server.vcxproj -> C:\\x\\game_server.lib"), "built game_server")
		self.assertIn("error C2065", live.describe_log_line("C:\\x.cpp(3,1): error C2065: 'y': undeclared identifier"))
		self.assertIsNone(live.describe_log_line("  creature_ai.cpp"))


class ViewTests(unittest.TestCase):
	def setUp(self):
		folder = tempfile.TemporaryDirectory()
		self.addCleanup(folder.cleanup)
		self.artifacts = os.path.join(folder.name, "artifacts")
		self.worktree = os.path.join(folder.name, "tree")
		self.transcripts = os.path.join(folder.name, "transcripts")
		os.makedirs(self.transcripts)
		os.makedirs(os.path.join(self.worktree, "tools", "gate", "logs"))
		self.time = START
		self.shown = []
		self.view = live.LiveView(self.artifacts, self.worktree, self.transcripts, self.shown.append, lambda: self.time)

	def stage(self, name, bug="b" * 24):
		status.write(self.artifacts, {"pid": os.getpid(), "stage": name, "stage_since": self.time.isoformat(), "bug": bug, "summary": "Rats"})

	def write(self, path, data, minutes=0):
		with open(path, "ab") as handle:
			handle.write(data)
		moment = (self.time + datetime.timedelta(minutes=minutes)).timestamp()
		os.utime(path, (moment, moment))

	def poll(self):
		del self.shown[:]
		self.assertTrue(self.view.poll())
		return "\n".join(self.shown)

	def test_follows_the_current_session_and_not_the_old_ones(self):
		self.write(os.path.join(self.transcripts, "old.jsonl"), record(tool("Read", file_path="old.cpp")).encode() + b"\n", minutes=-90)
		self.write(os.path.join(self.transcripts, "new.jsonl"), record(tool("Read", file_path="new.cpp")).encode() + b"\n", minutes=1)
		self.stage("fixing")
		text = self.poll()
		self.assertIn("bug " + "b" * 24 + ": Rats", text)
		self.assertIn("the fixer is working on a bug", text)
		self.assertIn("Read: new.cpp", text)
		self.assertNotIn("old.cpp", text)
		self.assertEqual(self.poll(), "")
		half = record(tool("Edit", file_path="fix.cpp")).encode()
		self.write(os.path.join(self.transcripts, "new.jsonl"), half[:40], minutes=1)
		self.assertEqual(self.poll(), "")
		self.write(os.path.join(self.transcripts, "new.jsonl"), half[40:] + b"\n", minutes=1)
		self.assertIn("Edit: fix.cpp", self.poll())

	def test_reads_the_utf16_gate_log_and_a_replaced_one(self):
		log = os.path.join(self.worktree, "tools", "gate", "logs", "build.log")
		self.stage("gating")
		self.write(log, b"\xff\xfe" + "  a.cpp\r\n  game.vcxproj -> C:\\game.lib\r\n".encode("utf-16-le"), minutes=1)
		text = self.poll()
		self.assertIn("built game", text)
		self.assertNotIn("a.cpp", text)
		os.remove(log)
		self.write(log, "  x.vcxproj -> x\n".encode(), minutes=1)
		self.assertIn("built x", self.poll())

	def test_a_quiet_step_says_that_it_still_runs(self):
		self.stage("gating")
		self.poll()
		self.time = START + datetime.timedelta(minutes=5)
		self.assertIn("5 min in this step, last output 300 s ago", self.poll())
		self.assertEqual(self.poll(), "")

	def test_a_dead_loop_is_named(self):
		status.write(self.artifacts, {"pid": 0, "stage": "fixing", "stage_since": START.isoformat(), "bug": None})
		self.assertIn("NOT RUNNING", self.poll())


if __name__ == "__main__":
	unittest.main()
