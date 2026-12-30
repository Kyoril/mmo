# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""`bug_loop.py live`: follows what the feedback loop does, step by step. It only reads what is written
anyway: status.json, the session transcripts Claude Code keeps of the stages in the loop's worktree,
and the logs of the gate there. The loop knows nothing of it, so it can start and stop at any time.

The transcripts are an internal format of Claude Code: whatever is not understood is skipped. Tool
results are never shown (they can hold anything, secrets of the fixer's environment included), and
control characters are removed, since the text can quote players."""

import codecs
import datetime
import glob
import json
import os
import re

from . import status as loop_status

POLL_SECONDS = 1.0
# Without news for this long, one line says that the step still runs.
QUIET_SECONDS = 60
MAX_TEXT = 200
CONTROL = re.compile(r"[\x00-\x1f\x7f-\x9f\u2028\u2029\u202a-\u202e\u2066-\u2069]+")
# The lines of the gate logs worth a line here; everything else only counts as a sign of life.
LOG_NEWS = re.compile(r"\.vcxproj -> |\b(?:fatal )?error [A-Z]+\d+|^\s*\d+/\d+ Test +#|\d+% tests passed|: FAILED:|^(?:FAIL|ERROR): |"
	r"^Ran \d+ tests|^\[?\s*\d+/\d+\]?\s")
PROJECT_DONE = re.compile(r"^\s*(\S+)\.vcxproj -> ")
# What a tool call is about, the most telling input first.
TOOL_KEYS = ("description", "file_path", "path", "command", "pattern", "skill", "prompt")


def clean(text):
	text = CONTROL.sub(" ", str(text)).strip()
	return text if len(text) <= MAX_TEXT else text[:MAX_TEXT - 3] + "..."


def transcript_folder(worktree, environ):
	"""Where Claude Code keeps the transcripts of sessions started in `worktree`."""
	config = environ.get("CLAUDE_CONFIG_DIR") or os.path.join(os.path.expanduser("~"), ".claude")
	return os.path.join(config, "projects", re.sub(r"[^A-Za-z0-9]", "-", os.path.abspath(worktree)))


def _clock(stamp):
	"""Local wall clock time of an ISO timestamp, "" when there is none."""
	try:
		return datetime.datetime.fromisoformat(str(stamp).replace("Z", "+00:00")).astimezone().strftime("%H:%M:%S")
	except ValueError:
		return ""


def describe_record(line, worktree=""):
	"""The lines to show for one line of a transcript: what Claude says and which tools it calls."""
	try:
		record = json.loads(line)
	except ValueError:
		return []
	if not isinstance(record, dict) or record.get("type") != "assistant":
		return []
	content = (record.get("message") or {}).get("content")
	result = []
	for block in content if isinstance(content, list) else []:
		if not isinstance(block, dict):
			continue
		if block.get("type") == "text" and clean(block.get("text", "")):
			text = "says: " + clean(block["text"])
		elif block.get("type") == "tool_use":
			given = block.get("input") if isinstance(block.get("input"), dict) else {}
			about = next((given[key] for key in TOOL_KEYS if given.get(key)), "")
			if worktree:
				about = str(about).replace(worktree + os.sep, "")
			text = "{}: {}".format(clean(block.get("name", "?")), clean(about)) if about else clean(block.get("name", "?"))
		else:
			continue
		result.append("{}  {}".format(_clock(record.get("timestamp")), text))
	return result


def describe_log_line(line):
	"""The line to show for one line of a gate log, or None."""
	if not LOG_NEWS.search(line):
		return None
	done = PROJECT_DONE.match(line)
	return "built {}".format(done.group(1)) if done else clean(line)


class Tail:
	"""The complete new lines of a growing file. Windows PowerShell writes the gate logs as UTF-16."""

	def __init__(self, path, from_start):
		self.path = path
		self.offset = 0 if from_start else self._size()
		self.decoder = None
		self.rest = ""

	def _size(self):
		try:
			return os.path.getsize(self.path)
		except OSError:
			return 0

	def lines(self):
		if self._size() < self.offset:  # a new run replaced the file
			self.offset, self.decoder, self.rest = 0, None, ""
		try:
			with open(self.path, "rb") as handle:
				if self.decoder is None:
					utf16 = handle.read(2) == codecs.BOM_UTF16_LE
					self.decoder = codecs.getincrementaldecoder("utf-16-le" if utf16 else "utf-8")("replace")
				handle.seek(self.offset)
				data = handle.read()
		except OSError:
			return []
		self.offset += len(data)
		*complete, self.rest = (self.rest + self.decoder.decode(data)).split("\n")
		return [line.rstrip("\r").lstrip("\ufeff") for line in complete]


class LiveView:
	def __init__(self, artifacts, worktree, transcripts, show, now):
		self.artifacts = artifacts
		self.worktree = worktree
		self.transcripts = transcripts
		self.logs = os.path.join(worktree, "tools", "gate", "logs")
		self.show = show
		self.now = now
		self.tails = {}
		self.step = None
		self.last_news = now()
		self.last_life = now()
		self.life = ""

	def _since(self, snapshot):
		"""When the shown bug's work began as far as files tell: the start of the current step."""
		try:
			return datetime.datetime.fromisoformat(snapshot["stage_since"]).timestamp()
		except (KeyError, TypeError, ValueError):
			return self.now().timestamp()

	def _news(self, text):
		self.show(text)
		self.last_news = self.now()

	def _follow(self, pattern, since, describe, prefix=""):
		for path in sorted(glob.glob(pattern)):
			try:
				changed = os.path.getmtime(path)
			except OSError:
				continue
			if path not in self.tails:
				# A file the current step writes is shown from its start, an older one only from here on.
				self.tails[path] = Tail(path, from_start=changed >= since)
			for line in self.tails[path].lines():
				if clean(line):
					self.last_life = self.now()
				for text in describe(line):
					self._news(prefix + text)
				if prefix and clean(line):
					self.life = clean(line)

	def poll(self):
		snapshot = loop_status.read(self.artifacts)
		if snapshot is None:
			self.show("no status yet: the loop has not run")
			return False
		alive = loop_status.pid_alive(snapshot.get("pid"))
		step = (alive, snapshot.get("stage"), snapshot.get("bug"))
		if step != self.step:
			stage = snapshot.get("stage") or "?"
			if self.step is None or self.step[2] != snapshot.get("bug"):
				if snapshot.get("bug"):
					self._news("\n#### bug {}: {}".format(clean(snapshot["bug"]), clean(snapshot.get("summary") or "")))
			self._news("\n== {}  {}{}".format(_clock(snapshot.get("stage_since")),
				loop_status.STAGE_LABELS.get(stage, clean(stage)), "" if alive else "  -- THE LOOP IS NOT RUNNING"))
			self.step = step
			self.life = ""
		since = self._since(snapshot)
		self._follow(os.path.join(glob.escape(self.transcripts), "*.jsonl"), since,
			lambda line: ["  " + text for text in describe_record(line, self.worktree)])
		self._follow(os.path.join(glob.escape(self.logs), "*.log"), since,
			lambda line: [text for text in [describe_log_line(line)] if text], prefix="  gate  ")
		quiet = (self.now() - self.last_news).total_seconds()
		if alive and snapshot.get("stage") != "sleeping" and quiet >= QUIET_SECONDS:
			minutes = int((self.now().timestamp() - since) // 60)
			life = int((self.now() - self.last_life).total_seconds())
			self._news("  ...   {} min in this step, last output {} s ago{}".format(minutes, life, ": " + self.life if self.life else ""))
		return True


def follow(view, sleep, seconds=None):
	"""Shows news until Ctrl+C, or for `seconds`."""
	waited = 0.0
	try:
		while view.poll() and (seconds is None or waited < seconds):
			sleep(POLL_SECONDS)
			waited += POLL_SECONDS
	except KeyboardInterrupt:
		pass
	return 0
