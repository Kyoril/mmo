# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Validation of what the Claude stages return: the triage verdict, the fixer's FIX.json and
the reviewer's answer. Everything here is untrusted model output until it passes."""

import json
import re

CATEGORIES = ("defect", "content_data", "ui", "design_request", "not_a_bug", "abuse_suspected", "duplicate")
FIXABLE = ("defect", "content_data", "ui")
SEVERITIES = ("critical", "high", "medium", "low")
OPEN_STATUSES = ("new", "triaged", "in_progress", "pr_open")
FIX_OUTCOMES = ("fixed", "no_root_cause", "no_project_basis", "not_reproducible")
PROPOSAL_SIZES = ("small", "medium", "large")
# What the loop may not change; a wish that needs one of these is built by hand.
PROTECTED_AREAS = ("database", "network", "login", "other")
CONFIDENCES = ("high", "medium", "low")

_SUITE = re.compile(r"[a-z0-9_]+_tests")
_SCENARIO = re.compile(r"[A-Za-z0-9_][A-Za-z0-9_\-]*")
# A Catch2 test spec, passed as one argv entry: it must never look like an option.
_FILTER = re.compile(r"[^\-\s][^\r\n]*")


class VerdictError(ValueError):
	pass


def _text(obj, key):
	value = obj.get(key)
	if not isinstance(value, str) or not value.strip():
		raise VerdictError("missing or empty " + key)
	return value


def parse_verdict(verdict, known_ids=()):
	"""Validates a triage verdict. duplicate_of must name one of the open bugs the triage was
	shown, so a verdict cannot link an arbitrary bug."""
	if not isinstance(verdict, dict):
		raise VerdictError("verdict is not an object")
	category = verdict.get("category")
	if category not in CATEGORIES:
		raise VerdictError("invalid category {!r}".format(category))
	if verdict.get("severity") not in SEVERITIES:
		raise VerdictError("invalid severity {!r}".format(verdict.get("severity")))
	for key in ("component", "observed", "expected_claim", "reasoning"):
		_text(verdict, key)
	if category == "abuse_suspected":
		_text(verdict, "abuse_evidence")
	if category == "duplicate" and verdict.get("duplicate_of") not in known_ids:
		raise VerdictError("duplicate_of {!r} is not an open bug on this subject".format(verdict.get("duplicate_of")))
	return verdict


def _limited(obj, key, low, high):
	value = obj.get(key)
	if not isinstance(value, str) or len(value.strip()) < low or len(value) > high:
		raise VerdictError("{} must be a text of {} to {} characters".format(key, low, high))


def _cut(text, limit):
	return text if len(text) <= limit else text[:limit - 1] + "…"


def parse_proposal(answer, known_ids=()):
	"""Validates what the proposal stage says about a wish. The limits are the bug API's. `sameAs`
	must name one of the wishes the stage was shown; the texts do not matter then."""
	if not isinstance(answer, dict):
		raise VerdictError("proposal is not an object")
	if "sameAs" not in answer:
		raise VerdictError("missing sameAs")
	same = answer["sameAs"]
	if same is not None:
		if same not in known_ids:
			raise VerdictError("sameAs {!r} is not one of the known wishes".format(same)[:200])
		return answer
	_limited(answer, "title", 1, 120)
	_limited(answer, "description", 1, 4000)
	for key in ("existing", "concerns"):
		if not isinstance(answer.get(key), str):
			raise VerdictError("{} must be a text".format(key))
		answer[key] = _cut(answer[key], 1000)  # notes, not the order: too long is no reason to lose the proposal
	if answer.get("size") not in PROPOSAL_SIZES:
		raise VerdictError("invalid size {!r}".format(answer.get("size"))[:200])
	art = answer.get("newArt")
	if not isinstance(art, list) or len(art) > 10:
		raise VerdictError("newArt must be a list of at most 10 entries")
	for index in range(len(art)):
		_limited({"newArt entry": art[index]}, "newArt entry", 1, 200)
	if not isinstance(answer.get("newDataFields"), bool):
		raise VerdictError("newDataFields must be a boolean")
	areas = answer.get("blockedBy")
	if not isinstance(areas, list) or any(area not in PROTECTED_AREAS for area in areas):
		raise VerdictError("invalid blockedBy {!r}".format(areas)[:200])
	return answer


def _optional_text(obj, key, limit):
	value = obj.get(key)
	if not isinstance(value, str):
		raise VerdictError("{} must be a text".format(key))
	return _cut(value.strip(), limit)


def _parse_order(order):
	if not isinstance(order, dict):
		raise VerdictError("an order is not an object")
	return dict(order, title=_optional_text(order, "title", 120))


def parse_pictures(answer):
	"""Validates the shape of the picture orders; whether each can be carried out is for pictures.check_order. Either orders
	or a reason why there is nothing to see. A text that is too long is cut, not a reason to lose the pictures."""
	if not isinstance(answer, dict):
		raise VerdictError("the picture orders are not an object")
	orders, nothing = answer.get("orders"), _optional_text(answer, "nothing", 900)
	if not isinstance(orders, list) or len(orders) > 3:
		raise VerdictError("orders must be a list of at most 3 entries")
	if not orders and not nothing:
		raise VerdictError("neither orders nor a reason for none")
	return {"orders": [_parse_order(order) for order in orders], "nothing": "" if orders else nothing}


def parse_look(answer, indices):
	"""Validates the judgement of the pictures: exactly one entry for each of `indices`."""
	looks = answer.get("pictures") if isinstance(answer, dict) else None
	if not isinstance(looks, list) or any(not isinstance(look, dict) for look in looks):
		raise VerdictError("pictures must be a list of objects")
	if sorted(str(look.get("index")) for look in looks) != sorted(str(index) for index in indices):
		raise VerdictError("one judgement per picture expected")
	result = []
	for look in looks:
		if look.get("verdict") not in ("good", "reframe", "drop"):
			raise VerdictError("invalid verdict {!r}".format(look.get("verdict"))[:200])
		result.append({"index": int(look["index"]), "verdict": look["verdict"],
			"order": _parse_order(look.get("order")) if look["verdict"] == "reframe" else None,
			"reason": _optional_text(look, "reason", 300), "remark": _optional_text(look, "remark", 300)})
	return result


def parse_fix(fix):
	"""Validates FIX.json. The regression test is described, never given as a command line:
	the orchestrator builds the command itself."""
	if not isinstance(fix, dict):
		raise VerdictError("FIX.json is not an object")
	outcome = fix.get("outcome")
	if outcome not in FIX_OUTCOMES:
		raise VerdictError("invalid outcome {!r}".format(outcome))
	if fix.get("confidence") not in CONFIDENCES:
		raise VerdictError("invalid confidence {!r}".format(fix.get("confidence")))
	_text(fix, "root_cause")
	if not isinstance(fix.get("data_only"), bool):
		raise VerdictError("data_only must be a boolean")
	if outcome != "fixed":
		return fix
	_text(fix, "expected_source")
	test = fix.get("regression_test")
	if not isinstance(test, dict):
		raise VerdictError("regression_test must be an object")
	kind = test.get("kind")
	if kind == "unit":
		suite = test.get("suite")
		if not isinstance(suite, str):
			raise VerdictError("unit test suite must be a string")
		if not _SUITE.fullmatch(suite):
			raise VerdictError("unit test suite must look like <library>_tests")
		filter_val = test.get("filter")
		if filter_val is not None:
			if not isinstance(filter_val, str):
				raise VerdictError("unit test filter must be a string")
			if not _FILTER.fullmatch(filter_val):
				raise VerdictError("invalid unit test filter")
	elif kind == "e2e":
		if not _SCENARIO.fullmatch(str(test.get("scenario", ""))):
			raise VerdictError("invalid e2e scenario name")
	elif kind == "none":
		if not fix["data_only"]:
			raise VerdictError("only data-only fixes may come without a regression test")
	else:
		raise VerdictError("invalid regression_test kind {!r}".format(kind))
	return fix


def load_fix(path):
	try:
		with open(path, "r", encoding="utf-8-sig") as handle:
			fix = json.load(handle)
	except (OSError, ValueError) as error:
		raise VerdictError("cannot read FIX.json: {}".format(error))
	return parse_fix(fix)


def design_question(review):
	question = review.get("design_question") if isinstance(review, dict) else None
	return question.strip() if isinstance(question, str) else ""


def open_design_question(review):
	"""The reviewer's design question, or "" when there is none or the reviewer recommends the answer
	the diff already implements: the loop then follows the recommendation (maintainer, 2026-12-30)."""
	question = design_question(review)
	settled = question and review.get("design_ship_as_is") is True and str(review.get("design_recommendation") or "").strip()
	return "" if settled else question


def review_blockers(review):
	"""Reasons the reviewer's answer forbids auto-ship. A missing or malformed answer blocks."""
	if not isinstance(review, dict):
		return ["review unavailable: no answer"]
	if "error" in review:
		return ["review unavailable: " + str(review["error"])[:300]]
	reasons = []
	if review.get("fixes_symptom") is not True:
		reasons.append("review: the diff does not fix the stated symptom")
	if review.get("expected_source_supported") is not True:
		reasons.append("review: the cited expected source does not support the change")
	if review.get("reduces_security") is not False:
		reasons.append("review: the diff reduces a security, permission or integrity property")
	if review.get("out_of_scope_changes") is not False:
		reasons.append("review: the diff changes behaviour beyond the stated bug")
	question = open_design_question(review)
	if question and review.get("design_ship_as_is") is False and str(review.get("design_recommendation") or "").strip():
		# Not "design question": the fixer can build the recommendation in a self-correction round.
		reasons.append("review: build the recommended answer instead: {} (question: {})".format(
			str(review["design_recommendation"]).strip()[:300], question[:300]))
	elif question:
		reasons.append("review: design question: " + question[:300])
	if review.get("guidance_followed") is False:
		reasons.append("review: the maintainer guidance was not followed")
	blocking_issues = review.get("blocking_issues")
	if blocking_issues is not None and not isinstance(blocking_issues, list):
		reasons.append("review: malformed blocking_issues")
	else:
		for issue in blocking_issues or []:
			reasons.append("review: " + str(issue)[:300])
	return reasons
