#!/usr/bin/env python3
# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Runs the proposal stage on fixed wishes against the real model, in this checkout. Not part of the
gate, because it costs model calls. Run it after every change to prompts/proposal.md.

    python tools/bugs/proposal_check.py [name part ...]
"""

import concurrent.futures
import glob
import json
import os
import shutil
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(ROOT, "tools", "data_diff"))

import gamedata_schema  # noqa: E402
from bugloop import claude, config as loop_config, gamedata_text, inputs, verdicts  # noqa: E402


def problems(answer, expect):
	"""What in the answer differs from the case's expectation, as readable lines."""
	found = ["{} is {!r}, not {!r}".format(key, answer.get(key), value)
		for key, value in expect.get("equals", {}).items() if answer.get(key) != value]
	found += ["{} is empty".format(key) for key in expect.get("filled", []) if not answer.get(key)]
	found += ["{} lacks {!r}".format(key, value) for key, value in expect.get("includes", {}).items() if value not in answer.get(key, [])]
	order = "{}\n{}".format(answer.get("title"), answer.get("description"))
	return found + ["the proposal contains {!r}".format(text) for text in expect.get("excludes", []) if text in order]


def main():
	config = loop_config.load_config(os.path.join(HERE, "bug_loop.json"))
	runner = claude.ClaudeRunner(shutil.which(config.claude_exe) or config.claude_exe, config.model, effort=config.effort)
	with open(os.path.join(HERE, "bugloop", "prompts", "proposal.md"), "r", encoding="utf-8") as handle:
		prompt = handle.read()
	with open(os.path.join(HERE, "bugloop", "schemas", "proposal.json"), "r", encoding="utf-8") as handle:
		schema = json.load(handle)
	cases = []
	for path in sorted(glob.glob(os.path.join(HERE, "proposals", "*.json"))):
		with open(path, "r", encoding="utf-8") as handle:
			case = json.load(handle)
		if len(sys.argv) < 2 or any(part in case["name"] for part in sys.argv[1:]):
			cases.append(case)

	# realpath: the tools refuse a short Windows path (ROBINK~1), as TEMP may hold one.
	with tempfile.TemporaryDirectory() as folder:
		data_dir = gamedata_text.refresh(gamedata_schema.open_decoder(), ROOT, "check", os.path.join(os.path.realpath(folder), "gamedata"), print)

		def run(case):
			started = time.monotonic()
			answer = None
			try:
				answer = runner.structured(prompt, inputs.build_proposal_input(case["bug"], case["triage"], case["wishes"], data_dir),
					schema, claude.PROPOSAL_TOOLS, ROOT, config.step_timeout_seconds, add_dirs=[data_dir] if data_dir else [])
				verdicts.parse_proposal(answer, [wish["_id"] for wish in case["wishes"]])
				found = problems(answer, case["expect"])
			except (claude.ClaudeError, verdicts.VerdictError) as error:
				found = ["error: {}".format(error)]
			return answer, found, time.monotonic() - started

		failures = 0
		with concurrent.futures.ThreadPoolExecutor(4) as pool:
			for case, (answer, found, seconds) in zip(cases, pool.map(run, cases)):
				failures += 1 if found else 0
				print("{:5} {} ({:.0f} s) {}".format("FAIL" if found else "ok", case["name"], seconds, "; ".join(found)))
				print(json.dumps(answer, indent=1, ensure_ascii=False), flush=True)
	return 1 if failures else 0


if __name__ == "__main__":
	sys.stdout.reconfigure(encoding="utf-8")
	sys.exit(main())
