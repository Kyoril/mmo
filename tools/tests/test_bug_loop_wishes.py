#!/usr/bin/env python3
# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""How the feedback loop treats wishes: proposals for the maintainer, and builds the maintainer
approved. Same fakes as the orchestrator tests."""

import os
import sys
import unittest
import urllib.error

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import test_bug_loop_orchestrator as base  # noqa: E402
from test_bug_loop_orchestrator import BUG, BUG_ID, claude, gitops, loop, loop_state  # noqa: E402

OLD, NEW, THIRD = ("65f0aa00bb11cc22dd33ee0" + digit for digit in "123")
ANSWER = {"title": "Eberragout", "description": "Ein Rezept beim Händler.", "size": "medium", "newArt": [], "newDataFields": False,
	"blockedBy": [], "existing": "Berufe", "concerns": "", "sameAs": None}


def wish(bug_id=OLD, created="2026-10-01T08:00:00Z", status="triaged", category="design_request", **fields):
	return dict(BUG, _id=bug_id, kind="wish", createdAt=created, status=status,
		triage={"category": category, "severity": "low", "component": "items", "summary": "Wants a recipe"}, **fields)


def http_error(code):
	return urllib.error.HTTPError("u", code, "x", {}, None)


class WishCase(unittest.TestCase):
	_make = base.LoopTests.make
	outcomes = base.LoopTests.outcomes
	LOGGED_OUT = base.LoopTests.LOGGED_OUT

	def make(self, *bugs, answer=ANSWER, **options):
		self._make(bugs=list(bugs) or [wish()], **options)
		self.api.supports_proposals = True
		self.runner.proposal = answer
		return self.loop

	def proposals(self):
		return [bug_id for bug_id, _ in self.api.proposals]

	def calls(self, kind):
		return self.runner.calls.count(kind)


class ProposalTests(WishCase):
	def test_the_oldest_wish_without_a_proposal_comes_first_one_per_poll(self):
		self.make(wish(NEW, "2026-10-05T08:00:00Z"), wish(OLD), wish(THIRD, proposal={"state": "ready", "title": "x"}))
		self.assertTrue(self.loop.poll_once())
		self.assertEqual(self.proposals(), [OLD])
		self.assertTrue(self.loop.poll_once())
		self.assertEqual(self.proposals(), [OLD, NEW])
		self.assertFalse(self.loop.poll_once())
		self.assertEqual(self.calls("proposal"), 2)
		stored = self.api.proposals[0][1]
		self.assertEqual(stored, dict({key: value for key, value in ANSWER.items() if key != "sameAs"}, state="ready"))
		self.assertEqual(self.api.bugs[OLD]["status"], "triaged")
		self.assertIn("proposed", self.outcomes())

	def test_it_reads_a_fresh_develop(self):
		self.make()
		self.loop.poll_once()
		self.assertEqual(self.worktree.prepares, 1)

	def test_nothing_is_proposed_while_a_fix_waits(self):
		self.make(wish(), dict(BUG))
		self.loop._fix = lambda bug_id: None  # stays queued
		self.loop.poll_once()
		self.assertEqual(self.proposals(), [])

	def test_nothing_is_proposed_without_claude_worktree_budget_or_cap(self):
		self.make()
		self.loop._claude_failed("Failed to authenticate")
		self.loop.poll_once()
		self.make()
		self.worktree.prepare_error = gitops.GitError("no network")
		self.assertFalse(self.loop.poll_once())
		self.assertFalse(self.loop.poll_once())
		self.assertEqual(self.worktree.prepares, 1)
		self.make(invocation_budget_per_day=0)
		self.loop.poll_once()
		self.make(proposal_cap_per_day=0)
		self.loop.poll_once()
		self.assertEqual(self.proposals(), [])
		self.assertEqual(self.calls("proposal"), 0)

	def test_the_cap_counts_per_day(self):
		self.make(wish(OLD), wish(NEW), proposal_cap_per_day=1)
		self.loop.poll_once()
		self.assertFalse(self.loop.poll_once())
		self.assertEqual(len(self.proposals()), 1)
		self.now = base.utc("2026-10-08 10:00")
		self.loop.poll_once()
		self.assertEqual(len(self.proposals()), 2)

	def test_an_api_without_proposals_costs_no_model_call_and_is_asked_once(self):
		self.make()
		self.api.supports_proposals = False
		self.assertFalse(self.loop.poll_once())
		self.assertFalse(self.loop.poll_once())
		self.assertEqual(self.calls("proposal"), 0)
		self.assertEqual(self.api.support_checks, 1)

	def test_an_unreachable_api_is_asked_again(self):
		self.make()
		self.api.supports_proposals = OSError("reset")
		self.assertFalse(self.loop.poll_once())
		self.api.supports_proposals = True
		self.loop.poll_once()
		self.assertEqual(self.proposals(), [OLD])

	def test_reports_the_filter_should_have_left_out_are_skipped(self):
		self.make(wish(OLD, proposal={"state": "failed"}), wish(NEW, category="defect"),
			wish(THIRD, decision={"action": "refix", "guidance": "x", "consumedAt": None}))
		self.api.ignores_proposal_filter = True
		self.loop._handle_decisions = lambda: False
		self.assertFalse(self.loop.poll_once())
		self.assertEqual(self.calls("proposal"), 0)

	def test_the_same_wish_joins_the_other_one(self):
		for other in (wish(NEW, proposal={"state": "ready", "title": "Ragout"}), wish(NEW, status="wontfix", category="declined"),
				wish(NEW, status="needs_decision", category="feature")):
			self.make(wish(OLD), other, answer=dict(ANSWER, sameAs=NEW))
			self.assertTrue(self.loop.poll_once())
			self.assertEqual(self.proposals(), [])
			self.assertEqual(self.api.bugs[OLD]["status"], "duplicate")
			self.assertEqual(self.api.bugs[OLD]["duplicateOf"], NEW)
			self.assertEqual(self.api.bugs[NEW]["status"], other["status"])
			self.assertIn("wish-duplicate", self.outcomes())

	def test_a_wish_that_was_shipped_or_is_no_wish_is_not_offered(self):
		self.make(wish(OLD), wish(NEW, status="resolved", category="feature"), wish(THIRD, status="wontfix", category="not_a_bug"))
		self.loop.poll_once()
		shown = dict(self.runner.inputs)["proposal"]
		for bug_id in (OLD, NEW, THIRD):
			self.assertNotIn(bug_id + " |", shown)

	def test_a_target_that_moved_on_meanwhile_is_no_answer(self):
		self.make(wish(OLD), wish(NEW, proposal={"state": "ready"}), answer=dict(ANSWER, sameAs=NEW))
		self.runner.on_proposal = lambda: self.api.bugs[NEW].update(status="resolved")
		self.loop.poll_once()
		self.assertEqual(self.api.bugs[OLD]["status"], "triaged")
		self.assertEqual(self.state.data["proposal_failures"], {OLD: 1})

	def test_two_failures_store_a_failed_proposal(self):
		for answer in (dict(ANSWER, size="huge"), claude.ClaudeError("claude timed out")):
			self.make(answer=answer)
			self.assertTrue(self.loop.poll_once())
			self.assertEqual(self.proposals(), [])
			self.assertTrue(self.loop.poll_once())
			self.assertEqual(self.api.proposals[0][1]["state"], "failed")
			self.assertTrue(self.api.proposals[0][1]["reason"])
			self.assertFalse(self.loop.poll_once())
			self.assertIn("proposal-failed", self.outcomes())

	def test_a_claude_outage_counts_nothing(self):
		self.make(answer=self.LOGGED_OUT)
		self.assertFalse(self.loop.poll_once())
		self.assertEqual(self.state.data["proposal_failures"], {})
		self.assertTrue(self.state.data["claude_down"])

	def test_an_answer_the_maintainer_was_faster_than_is_dropped(self):
		self.make()
		self.api.proposal_error = http_error(409)
		self.loop.poll_once()
		self.assertEqual(self.state.data["proposal_failures"], {})
		self.assertNotIn("proposed", self.outcomes())

	def test_an_answer_the_api_refuses_counts_as_a_failure(self):
		self.make()
		self.api.proposal_error = http_error(400)
		self.loop.poll_once()
		self.assertEqual(self.state.data["proposal_failures"], {OLD: 1})

	def test_a_broken_wish_does_not_block_the_others(self):
		self.make(wish(OLD), wish(NEW, "2026-10-05T08:00:00Z"))
		self.api.show_errors[OLD] = RuntimeError("unreadable")
		for _ in range(3):
			self.loop.poll_once()
		self.assertIn(NEW, self.proposals())

	def test_a_dry_run_journals_each_wish_once(self):
		self.make(dry_run=True)
		self.loop.poll_once()
		self.assertFalse(self.loop.poll_once())
		self.assertEqual(self.calls("proposal"), 1)
		self.assertEqual(self.api.proposals, [])
		with open(os.path.join(self.artifacts, "journal.jsonl"), encoding="utf-8") as handle:
			self.assertIn('"action": "proposal"', handle.read())

	def test_the_maintainer_hears_of_a_proposal(self):
		self.make()
		self.loop.poll_once()
		self.assertEqual(sum("Proposal ready" in message and "Eberragout" in message for message in self.notifier.messages), 1)
		self.make(notify_status_changes=False)
		self.loop.poll_once()
		self.assertEqual(self.notifier.messages, [])


	def test_the_summary_counts_wishes_apart_from_parked_work(self):
		self.make(wish(OLD, proposal={"state": "ready", "title": "x"}), wish(NEW, status="pr_open", category="feature"))
		self.loop._send_daily_summary({"day": "2026-10-06", "outcomes": [{"bug": OLD, "outcome": "proposed"}]})
		self.assertIn("proposals written 1", self.notifier.messages[-1])
		self.assertIn("1 parked, 1 wishes", self.notifier.messages[-1])


class ApprovalTests(WishCase):
	TEXT = "Ein Rezept beim Händler."

	def approved(self, *others, **options):
		self.make(wish(BUG_ID, decision={"action": "implement", "guidance": self.TEXT, "decidedAt": "t", "consumedAt": None},
			proposal={"state": "ready", "title": "x"}), *others, **options)

	def pending(self, bug_id=BUG_ID):
		decision = self.api.bugs[bug_id].get("decision")
		return bool(decision) and not decision["consumedAt"]

	def test_a_build_waits_for_queued_fixes(self):
		self.approved()
		self.state.enqueue_fix(NEW, "high", "")
		self.loop._fix = lambda bug_id, **kwargs: None
		self.loop.poll_once()
		self.assertTrue(self.pending())
		self.state.drop_fix(NEW)
		del self.loop._fix
		self.loop.poll_once()
		self.assertFalse(self.pending())
		self.assertEqual(self.api.bugs[BUG_ID]["status"], "pr_open")

	def test_a_build_waits_for_an_emergency(self):
		self.approved()
		self.loop.github = object()
		self.loop._watch_ci = self.loop._check_pending_ci = lambda now: None
		self.loop._emergency_fix = lambda: None
		self.loop._emergency_due = lambda: True
		self.loop.poll_once()
		self.assertTrue(self.pending())

	def test_other_decisions_do_not_wait_and_are_not_hidden(self):
		self.make(wish(OLD, status="pr_open", category="defect",
			decision={"action": "discard", "guidance": "", "decidedAt": "t", "consumedAt": None}))
		self.state.enqueue_fix(NEW, "high", "")
		self.loop._fix = lambda bug_id, **kwargs: None
		self.loop.poll_once()
		self.assertEqual(self.api.bugs[OLD]["status"], "wontfix")
		self.assertEqual([entry["limit"] for entry in self.api.lists if entry["decision_pending"]], [100])

	def test_a_build_cut_off_by_a_logout_keeps_its_approval(self):
		self.approved()
		self.runner.on_fix = lambda: setattr(self.runner, "down", self.LOGGED_OUT)
		self.loop.poll_once()
		bug = self.api.bugs[BUG_ID]
		self.assertEqual((bug["status"], bug["triage"]["category"], bug["claimedBy"]), ("triaged", "design_request", None))
		self.assertTrue(self.pending())
		self.assertEqual(self.state.data["deferred_decisions"], [])
		# Back again: built once.
		self.runner.down = None
		self.runner.on_fix = None
		self.now += base.datetime.timedelta(minutes=self.loop.config.claude_retry_minutes + 1)
		self.loop.poll_once()
		self.loop.poll_once()
		self.assertEqual(self.calls("fix"), 2)
		self.assertEqual(self.api.bugs[BUG_ID]["status"], "pr_open")

	def test_an_older_api_still_gets_the_build_replayed(self):
		for error in (None, http_error(409)):
			self.approved()
			self.api.ignores_pending_again = True
			if error:
				self.api.update_errors.append((lambda bug_id, fields: fields.get("decisionConsumed") is False, error))
			self.runner.down = self.LOGGED_OUT
			self.loop._claude_ready = lambda now: True
			self.loop.poll_once()
			self.assertEqual(self.api.bugs[BUG_ID]["status"], "triaged")
			self.assertEqual(self.state.data["deferred_decisions"], [{"bug": BUG_ID, "action": "implement", "guidance": self.TEXT}])

	def test_a_failed_build_waits_for_a_new_answer(self):
		self.approved(fix=dict(base.GOOD_FIX, outcome="no_root_cause"))
		self.loop.poll_once()
		self.assertEqual(self.api.bugs[BUG_ID]["triage"]["category"], "design_request")
		self.assertFalse(self.pending())
		self.assertEqual(self.proposals(), [])

	def test_a_worktree_that_cannot_be_prepared_keeps_the_approval(self):
		self.approved()
		self.worktree.prepare_error = gitops.GitError("no network")
		self.loop.poll_once()
		self.loop.poll_once()
		self.assertTrue(self.pending())
		self.assertEqual(self.worktree.prepares, 1)
		self.assertEqual(self.api.bugs[BUG_ID]["triage"]["category"], "design_request")

	def test_the_whole_approved_text_is_recovered(self):
		whole = "Langer Text. " * 200
		history = [{"actor": "maintainer", "change": "decision: implement: " + whole[:1800]}]
		self.make(wish(BUG_ID, category="feature", status="pr_open", featureDescription=whole, history=history))
		self.loop._recover_feature(BUG_ID)
		self.assertEqual(self.state.feature_description(BUG_ID), whole)
		self.make(wish(BUG_ID, category="feature", status="pr_open", history=history))
		self.loop._recover_feature(BUG_ID)
		self.assertEqual(self.state.feature_description(BUG_ID), whole[:1800].strip())

	def test_a_replay_request_uses_the_whole_text(self):
		whole = "Langer Text. " * 200
		self.make(wish(BUG_ID, featureDescription=whole, proposal={"state": "ready"},
			history=[{"actor": "maintainer", "change": "decision: implement: " + whole[:1800]}]))
		loop.request_replay(self.artifacts, BUG_ID)
		self.loop.poll_once()
		self.assertIn(whole, dict(self.runner.inputs)["fix"])



PROTO = "src/shared/proto_data/items.proto"


class DataFieldTests(WishCase):
	"""An approved wish may add to the game data schema; anything else there never reaches the maintainer as shippable."""

	def approved(self, *results, action="implement", category="design_request", status="triaged", **options):
		"""`results`: what the schema check says about each build in turn."""
		changes = base.BENIGN_CHANGES + [base.guard.FileChange(PROTO, 1, 0, False)]
		diff = base.BENIGN_DIFF + "diff --git a/{0} b/{0}\n--- a/{0}\n+++ b/{0}\n@@ -40,0 +41 @@ message ItemEntry\n+\toptional uint32 dye = 90;\n".format(PROTO)
		self.make(wish(BUG_ID, status=status, category=category, proposal={"state": "ready", "title": "x"}, featureDescription="Dyes.",
			decision={"action": action, "guidance": "Dyes.", "decidedAt": "t", "consumedAt": None}), changes=changes, diff=diff, **options)
		self.results = list(results)
		patcher = base.mock.patch.object(loop.proto_additions, "check", lambda before, after, protoc: self.results.pop(0))
		patcher.start()
		self.addCleanup(patcher.stop)

	ADDED = (["ItemEntry.dye = 90 (optional uint32)"], [])
	BROKEN = ([], ["ItemEntry.name = 2 was removed or renumbered"])

	def bug(self):
		bug = self.api.bugs[BUG_ID]
		return bug["status"], bug["triage"]["category"], bug.get("prUrl")

	def test_an_addition_parks_and_is_named(self):
		self.approved(self.ADDED)
		self.loop.poll_once()
		self.assertEqual(self.bug(), ("pr_open", "feature", "branch:" + base.BRANCH))
		self.assertIn("adds data fields: ItemEntry.dye = 90", self.api.notes(BUG_ID)[-1])
		self.assertNotIn("protected path", self.api.notes(BUG_ID)[-1])

	def test_a_violation_is_repaired_by_the_loop(self):
		self.approved(self.BROKEN, self.ADDED, self_correct_rounds=2)
		self.worktree.branch_heads[base.BRANCH] = "head1"
		self.runner.on_fix = lambda: (setattr(self.worktree, "head_", "head2"), self.worktree.branch_heads.update({base.BRANCH: "head2"})) \
			if self.calls("fix") == 2 else None
		self.loop.poll_once()
		self.assertEqual(self.calls("fix"), 2)
		self.assertIn("was removed or renumbered", self.runner.inputs[1][1])
		self.assertEqual(self.calls("review"), 1)
		self.assertEqual(self.bug(), ("pr_open", "feature", "branch:" + base.BRANCH))
		self.assertFalse(any(fields.get("status") == "pr_open" for _, fields in self.api.updates[:-1]))

	def test_a_violation_that_stays_goes_back_unbuilt(self):
		self.approved(self.BROKEN)
		self.loop.poll_once()
		self.assertEqual(self.bug(), ("triaged", "design_request", ""))
		self.assertIn("was removed or renumbered", self.api.notes(BUG_ID)[-1])
		self.assertEqual(self.api.review_diffs, [])
		self.assertEqual(self.calls("review"), 0)

	def test_a_repair_round_that_fails_offers_no_branch(self):
		self.approved(self.BROKEN, self_correct_rounds=2)
		self.worktree.branch_heads[base.BRANCH] = "head1"
		self.loop.poll_once()  # the second round leaves no new commit
		self.assertEqual(self.calls("fix"), 2)
		self.assertEqual(self.bug(), ("triaged", "design_request", ""))

	def test_a_refix_that_breaks_the_schema_offers_no_branch(self):
		self.approved(self.BROKEN, action="refix", category="feature", status="pr_open")
		self.worktree.branch_heads[base.BRANCH] = "head0"
		self.runner.on_fix = lambda: (setattr(self.worktree, "head_", "head1"), self.worktree.branch_heads.update({base.BRANCH: "head1"}))
		self.loop.poll_once()
		self.assertEqual(self.bug(), ("triaged", "design_request", ""))

	def outage_in_the_repair_round(self):
		"""A refix breaks the schema and Claude goes down in the repair round; the API only takes back an implement."""
		self.approved(self.BROKEN, self.ADDED, action="refix", category="feature", status="pr_open", self_correct_rounds=2)
		self.worktree.branch_heads[base.BRANCH] = "head0"

		def on_fix():
			head = "head{}".format(self.calls("fix"))
			self.worktree.head_ = head
			self.worktree.branch_heads[base.BRANCH] = head
			if self.calls("fix") == 1:
				self.runner.down = self.LOGGED_OUT
				self.state.set_ship_mandate(BUG_ID, [PROTO, base.FIX_PATH, base.TEST_PATH], [], self.now)
		self.runner.on_fix = on_fix
		self.api.update_errors.append((lambda _, fields: fields.get("decisionConsumed") is False, http_error(409)))
		self.loop.poll_once()
		self.assertEqual(self.bug()[:2], ("triaged", "design_request"))

	def claude_returns(self):
		self.runner.down = None
		self.now += base.datetime.timedelta(minutes=self.loop.config.claude_retry_minutes + 1)
		self.loop.poll_once()

	def test_a_wish_declined_while_its_build_waits_is_not_built(self):
		self.outage_in_the_repair_round()
		self.api.bugs[BUG_ID].update(status="wontfix", decision=None, triage={"category": "declined"})
		self.claude_returns()
		self.assertEqual(self.calls("fix"), 1)
		self.assertEqual(self.bug()[:2], ("wontfix", "declined"))

	def test_a_build_that_waits_for_claude_is_made_up_for_without_an_answer(self):
		self.outage_in_the_repair_round()
		self.claude_returns()
		self.assertEqual(self.calls("fix"), 2)
		self.assertEqual(self.bug()[:2], ("pr_open", "feature"))

	def test_the_wish_stays_claimed_between_the_repair_rounds(self):
		self.approved(self.BROKEN, self_correct_rounds=2)
		self.worktree.branch_heads[base.BRANCH] = "head1"
		seen = []
		prepare = self.worktree.prepare
		self.worktree.prepare = lambda: (seen.append((self.api.bugs[BUG_ID]["status"], self.api.bugs[BUG_ID].get("prUrl"))), prepare())[1]
		self.loop.poll_once()
		self.assertEqual(seen[1], ("in_progress", ""))

	def test_a_repair_round_that_cannot_start_leaves_an_unanswered_wish(self):
		self.approved(self.BROKEN, action="refix", category="feature", status="pr_open", self_correct_rounds=2)
		self.worktree.branch_heads[base.BRANCH] = "head0"

		def on_fix():
			self.worktree.head_ = self.worktree.branch_heads[base.BRANCH] = "head1"
			self.worktree.prepare_error = gitops.GitError("no network")
		self.runner.on_fix = on_fix
		self.loop.poll_once()
		self.assertEqual(self.bug(), ("triaged", "design_request", ""))

	def test_the_client_schemas_are_checked_like_the_game_data_schemas(self):
		self.approved(self.BROKEN)
		path = "src/shared/client_data/items.proto"
		self.worktree.changes_ = base.BENIGN_CHANGES + [base.guard.FileChange(path, 1, 0, False)]
		self.worktree.diff = self.worktree.diff.replace(PROTO, path)
		self.loop.poll_once()
		self.assertEqual(self.bug(), ("triaged", "design_request", ""))

	def test_a_bug_fix_may_not_touch_the_schema(self):
		self.approved(self.ADDED)
		self.api.bugs[BUG_ID].update(status="new", triage=None, decision=None)
		self.loop.poll_once()
		self.assertIn(PROTO + ": protected path", self.api.notes(BUG_ID)[-1])
		self.assertEqual(self.results, [self.ADDED])


if __name__ == "__main__":
	unittest.main()
