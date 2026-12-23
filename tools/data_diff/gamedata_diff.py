# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Compares two versions of the game data and writes the difference as text."""

from gamedata_facts import CATALOGS, Look, Names, Parts, Table, Text, facts_of

# The same change on at least this many entries is written once, with their names.
GROUP_FROM = 3
TEXT_LIMIT = 160


def _short(text, limit=TEXT_LIMIT):
	text = " ".join(text.split())
	return text if len(text) <= limit else text[:limit - 3].rstrip() + "..."


def _change(label, old, new):
	"""One readable line for a fact that differs, None on the side that lacks it."""
	sample = new if new is not None else old
	if isinstance(sample, Names):
		parts = []
		for word, names in (("added", set(new or ()) - set(old or ())), ("removed", set(old or ()) - set(new or ()))):
			if names:
				parts.append("{} {}".format(word, ", ".join(sorted(names))))
		return "{}: {}".format(label, "; ".join(parts))
	if isinstance(sample, Table):
		old, new = old or {}, new or {}
		parts = []
		for word, names, table in (("added", [name for name in new if name not in old], new), ("removed", [name for name in old if name not in new], None)):
			if names:
				parts.append("{} {}".format(word, ", ".join("{} ({})".format(name, table[name]) if table else name for name in names)))
		parts += ["{} {} -> {}".format(name, old[name], new[name]) for name in new if name in old and old[name] != new[name]]
		return "{}: {}".format(label, "; ".join(parts))
	if isinstance(sample, Parts):
		if old is not None and new is not None:
			gone, come = [part for part in old if part not in new], [part for part in new if part not in old]
			return "{}: {} -> {}".format(label, ", ".join(gone) or "(nothing)", ", ".join(come) or "(nothing)")
		return "{}: {} ({})".format(label, ", ".join(sample), "removed" if new is None else "new")
	if isinstance(sample, Look):
		return label + " changed"
	if isinstance(sample, Text):
		return "{} reworded: \"{}\"".format(label, _short(new)) if new else label + " removed"
	if old is None:
		return "{}: {} (new)".format(label, new)
	if new is None:
		return "{}: {} (removed)".format(label, old)
	return "{}: {} -> {}".format(label, old, new)


def _facts_line(facts):
	parts = []
	for label, value in facts.items():
		if label == "Name" or isinstance(value, Look) or value in ("none", "0c"):
			continue
		if isinstance(value, Text):
			parts.append("{}: \"{}\"".format(label, _short(value)))
		elif isinstance(value, Table):
			parts.append("{}: {}".format(label, ", ".join("{} ({})".format(*row) for row in value.items())))
		else:
			parts.append("{}: {}".format(label, ", ".join(value) if isinstance(value, tuple) else value))
	return "; ".join(parts)


def compare_catalog(old, new, stem):
	"""{"added": [(name, facts line)], "removed": [name], "changed": [(name, [change])],
	"internal": [name]} of one catalog between two Worlds."""
	before, after = old.entries(stem), new.entries(stem)
	result = {"added": [], "removed": [], "changed": [], "internal": []}
	for key in sorted(set(before) | set(after)):
		if key not in before:
			result["added"].append((new.title(stem, key), _facts_line(facts_of(new, stem, after[key]))))
		elif key not in after:
			result["removed"].append(old.title(stem, key))
		else:
			# An entry whose own data is equal did not change, also when something it names was
			# renamed: otherwise a renamed attribute would list every item that has it.
			if before[key].SerializeToString(deterministic=True) == after[key].SerializeToString(deterministic=True):
				continue
			was, now = facts_of(old, stem, before[key]), facts_of(new, stem, after[key])
			changes = [_change(label, was.get(label), now.get(label))
				for label in list(was) + [label for label in now if label not in was] if was.get(label) != now.get(label)]
			if changes:
				result["changed"].append((new.title(stem, key), changes))
			else:
				result["internal"].append(new.title(stem, key))
	return result


def _name_list(names, limit):
	names = list(dict.fromkeys(names))
	more = len(names) - limit
	return ", ".join(names[:limit]) + (" (+{} more)".format(more) if more > 0 else "")


def catalog_lines(diff, max_names=12):
	"""The lines of one catalog: changes many entries share, single changes, then additions,
	removals and the count of internal changes."""
	users = {}
	for name, changes in diff["changed"]:
		for change in changes:
			users.setdefault(change, []).append(name)
	shared = {change for change, names in users.items() if len(names) >= GROUP_FROM}
	lines = ["- {} ({} entries): {}".format(change, len(users[change]), _name_list(users[change], max_names))
		for change in users if change in shared]
	for name, changes in diff["changed"]:
		own = [change for change in changes if change not in shared]
		if own:
			lines.append("- {}: {}".format(name, "; ".join(own)))
	for name, facts in diff["added"]:
		lines.append("- New: {}{}".format(name, " - " + facts if facts else ""))
	if diff["removed"]:
		lines.append("- Removed: " + _name_list(diff["removed"], max_names))
	return lines


def compare(old, new, stems):
	"""[(title, diff)] of the player-facing catalogs in `stems` that changed, most important first."""
	sections = []
	for stem, (title, _) in CATALOGS.items():
		if stem in stems:
			diff = compare_catalog(old, new, stem)
			if any(diff.values()):
				sections.append((title, diff))
	return sections


def render(sections, budget=None, max_names=12, internal=True):
	"""Text of `sections`. With a `budget` in characters every section gets a fair share, and what
	does not fit is counted in its last line."""
	texts = []
	blocks = []
	for title, diff in sections:
		lines = catalog_lines(diff, max_names)
		if internal and diff["internal"]:
			lines.append("- Only internal fields changed ({} entries): {}".format(len(diff["internal"]), _name_list(diff["internal"], max_names)))
		if lines:
			blocks.append((title, lines))
	# Small sections first, so that what they leave unused goes to the large ones.
	shares = {}
	left = budget
	order = sorted(blocks, key=lambda block: sum(len(line) + 1 for line in block[1]))
	for position, (title, lines) in enumerate(order):
		if budget is None:
			break
		size = len(title) + 6 + sum(len(line) + 1 for line in lines)
		shares[title] = min(size, left // (len(order) - position))
		left -= shares[title]
	for title, lines in blocks:
		kept = lines
		if budget is not None and len(title) + 6 + sum(len(line) + 1 for line in lines) > shares[title]:
			room = shares[title] - len(title) - 6 - 60  # 60: the closing line
			kept = []
			for line in lines:
				if len(line) + 1 > room:
					# A single very long line must not hide the shorter ones behind it.
					continue
				room -= len(line) + 1
				kept.append(line)
			kept.append("- ({} more changes are not listed here)".format(len(lines) - len(kept)))
		texts.append("### {}\n{}".format(title, "\n".join(kept)))
	return "\n\n".join(texts)
