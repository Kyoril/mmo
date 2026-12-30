#!/usr/bin/env python3
# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Runs the picture stage on fixed builds against the real model, in this checkout, and really takes the
pictures. Not part of the gate, because it costs model calls (up to five per case). Run it after every
change to prompts/pictures.md or prompts/pictures_look.md; it needs a Debug build of the picture programs.
The changes of the cases are part of the checkout already, so "before" and "after" are the same here.

    python tools/bugs/pictures_check.py [--out folder] [name part ...]
"""

import argparse
import concurrent.futures
import contextlib
import datetime
import glob
import json
import os
import shutil
import sys
import time
import types

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(ROOT, "tools", "data_diff"))

import gamedata_schema  # noqa: E402
from bugloop import claude, config as loop_config, pictures, verdicts  # noqa: E402


def problems(result, orders, expect):
	"""What differs from the case's expectation, as readable lines."""
	found = []
	if result["state"] != expect["state"]:
		found.append("state is {}, not {}: {}".format(result["state"], expect["state"], result["reason"]))
	if len(result["items"]) > expect.get("most", 3):
		found.append("{} pictures, at most {} expected".format(len(result["items"]), expect["most"]))
	kinds = expect.get("kinds")
	if kinds and any(item["kind"] not in kinds for item in result["items"]):
		found.append("kinds {}".format([item["kind"] for item in result["items"]]))
	text = json.dumps([result, orders], ensure_ascii=False)
	return found + ["the answer contains {!r}".format(part) for part in expect.get("excludes", []) if part in text]


def _read(*parts):
	with open(os.path.join(HERE, *parts), "r", encoding="utf-8") as handle:
		return handle.read()


def main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("--out", default=os.path.join(ROOT, "artifacts", "pictures_check"))
	parser.add_argument("names", nargs="*")
	args = parser.parse_args()
	config = loop_config.load_config(os.path.join(HERE, "bug_loop.json"))
	runner = claude.ClaudeRunner(shutil.which(config.claude_exe) or config.claude_exe, config.model, effort=config.effort)
	prompts = {name: _read("bugloop", "prompts", name + ".md") for name in ("pictures", "pictures_look")}
	schemas = {name: json.loads(_read("bugloop", "schemas", name + ".json")) for name in ("pictures", "pictures_look")}
	cases = [json.loads(_read("pictures", os.path.basename(path))) for path in sorted(glob.glob(os.path.join(HERE, "pictures", "*.json")))]
	cases = [case for case in cases if not args.names or any(part in case["name"] for part in args.names)]
	os.makedirs(args.out, exist_ok=True)
	out = os.path.realpath(args.out)
	decoder = gamedata_schema.open_decoder()
	pictures.data_changes = lambda decoder, worktree, *rest: worktree.data_changes
	# One copy for all cases, made before they start side by side.
	pictures.gamedata_text.refresh(decoder, ROOT, "check", os.path.join(out, "_gamedata"), print)

	def run(case):
		folder = os.path.join(out, case["name"])
		shutil.rmtree(folder, ignore_errors=True)
		started = time.monotonic()
		worktree = types.SimpleNamespace(path=ROOT, data_changes=case.get("data_changes", ""), changes=lambda base, head: [], checkout=lambda ref: None)
		verifier = types.SimpleNamespace(config="Debug", ensure_configured=lambda: True, build=lambda *args, **kwargs: True)
		session = pictures.Session(folder, os.path.join(out, "_gamedata"), runner, prompts, schemas, worktree, verifier, decoder, config,
			lambda timeout_seconds=None: contextlib.nullcontext(), lambda: datetime.datetime.now(datetime.timezone.utc), print, lambda: None)
		session.built = set(pictures.PROGRAMS)
		result, orders = None, None
		try:
			result, _ = session.run(case["triage"], case["feature"], case["diff"], "check", "check", True, lambda: None)
			with open(os.path.join(session.folder, "orders.json"), "r", encoding="utf-8") as handle:
				orders = json.load(handle)["answer"]
			found = problems(result, orders, case["expect"])
		except (claude.ClaudeError, verdicts.VerdictError, pictures.PictureError) as error:
			found = ["error: {}".format(error)]
		return result, orders, found, time.monotonic() - started

	failures = 0
	with concurrent.futures.ThreadPoolExecutor(5) as pool:
		for case, (result, orders, found, seconds) in zip(cases, pool.map(run, cases)):
			failures += 1 if found else 0
			print("{:5} {} ({:.0f} s) {}".format("FAIL" if found else "ok", case["name"], seconds, "; ".join(found)))
			print(json.dumps({"orders": orders, "result": result}, indent=1, ensure_ascii=False), flush=True)
	return 1 if failures else 0


if __name__ == "__main__":
	sys.stdout.reconfigure(encoding="utf-8")
	sys.exit(main())
