#!/usr/bin/env python3
# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Repeats the jobs of a workflow run that GitHub never gave a machine to.

On busy days GitHub gives up on a macOS job after 15 minutes in the queue and cancels it. Nothing of
ours ran, so the failed jobs of that run are started again (the green ones, the gate above all, are
kept) until they get a machine. A job that ran and failed is never repeated: a real error stays red.
Called by .github/workflows/nightly-retry.yml.
"""

import argparse
import json
import subprocess
import sys
import time

LOST_RUNNER = "was not acquired by Runner"
BAD = ("failure", "cancelled", "timed_out", "startup_failure")


def lost_jobs(jobs, messages):
	"""Names of the jobs that never got a machine, or [] when repeating the run would be wrong.

	`jobs` as the GitHub API lists them; `messages(job)` returns that job's annotation texts."""
	bad = [job for job in jobs if job["conclusion"] in BAD]
	for job in bad:
		if not any(LOST_RUNNER in message for message in messages(job)):
			return []
	return [job["name"] for job in bad]


def _gh(*args):
	result = subprocess.run(["gh"] + list(args), capture_output=True, text=True, encoding="utf-8")
	if result.returncode != 0:
		raise RuntimeError("gh {}: {}".format(" ".join(args), result.stderr.strip()[-300:]))
	return result.stdout


def _api(path):
	return json.loads(_gh("api", path))


def _wait_until_finished(repo, run, attempt, deadline):
	"""The finished run at `attempt` or later, or None when the deadline passed. A single failed
	query is no reason to give up."""
	while time.monotonic() < deadline:
		try:
			state = _api("repos/{}/actions/runs/{}".format(repo, run))
			if state["run_attempt"] >= attempt and state["status"] == "completed":
				return state
		except (RuntimeError, ValueError) as error:
			print("::warning::{}".format(error), flush=True)
		time.sleep(60)
	return None


def main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("--repo", required=True, help="owner/name")
	parser.add_argument("--run", required=True, help="id of the finished run")
	parser.add_argument("--max-attempts", type=int, default=10, help="attempts of the run in total")
	parser.add_argument("--max-minutes", type=int, default=300)
	parser.add_argument("--dry-run", action="store_true", help="only say what would be repeated")
	args = parser.parse_args()

	deadline = time.monotonic() + args.max_minutes * 60
	attempt = 1
	while True:
		state = _wait_until_finished(args.repo, args.run, attempt, deadline)
		if state is None:
			print("::error::run {} did not finish in time".format(args.run))
			return 1
		attempt = state["run_attempt"]
		if state["conclusion"] == "success":
			print("run {} is green at attempt {}".format(args.run, attempt))
			return 0

		jobs = _api("repos/{}/actions/runs/{}/jobs?per_page=100".format(args.repo, args.run))["jobs"]
		lost = lost_jobs(jobs, lambda job: [note["message"] or "" for note in
			_api("repos/{}/check-runs/{}/annotations".format(args.repo, job["id"]))])
		if not lost:
			print("run {} failed for another reason, nothing to repeat".format(args.run))
			return 0
		if attempt >= args.max_attempts:
			print("::error::no machine for {} after {} attempts".format(", ".join(lost), attempt))
			return 1

		print("attempt {}: no machine for {}, repeating".format(attempt, ", ".join(lost)), flush=True)
		if args.dry_run:
			return 0
		_gh("run", "rerun", str(args.run), "--failed", "--repo", args.repo)
		attempt += 1


if __name__ == "__main__":
	sys.exit(main())
