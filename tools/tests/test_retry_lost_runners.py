# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Only jobs that never got a machine may be repeated; a real failure must stay red."""

import os
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "release"))

import retry_lost_runners

LOST = "The job was not acquired by Runner of type hosted even after multiple attempts"


def job(name, conclusion, *messages):
	return {"name": name, "conclusion": conclusion, "messages": messages}


def lost(*jobs):
	return retry_lost_runners.lost_jobs(jobs, lambda entry: entry["messages"])


class LostJobsTest(unittest.TestCase):
	def test_a_job_without_a_machine_is_repeated(self):
		self.assertEqual(["client-macos"], lost(job("gate", "success"),
			job("client-macos", "cancelled", LOST, "Due to capacity constraints"), job("publish", "skipped")))

	def test_real_failures_and_manual_cancels_are_not(self):
		self.assertEqual([], lost(job("gate", "failure", "Process completed with exit code 1.")))
		self.assertEqual([], lost(job("gate", "cancelled", "The run was canceled by the user.")))
		self.assertEqual([], lost(job("client", "failure"), job("client-macos", "cancelled", LOST)))


if __name__ == "__main__":
	unittest.main()
