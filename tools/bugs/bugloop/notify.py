# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Discord notifications of the feedback loop. Delivery is best effort: a failure is logged by its
exception class only (never the webhook URL) and never stops the loop."""

import datetime
import json
import urllib.request

LIMIT = 2000
USER_AGENT = "mmo-bug-loop/1"


class Notifier:
	def __init__(self, webhook_url, ui_url="", log=print, opener=urllib.request.urlopen):
		self.webhook_url = webhook_url or ""
		self.ui_url = (ui_url or "").rstrip("/")
		self.log = log
		self.opener = opener

	@property
	def enabled(self):
		return bool(self.webhook_url)

	def bug_link(self, bug_id):
		return "{}/bugs/{}".format(self.ui_url, bug_id) if self.ui_url else "bug " + bug_id

	def send(self, text):
		if not self.enabled:
			return False
		if len(text) > LIMIT:
			text = text[:LIMIT - 1] + "…"
		try:
			# Summaries derive from player reports: never let them ping anyone.
			data = json.dumps({"content": text, "allowed_mentions": {"parse": []}}).encode("utf-8")
			request = urllib.request.Request(self.webhook_url, data=data, method="POST")
			request.add_header("Content-Type", "application/json")
			# Discord's Cloudflare front rejects urllib's default agent.
			request.add_header("User-Agent", USER_AGENT)
			with self.opener(request, timeout=10) as response:
				response.read()
			return True
		except Exception as error:  # a notification must never stop the loop
			try:
				self.log("notification failed: {}".format(type(error).__name__))
			except Exception:
				pass
			return False


def design_question_message(notifier, bug_id, summary, question, branch):
	return "**Design decision needed** — {}\n{}\n**Question:** {}\nBranch: `{}`".format(
		notifier.bug_link(bug_id), summary[:200], question[:900], branch)


def breaker_message(reason):
	return "**Feedback loop circuit breaker tripped** — auto-shipping stopped: {}".format(reason[:500])


def breaker_cleared_message(reason):
	return "**Feedback loop circuit breaker cleared** — auto-shipping resumes: {}".format(reason[:500])


def shipped_message(notifier, bug_id, commit, by_maintainer):
	return "Shipped {} in `{}`{}".format(notifier.bug_link(bug_id), commit[:8], " (maintainer decision)" if by_maintainer else "")


def refix_limit_message(notifier, bug_id, limit):
	return "**Refix limit reached** — {} had {} guided refixes; finish it by hand.".format(notifier.bug_link(bug_id), limit)


def feature_ready_message(notifier, bug_id, summary, branch):
	return "**Feature ready for review** — {}\n{}\nBranch: `{}`".format(notifier.bug_link(bug_id), summary[:200], branch)


def proposal_ready_message(notifier, bug_id, title, size):
	return "**Proposal ready** — {}\n{} (size: {})".format(notifier.bug_link(bug_id), title[:200], size)


def ci_red_message(notifier, ticket, workflow, step, run_url):
	return "**develop is red** — {} failed{} ({})\nEmergency ticket: {}\nAuto-shipping is paused.".format(
		workflow, " in step `{}`".format(step) if step else "", run_url, notifier.bug_link(ticket))


def emergency_shipped_message(notifier, ticket, commit):
	return "**Emergency fix shipped** — {} in `{}`; waiting for CI on develop".format(notifier.bug_link(ticket), commit[:8])


def emergency_needs_you_message(notifier, ticket, reason):
	return "**Emergency fix needs you** — {}: {}".format(notifier.bug_link(ticket), reason[:500])


def worktree_down_message(minutes, error):
	return "**Feedback loop stalled** — the fix worktree has not reached origin/develop for {} minutes; fixes wait (no attempts are used): {}".format(
		minutes, error[-500:])


def worktree_up_message():
	return "**Feedback loop resumed** — the fix worktree works again"


def claude_down_message(error):
	return ("**Feedback loop paused** — Claude cannot run on the loop machine, so triage, fixes, refixes and "
		"features wait (no attempt, no decision is used up): {}. If the login expired, run `claude` and "
		"`/login` as the user the scheduled task runs as.".format(error[-400:]))


def claude_up_message():
	return "**Feedback loop resumed** — Claude runs again; waiting decisions and fixes go ahead"


def _duration(previous, now):
	try:
		seconds = max(0, int((now - datetime.datetime.fromisoformat(previous.get("since"))).total_seconds()))
	except (TypeError, ValueError):
		return ""
	if seconds < 7200:
		return "{} min".format(seconds // 60)
	return "{:.1f} h".format(seconds / 3600)


def mode_message(name, previous, now, queue, reason, poll_minutes):
	"""The loop changed between busy, idle, holding and paused. `previous` is the mode it left; leaving
	busy reports what that stretch finished."""
	if name == "busy":
		return "**Feedback loop busy** — {} bug(s) queued; working through them without waiting".format(queue)
	if name == "paused":
		return "**Feedback loop paused** — {}; {} bug(s) wait".format(reason, queue)
	if name == "holding":
		text = "**Feedback loop holding** — the fix queue is empty, but {}".format(reason)
	else:
		text = "**Feedback loop idle** — the fix queue is empty; polling for new reports every {} min".format(poll_minutes)
	counts = previous.get("counts") or {}
	if previous.get("name") == "busy" and counts:
		shipped = counts.get("shipped", 0) + counts.get("shipped-by-maintainer", 0)
		done = ["shipped {}".format(shipped), "parked {}".format(counts.get("parked", 0)),
			"needs-info {}".format(counts.get("needs-info", 0))]
		duration = _duration(previous, now)
		text += "\nThis busy stretch{}: {}".format(" ({})".format(duration) if duration else "", ", ".join(done))
	return text


def ci_green_message(workflow_names):
	return "**develop is green again** ({}) — auto-shipping resumes".format(", ".join(workflow_names))


# Outcomes that change a bug's status, as the label of a status message. An outcome missing here
# is announced by its raw name.
STATUS_LABELS = {
	"queued": "Triaged, queued for an automated fix",
	"fix-started": "Fix started",
	"refix-started": "Guided refix started",
	"implement-started": "Feature implementation started",
	"parked": "Parked for review",
	"ship-queued": "Fix ready, ships after the freeze window",
	"needs-info": "Needs info, waiting for the maintainer",
	"duplicate": "Duplicate",
	"abuse": "Flagged as abuse (wontfix)",
	"wontfix-not-a-bug": "Won't fix: not a bug",
	"wontfix-no-basis": "Won't fix: nothing in the project defines the expected behaviour",
	"design-request": "Wish noted, gets a proposal",
	"proposed": "Proposal ready",
	"proposal-failed": "No proposal: the loop could not write one, the wish waits for you",
	"wish-duplicate": "Same wish as another one",
	"discarded": "Discarded by maintainer",
	"merged-by-user": "Resolved: merged by hand",
	"interrupted": "Interrupted while fixing, released",
	"loop-error": "Feedback loop error, needs a human",
	"triage-invalid": "Triage failed twice, needs a human",
	"claimed-elsewhere": "Claimed elsewhere, skipped",
	"refix-without-guidance": "Refix refused: no guidance; decide again",
	"implement-without-description": "Implement refused: no description; decide again",
	"implement-without-artifacts": "Implement refused: triage artifacts missing",
}


def status_message(notifier, bug_id, outcome, summary, details):
	"""One line per status change. `details` are the outcome's recorded details; only fields
	safe to post are used (never the reporter's account)."""
	label = STATUS_LABELS.get(outcome, outcome)
	extra = []
	if details.get("severity"):
		extra.append("severity {}".format(details["severity"]))
	if details.get("of"):
		extra.append("of " + notifier.bug_link(str(details["of"])))
	if details.get("reason"):
		extra.append(str(details["reason"])[:300])
	if details.get("reasons"):
		extra.append("; ".join(str(reason) for reason in details["reasons"][:3])[:600])
	if details.get("commit"):
		extra.append("in `{}`".format(str(details["commit"])[:8]))
	if details.get("branch"):
		extra.append("branch `{}`".format(details["branch"]))
	lines = ["**{}** — {}".format(label, notifier.bug_link(bug_id))]
	if extra:
		lines.append(" · ".join(extra))
	if summary:
		lines.append("> " + summary[:200].replace("\n", " "))
	return "\n".join(lines)


def daily_summary(data, budget, waiting, needs_info=None, wishes=None):
	"""`waiting` counts parked bugs without a decision, `needs_info` the bugs the loop gave up on,
	`wishes` the wishes with a proposal and no answer; each is None when the API could not be asked."""
	counts = {}
	for entry in data.get("outcomes", []):
		counts[entry.get("outcome")] = counts.get(entry.get("outcome"), 0) + 1
	shipped = counts.get("shipped", 0) + counts.get("shipped-by-maintainer", 0)
	lines = [
		"**Feedback loop summary for {}**".format(data.get("day", "?")),
		"shipped {}, parked {}, needs-info {}, abuse flags {}, discarded {}".format(
			shipped, counts.get("parked", 0), counts.get("needs-info", 0), counts.get("abuse", 0), counts.get("discarded", 0)),
		"proposals written {}".format(counts.get("proposed", 0)),
		"Claude invocations: {} of {}".format(data.get("invocations", 0), budget),
	]
	waiting_parts = []
	if waiting is not None:
		waiting_parts.append("{} parked".format(waiting))
	if wishes is not None:
		waiting_parts.append("{} wishes".format(wishes))
	if needs_info is not None:
		waiting_parts.append("{} needs-info".format(needs_info))
	if waiting_parts:
		lines.append("waiting for a decision: " + ", ".join(waiting_parts))
	for entry in [entry for entry in data.get("outcomes", []) if entry.get("outcome") in ("parked", "needs-info")][:10]:
		if entry.get("outcome") == "parked":
			reason = (entry.get("reasons") or ["?"])[0]
		else:
			reason = "needs-info: " + str(entry.get("reason") or "?")
		lines.append("- {}: {}".format(str(entry.get("bug", ""))[-8:], str(reason)[:120]))
	return "\n".join(lines)
