#!/usr/bin/env python3
# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Tests for tools/bugs/bugs.py, the bug API client.

No network: BugApi takes an opener, and these tests hand it a fake one that records the
request and returns a canned JSON body.

	python tools/tests/test_bugs_cli.py
"""

import importlib.util
import io
import json
import os
import sys
import unittest
import urllib.error
import urllib.request

sys.dont_write_bytecode = True

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
MODULE_PATH = os.path.join(REPO_ROOT, "tools", "bugs", "bugs.py")

_spec = importlib.util.spec_from_file_location("bugs", MODULE_PATH)
bugs = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(bugs)


class FakeResponse(io.BytesIO):
	def __enter__(self):
		return self

	def __exit__(self, *args):
		self.close()


class FakeOpener:
	def __init__(self, payload):
		self.payload = payload
		self.requests = []

	def __call__(self, request, timeout=None):
		self.requests.append(request)
		return FakeResponse(json.dumps(self.payload).encode("utf-8"))


class BugApiTests(unittest.TestCase):
	def make(self, payload=None):
		opener = FakeOpener(payload if payload is not None else {})
		return bugs.BugApi("https://example.test/", "secret", opener=opener), opener

	def test_list_builds_query_and_sends_key(self):
		api, opener = self.make({"bugs": [], "pagination": {}})
		api.list(status="new", subject="item:42", since="2026-10-01", page=2, limit=5)
		request = opener.requests[0]
		self.assertEqual(request.get_method(), "GET")
		self.assertEqual(
			request.full_url,
			"https://example.test/api/bugs?status=new&subjectType=item&subjectId=42&since=2026-10-01&page=2&limit=5")
		self.assertEqual(request.get_header("X-api-key"), "secret")

	def test_subject_without_id_filters_type_only(self):
		api, opener = self.make({"bugs": []})
		api.list(subject="generic")
		self.assertIn("subjectType=generic", opener.requests[0].full_url)
		self.assertNotIn("subjectId", opener.requests[0].full_url)

	def test_claim_posts_worker(self):
		api, opener = self.make({"_id": "x"})
		api.claim("abc", "agent-a")
		request = opener.requests[0]
		self.assertEqual(request.get_method(), "POST")
		self.assertTrue(request.full_url.endswith("/api/bugs/abc/claim"))
		self.assertEqual(json.loads(request.data), {"worker": "agent-a"})

	def test_update_sends_only_given_fields(self):
		api, opener = self.make({"_id": "x"})
		api.update("abc", status="triaged", note="looks like a data bug", actor="me")
		request = opener.requests[0]
		self.assertEqual(request.get_method(), "PATCH")
		self.assertEqual(json.loads(request.data), {"status": "triaged", "note": "looks like a data bug", "actor": "me"})

	def test_update_can_release_the_claim(self):
		api, opener = self.make({})
		api.update("abc", status="pr_open", release_claim=True, actor="bug-loop")
		body = json.loads(opener.requests[0].data.decode("utf-8"))
		self.assertIsNone(body["claimedBy"])
		self.assertEqual(body["status"], "pr_open")

	def test_update_without_release_sends_no_claim_field(self):
		api, opener = self.make({})
		api.update("abc", status="triaged")
		body = json.loads(opener.requests[0].data.decode("utf-8"))
		self.assertNotIn("claimedBy", body)

	def test_main_requires_api_key(self):
		env = dict(os.environ)
		env.pop("MMO_BUG_API_KEY", None)
		self.assertEqual(bugs.main(["list"], environ=env, out=io.StringIO(), err=io.StringIO()), 2)

	def test_list_can_ask_for_pending_decisions(self):
		api, opener = self.make({"bugs": []})
		api.list(decision_pending=True, limit=5)
		self.assertIn("decisionPending=true", opener.requests[0].full_url)
		api.list()
		self.assertNotIn("decisionPending", opener.requests[1].full_url)

	def test_list_can_ask_for_bugs_awaiting_a_decision(self):
		api, opener = self.make({"bugs": []})
		api.list(awaiting_decision=True, limit=1)
		self.assertIn("awaitingDecision=true", opener.requests[0].full_url)
		self.assertIn("limit=1", opener.requests[0].full_url)
		api.list()
		self.assertNotIn("awaitingDecision", opener.requests[1].full_url)

	def test_put_proposal(self):
		api, opener = self.make({})
		api.put_proposal("abc", {"state": "failed", "reason": "x"}, actor="bug-loop")
		request = opener.requests[0]
		self.assertEqual((request.get_method(), request.full_url), ("PUT", "https://example.test/api/bugs/abc/proposal"))
		self.assertEqual(json.loads(request.data), {"proposal": {"state": "failed", "reason": "x"}, "actor": "bug-loop"})

	def test_list_can_ask_for_wishes_without_a_proposal(self):
		api, opener = self.make({})
		api.list(proposal_missing=True)
		self.assertIn("proposalMissing=true", opener.requests[0].full_url)

	def test_proposal_support_is_probed_with_an_empty_body(self):
		for code, supported in ((400, True), (404, False)):
			requests = []

			def refuse(request, timeout=None, code=code):
				requests.append(request)
				raise urllib.error.HTTPError(request.full_url, code, "x", {}, None)

			self.assertIs(bugs.BugApi("https://example.test", "k", opener=refuse).proposals_supported(), supported)
			self.assertEqual(json.loads(requests[0].data), {})

		def fail(request, timeout=None):
			raise urllib.error.HTTPError(request.full_url, 502, "x", {}, None)

		with self.assertRaises(urllib.error.HTTPError):
			bugs.BugApi("https://example.test", "k", opener=fail).proposals_supported()

	def test_a_picture_is_sent_as_it_is(self):
		api, opener = self.make({})
		api.put_picture_file("abc", "f" * 40, "1-after", b"\x89PNG")
		request = opener.requests[0]
		self.assertEqual((request.get_method(), request.full_url),
			("PUT", "https://example.test/api/bugs/abc/pictures/files/{}/1-after".format("f" * 40)))
		self.assertEqual((request.data, request.get_header("Content-type")), (b"\x89PNG", "image/png"))
		api.put_pictures("abc", {"state": "pending"}, actor="bug-loop")
		self.assertEqual(json.loads(opener.requests[1].data), {"pictures": {"state": "pending"}, "actor": "bug-loop"})

	def test_put_review_diff(self):
		api, opener = self.make({"reviewDiffLength": 3})
		api.put_review_diff("abc", "+x\n", actor="bug-loop")
		request = opener.requests[0]
		self.assertEqual(request.get_method(), "PUT")
		self.assertTrue(request.full_url.endswith("/api/bugs/abc/review-diff"))
		self.assertEqual(json.loads(request.data.decode("utf-8")), {"diff": "+x\n", "actor": "bug-loop"})

	def test_create_system_posts_ci_failure(self):
		api, opener = self.make({"bugId": "new1"})
		self.assertEqual(api.create_system("red", "details", "abc", "https://run/1", actor="bug-loop"), "new1")
		request = opener.requests[0]
		self.assertEqual(request.get_method(), "POST")
		self.assertTrue(request.full_url.endswith("/api/bugs/system"))
		body = json.loads(request.data.decode("utf-8"))
		self.assertEqual((body["kind"], body["commit"], body["runUrl"], body["actor"]), ("ci_failure", "abc", "https://run/1", "bug-loop"))

	def test_create_system_conflict_returns_the_open_ticket(self):
		api = bugs.BugApi("https://example.test/", "secret", opener=self.failing(409, b'{"bugId": "x"}'))
		self.assertEqual(api.create_system("red", "d", "abc", "u"), "x")

	def test_create_system_conflict_without_a_bug_id_is_a_clear_error(self):
		for body in (b"{}", b"not json", b""):
			api = bugs.BugApi("https://example.test/", "secret", opener=self.failing(409, body))
			with self.assertRaisesRegex(RuntimeError, "409 without bugId"):
				api.create_system("red", "d", "abc", "u")

	def test_create_system_other_errors_propagate(self):
		api = bugs.BugApi("https://example.test/", "secret", opener=self.failing(500, b"{}"))
		with self.assertRaises(urllib.error.HTTPError):
			api.create_system("red", "d", "abc", "u")

	@staticmethod
	def failing(code, body):
		def opener(request, timeout=None):
			raise urllib.error.HTTPError(request.full_url, code, "error", {}, io.BytesIO(body))

		return opener


GET = urllib.request.Request("https://bugs.example/api/bugs")


class TlsFallbackTests(unittest.TestCase):
	def make(self, failures):
		calls = []

		def urlopen(request, timeout, context=None):
			calls.append(context)
			if failures:
				raise failures.pop(0)
			return FakeResponse(b"{}")
		return bugs.TlsFallbackOpener(urlopen), calls

	def test_a_reset_handshake_retries_on_tls12_and_stays_there(self):
		opener, calls = self.make([urllib.error.URLError(ConnectionResetError(10054, "reset"))])
		opener(GET, timeout=30)
		opener(GET, timeout=30)
		self.assertEqual(len(calls), 3)
		self.assertIsNone(calls[0])
		for context in calls[1:]:
			self.assertEqual(context.maximum_version, bugs.ssl.TLSVersion.TLSv1_2)

	def test_http_errors_and_other_failures_are_not_retried(self):
		for error in (urllib.error.HTTPError("u", 409, "conflict", {}, None), urllib.error.URLError("name not resolved")):
			opener, calls = self.make([error])
			with self.assertRaises(urllib.error.URLError):
				opener(GET, timeout=30)
			self.assertEqual(len(calls), 1)
			self.assertIsNone(opener.context)

	def test_a_reset_after_the_switch_is_retried_once_more(self):
		# 2026-10-23: a reset in the middle of a status update left a finished fix "interrupted".
		reset = urllib.error.URLError(ConnectionResetError(10054, "reset"))
		failures = [reset]
		opener, calls = self.make(failures)
		opener(GET, timeout=30)
		failures.append(reset)  # already on TLS 1.2: a later reset is still retried once
		opener(GET, timeout=30)
		self.assertEqual(len(calls), 4)
		opener, calls = self.make([reset, reset])
		with self.assertRaises(urllib.error.URLError):
			opener(GET, timeout=30)  # two resets in a row: the second retry does not happen
		self.assertEqual(len(calls), 2)

	def test_posts_are_never_repeated_but_still_switch_to_tls12(self):
		opener, calls = self.make([urllib.error.URLError(ConnectionResetError(10054, "reset"))])
		post = urllib.request.Request("https://bugs.example/api/bugs/x/claim", data=b"{}", method="POST")
		with self.assertRaises(urllib.error.URLError):
			opener(post, timeout=30)
		self.assertEqual(len(calls), 1)
		self.assertIsNotNone(opener.context)

	def test_without_trouble_the_default_context_is_used(self):
		opener, calls = self.make([])
		opener(GET, timeout=30)
		self.assertEqual(calls, [None])


if __name__ == "__main__":
	unittest.main()
