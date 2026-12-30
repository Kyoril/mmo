# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Runs each bug-loop stage as its own `claude -p` process with its own tool set. The process
boundary is the point: the triage stage reads player text and has no tools at all.

Every stage also runs without MCP servers (--strict-mcp-config) and with a scrubbed environment:
no stage sees the bug API key, and only the fixer gets the E2E database password. The fixer
additionally runs with git settings that make any push fail; the orchestrator's own git calls
(gitops, in this Python process) are unaffected."""

import json
import os
import re
import subprocess

from .procs import run_with_tree_kill

TRIAGE_TOOLS = ""
REVIEW_TOOLS = "Read,Grep,Glob"
# The proposal stage reads player text and the project; it can write and run nothing.
PROPOSAL_TOOLS = REVIEW_TOOLS

# Never passed to any stage.
SECRET_ENV = ("MMO_BUG_API_KEY", "MMO_BUG_API_URL", "MMO_BUGLOOP_WEBHOOK", "MMO_BUGLOOP_UI_URL")
# Passed only to the fixer, which works in the build tree; never to the stages reading player text.
FIXER_ONLY_ENV = ("MMO_E2E_MYSQL_PASSWORD",)
FIXER_DISALLOWED_TOOLS = ("Bash(git push:*)", "Bash(git -C * push:*)", "PowerShell(git push:*)", "PowerShell(git -C * push:*)")
# The agenten-postfach plugin has no place in the loop, but an organization can force it on. Its hook that
# waits for messages keeps `claude -p` open for up to 24 h on Windows (from 2026-12-18 every fix timed out).
# Zero wait and no broker make it inert.
PLUGIN_OFF_ENV = {"AGENT_POSTFACH_WAIT_SECONDS": "0", "AGENT_POSTFACH_BROKER": "off"}
BLOCKED_PUSH_URL = "blocked://bug-loop-fixer-cannot-push"
# Command-scope git config (highest precedence) for the fixer: every push URL is unusable and no
# credential helper can hand out a token.
FIXER_GIT_CONFIG = (
	("remote.origin.pushurl", BLOCKED_PUSH_URL),
	("remote.upstream.pushurl", BLOCKED_PUSH_URL),
	("credential.helper", ""),
)


class ClaudeError(RuntimeError):
	pass


class ClaudeUnavailable(ClaudeError):
	"""Claude itself cannot run (logged out, no credit, usage limit): not the bug's fault."""


# What `claude -p` answers when no call can succeed until someone acts; on 2026-10-26 an expired
# login turned four bugs into needs-info and used up the maintainer's decisions on them.
_UNAVAILABLE = re.compile(r"failed to authenticate|oauth|not logged in|/login|invalid api key|"
	r"credit balance|usage limit|rate limit|overloaded|authentication_error", re.IGNORECASE)


def _unavailable(text):
	return bool(_UNAVAILABLE.search(text or ""))


def _parse_json_text(text):
	text = (text or "").strip()
	if text.startswith("```"):
		text = text.strip("`").strip()
		if text.startswith("json"):
			text = text[4:]
	try:
		return json.loads(text)
	except ValueError:
		return None


def stage_env(base, fixer=False):
	"""The environment of one claude process, derived from `base` (the loop's own environment)."""
	env = {key: value for key, value in base.items() if key.upper() not in SECRET_ENV}
	env.update(PLUGIN_OFF_ENV)
	if not fixer:
		env = {key: value for key, value in env.items() if key.upper() not in FIXER_ONLY_ENV}
		return env
	# An explicit URL (git push git@host:...) bypasses pushurl; ssh and prompts fail instead.
	env["GIT_SSH_COMMAND"] = "false"
	env["GIT_TERMINAL_PROMPT"] = "0"
	env["GCM_INTERACTIVE"] = "never"
	try:
		index = int(env.get("GIT_CONFIG_COUNT", "0"))
	except ValueError:
		index = 0
	for key, value in FIXER_GIT_CONFIG:
		env["GIT_CONFIG_KEY_{}".format(index)] = key
		env["GIT_CONFIG_VALUE_{}".format(index)] = value
		index += 1
	env["GIT_CONFIG_COUNT"] = str(index)
	return env


class ClaudeRunner:
	def __init__(self, exe, model="", run=run_with_tree_kill, on_invoke=None, environ=None, effort=""):
		self.exe = exe
		self.model = model
		self.effort = effort
		self.run = run
		self.on_invoke = on_invoke
		self.environ = environ

	def _command(self, extra):
		command = [self.exe, "-p", "--output-format", "json", "--strict-mcp-config"]
		if self.model:
			command += ["--model", self.model]
		if self.effort:
			command += ["--effort", self.effort]
		return command + extra

	def _invoke(self, command, stdin_text, cwd, timeout, fixer=False):
		if self.on_invoke:
			self.on_invoke()
		env = stage_env(os.environ if self.environ is None else self.environ, fixer)
		try:
			completed = self.run(command, input=stdin_text, capture_output=True, text=True,
				encoding="utf-8", errors="replace", cwd=cwd, timeout=timeout, env=env)
		except subprocess.TimeoutExpired:
			raise ClaudeError("claude timed out after {} s".format(timeout))
		except OSError as error:
			raise ClaudeError("cannot start claude: {}".format(error))
		try:
			result = json.loads(completed.stdout)
		except ValueError:
			result = None
		if isinstance(result, dict) and result.get("is_error") and _unavailable(str(result.get("result"))):
			raise ClaudeUnavailable("claude is unavailable: " + str(result.get("result"))[:500])
		if completed.returncode != 0:
			output = completed.stderr or completed.stdout or ""
			if _unavailable(output):
				raise ClaudeUnavailable("claude is unavailable: " + output[-500:])
			raise ClaudeError("claude exited with {}: {}".format(completed.returncode, output[-2000:]))
		if result is None:
			raise ClaudeError("claude output is not JSON: " + (completed.stdout or "")[:500])
		if not isinstance(result, dict):
			raise ClaudeError("claude output is not a JSON object")
		if result.get("is_error"):
			raise ClaudeError("claude reported an error: " + str(result.get("result"))[:2000])
		return result

	def structured(self, prompt, input_text, schema, tools, cwd, timeout, add_dirs=()):
		"""One answer validated against `schema`, with only `tools` available ("" = none).
		`add_dirs`: folders outside cwd the tools may read."""
		extra = [argument for folder in add_dirs for argument in ("--add-dir", folder)]
		command = self._command(["--tools", tools, "--json-schema", json.dumps(schema)] + extra)
		result = self._invoke(command, prompt + "\n\n" + input_text, cwd, timeout)
		value = result.get("structured_output")
		if value is None:
			value = _parse_json_text(result.get("result"))
		if not isinstance(value, dict):
			raise ClaudeError("claude returned no structured object")
		return value

	def probe(self, cwd, timeout=300):
		"""One tiny call; raises ClaudeUnavailable (or ClaudeError) while Claude cannot run."""
		self._invoke(self._command(["--tools", ""]), "Answer with the single word ok.", cwd, timeout)

	def agent(self, prompt, input_text, cwd, timeout, max_usd):
		"""An unattended agent with all tools except git push, working in cwd (the fixer)."""
		command = self._command(["--dangerously-skip-permissions", "--max-budget-usd", str(max_usd),
			"--disallowedTools"] + list(FIXER_DISALLOWED_TOOLS))
		return self._invoke(command, prompt + "\n\n" + input_text, cwd, timeout, fixer=True)
