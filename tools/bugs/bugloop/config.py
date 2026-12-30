# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Configuration of the bug loop: tools/bugs/bug_loop.json over built-in defaults."""

import dataclasses
import json
import os
from typing import Optional


# What `claude --effort` accepts.
EFFORT_LEVELS = ("low", "medium", "high", "xhigh", "max")


@dataclasses.dataclass(frozen=True)
class LoopConfig:
	worker: str = "bug-loop"
	poll_seconds: int = 1800
	# None (null in the JSON file): no limit; 0: nothing ships without the maintainer.
	autoship_cap_per_day: Optional[int] = 5
	invocation_budget_per_day: int = 40
	# Wishes the loop writes a proposal for per UTC day; each costs one Claude call.
	proposal_cap_per_day: int = 50
	freeze_start_utc: str = "21:30"
	freeze_end_utc: str = "23:59"
	max_changed_lines: int = 150
	max_changed_data_entries: int = 5
	# Empty: the worktree is resolved at startup (MMO_BUGLOOP_WORKTREE, else a sibling of the main
	# checkout), so no machine-specific path lives in the repository.
	worktree: str = ""
	claude_exe: str = "claude"
	# Model and effort level of every Claude stage; empty: the default of the user the loop runs as.
	model: str = ""
	effort: str = ""
	fix_timeout_seconds: int = 5400
	fix_max_usd: float = 20.0
	step_timeout_seconds: int = 3600
	# The Claude stage that resolves merge conflicts with develop at ship or refix time.
	merge_max_usd: float = 5.0
	# Automatic re-applications of a fix on today's develop per bug, after a ship conflict the
	# resolver could not resolve.
	max_reapply: int = 2
	# Obstacles a maintainer's ship decision may meet before the loop gives it back (re-applications
	# after a conflict or a red merge gate, retries after a lost push race). A red develop costs none.
	mandate_rounds: int = 3
	ci_poll_seconds: int = 300
	ci_push_workflow: str = "ccpp.yml"
	ci_nightly_workflow: str = "nightly-release.yml"
	ci_wait_minutes: int = 60
	# The wait for develop after an emergency ship when the Nightly Release decides (its gate alone can take 180 min).
	ci_nightly_wait_minutes: int = 240
	emergency_attempts: int = 3
	# The pause before the next emergency attempt after one ended in an internal loop error, so a
	# persistent fault cannot use up every attempt within seconds.
	emergency_retry_minutes: int = 30
	# A fix worktree that cannot reach origin/develop (fetch, checkout, submodule sync) is retried
	# every ci_poll_seconds without consuming an attempt; the maintainer hears of it once it has
	# lasted this long.
	worktree_escalate_minutes: int = 60
	# While Claude cannot run (logged out, no credit), a tiny probe call checks this often whether it
	# works again; meanwhile no Claude work starts and no decision is consumed.
	claude_retry_minutes: int = 15
	# Post a Discord message on every bug status change, not only ships, pings and the summary.
	notify_status_changes: bool = True
	# Before/after pictures of a parked build: time per entry once the gate lock is held, attempts, and the Claude calls that
	# must be left today to start one (an entry needs up to five; the rest is for bugs).
	picture_minutes: int = 45
	picture_attempts: int = 3
	picture_budget_reserve: int = 10
	# Self-correction: a candidate that would park only for reasons the fixer can repair itself
	# (review findings, a failed proof, a red gate, medium confidence) gets this many automatic
	# rounds on its branch before it parks for the maintainer.
	self_correct_rounds: int = 2


def load_config(path):
	"""Reads a JSON object from path (a missing file means defaults). Unknown keys are an
	error, so a typo cannot silently fall back to a default."""
	values = {}
	if os.path.exists(path):
		with open(path, "r", encoding="utf-8") as handle:
			values = json.load(handle)
	known = {field.name for field in dataclasses.fields(LoopConfig)}
	unknown = sorted(set(values) - known)
	if unknown:
		raise ValueError("unknown bug loop config keys: " + ", ".join(unknown))
	config = LoopConfig(**values)
	if config.effort and config.effort not in EFFORT_LEVELS:
		raise ValueError("unknown effort level: " + str(config.effort))
	return config
