#!/usr/bin/env python3
# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Shows, compares and merges the binary game data (*.data). See README.md.

    gamedata.py diff [OLD [NEW]]     what changed in the game between two versions
    gamedata.py setup                let git diff and git merge understand data files
    gamedata.py textconv FILE        a data file as text (called by git diff)
    gamedata.py merge BASE OURS THEIRS PATH   three-way merge (called by git merge)
"""

import argparse
import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import gamedata_diff  # noqa: E402
import gamedata_schema  # noqa: E402
from bugloop import data_diff, data_merge  # noqa: E402
from gamedata_facts import CATALOGS, World  # noqa: E402

DRIVER = "mmo-data"
WORKTREE = "worktree"


def _git(repo, *args, check=True):
	result = subprocess.run(["git", "-C", repo] + list(args), capture_output=True)
	if check and result.returncode != 0:
		raise RuntimeError("git {}: {}".format(" ".join(args[:2]), result.stderr.decode("utf-8", "replace").strip()[-300:]))
	return result.stdout if result.returncode == 0 else None


def world_at(decoder, enums, repo, revision, folder="data"):
	"""The game data of `repo` at a commit, or in its working tree for WORKTREE."""
	def load(stem):
		path = "{}/{}.data".format(folder, stem)
		if revision == WORKTREE:
			try:
				with open(os.path.join(repo, path), "rb") as handle:
					data = handle.read()
			except OSError:
				return None
		else:
			data = _git(repo, "show", "{}:{}".format(revision, path), check=False)
			if data is None:
				return None
		return decoder.decode(stem, data)
	return World(load, enums)


def changed_stems(repo, old, new, folder="data"):
	revisions = [old] if new == WORKTREE else [old, new]
	names = _git(repo, "diff", "--name-only", "--no-renames", *revisions, "--", folder).decode("utf-8").splitlines()
	stems = {os.path.basename(name)[:-5] for name in names if name.endswith(".data")}
	if new == WORKTREE:
		untracked = _git(repo, "ls-files", "--others", "--exclude-standard", "--", folder).decode("utf-8").splitlines()
		stems |= {os.path.basename(name)[:-5] for name in untracked if name.endswith(".data")}
	return stems


def data_commit(root, revision, repo):
	"""The data/editor commit a revision of the main repository points to. A revision only the data
	repository knows is taken as it is."""
	if revision == WORKTREE:
		return WORKTREE
	pointer = _git(root, "rev-parse", "--verify", "--quiet", "{}:data/editor".format(revision), check=False)
	if pointer:
		return pointer.decode().strip()
	commit = _git(repo, "rev-parse", "--verify", "--quiet", revision + "^{commit}", check=False)
	if commit:
		return commit.decode().strip()
	raise RuntimeError("unknown revision: " + revision)


def command_diff(args):
	repo = args.data or os.path.join(args.root, "data", "editor")
	old_name = args.old
	if old_name is None:
		tags = _git(args.root, "tag", "-l", "nightly-*", "--sort=-creatordate").decode().split()
		if not tags:
			raise RuntimeError("no nightly tag to compare with; name two versions")
		old_name = tags[0]
	old, new = (data_commit(args.root, name, repo) for name in (old_name, args.new))
	stems = changed_stems(repo, old, new)
	if args.catalog:
		stems &= set(args.catalog)
	print("Game data {} -> {}\n".format(old_name, args.new))
	if not stems:
		print("No differences.")
		return 0
	decoder = gamedata_schema.open_decoder()
	enums = gamedata_schema.Enums()
	before, after = (world_at(decoder, enums, repo, revision) for revision in (old, new))
	if args.raw:
		for stem in sorted(stems):
			for line in raw_lines(before, after, stem):
				print(line)
		return 0
	text = gamedata_diff.render(gamedata_diff.compare(before, after, stems), max_names=args.names)
	if text:
		print(text)
	internal = sorted(stems - set(CATALOGS))
	if internal:
		print("\nOther data files that changed (--raw shows the fields): " + ", ".join(internal))
	return 0


def raw_lines(before, after, stem):
	"""Every changed field of a data file, by path."""
	old, new = before.file(stem), after.file(stem)
	if old is None and new is None:
		return ["{}: no schema, cannot be shown".format(stem)]
	leaves = [data_diff.leaf_items(message) if message is not None else {} for message in (old, new)]
	return ["{}: {}: {!r} -> {!r}".format(stem, change["path"], change["before"], change["after"]) for change in data_diff.diff_leaves(*leaves)]


def text_lines(message):
	"""A decoded data file as lines: one headline per entry, then its fields."""
	rows = getattr(message, "entry", None)
	if rows is None:
		return ["{}: {!r}".format(path, value) for path, value in data_diff.leaf_items(message).items()]
	lines = []
	for index, row in enumerate(rows):
		name = getattr(row, "name", "")
		lines.append("[{}] {}".format(getattr(row, "id", index), name if isinstance(name, str) else name.decode("utf-8", "replace")).rstrip())
		lines += ["  {}: {!r}".format(path, value) for path, value in data_diff.leaf_items(row).items()]
	return lines


def command_textconv(args):
	with open(args.file, "rb") as handle:
		data = handle.read()
	stem = gamedata_schema.data_stem(args.file, gamedata_schema.known_stems())
	try:
		message = gamedata_schema.open_decoder().decode(stem, data) if stem else None
	except Exception as error:  # git diff aborts when a textconv fails; a line about it is more use.
		print("(cannot be shown as text: {})".format(error))
		message = None
	else:
		if message is None:
			print("(no schema for this data file)")
	if message is None:
		import hashlib
		print("sha1 {}".format(hashlib.sha1(data).hexdigest()))
		return 0
	print("\n".join(text_lines(message)))
	return 0


def command_merge(args):
	"""git's merge driver contract: the result goes into OURS, exit code 1 is a conflict."""
	versions = []
	for path in (args.base, args.ours, args.theirs):
		with open(path, "rb") as handle:
			versions.append(handle.read())
	schema = None
	try:
		schema = gamedata_schema.open_decoder().schema(args.path)
	except Exception:  # The merge works without a schema, only less cleverly.
		pass
	try:
		merged = data_merge.merge(versions[0] or None, versions[1], versions[2], schema)
	except (data_merge.DataConflict, ValueError) as error:
		print("CONFLICT in {}: {}. Our version is kept in the working tree.".format(args.path, error), file=sys.stderr)
		return 1
	with open(args.ours, "wb") as handle:
		handle.write(merged)
	return 0


def command_setup(args):
	"""Registers the drivers in the data repositories of this checkout (local git config only)."""
	script = os.path.abspath(__file__).replace("\\", "/")
	call = '"{}" -B "{}"'.format(sys.executable.replace("\\", "/"), script)
	settings = {
		"diff.{}.textconv".format(DRIVER): call + " textconv",
		"diff.{}.xfuncname".format(DRIVER): r"^(\[[0-9]+\].*)$",
		"merge.{}.name".format(DRIVER): "game data merge by entry and field",
		"merge.{}.driver".format(DRIVER): call + " merge %O %A %B %P",
	}
	rule = "*.data diff={0} merge={0}".format(DRIVER)
	for name in ("client", "editor"):
		repo = os.path.join(args.root, "data", name)
		top = _git(repo, "rev-parse", "--show-toplevel", check=False)
		# Without its own checkout git answers for the main repository.
		if top is None or not os.path.samefile(top.decode("utf-8").strip(), repo):
			print("data/{}: not checked out, skipped".format(name))
			continue
		path = os.path.join(repo, _git(repo, "rev-parse", "--git-path", "info/attributes").decode("utf-8").strip())
		if args.remove:
			for section in ("diff", "merge"):
				_git(repo, "config", "--local", "--remove-section", "{}.{}".format(section, DRIVER), check=False)
		else:
			for key, value in settings.items():
				_git(repo, "config", "--local", key, value)
		text = ""
		if os.path.exists(path):
			with open(path, encoding="utf-8") as handle:
				text = handle.read()
		lines = [line for line in text.splitlines() if not re.search(r"\b(diff|merge)={}\b".format(DRIVER), line)]
		if not args.remove:
			lines.append(rule)
		os.makedirs(os.path.dirname(path), exist_ok=True)
		with open(path, "w", encoding="utf-8", newline="\n") as handle:
			handle.write("".join(line + "\n" for line in lines))
		print("data/{}: {}".format(name, "drivers removed" if args.remove else "git diff and git merge now understand *.data"))
	return 0


def main(argv=None):
	parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
	parser.add_argument("--root", default=gamedata_schema.REPO_ROOT, help="the checkout to work on (default: this one)")
	commands = parser.add_subparsers(dest="command", required=True)

	diff = commands.add_parser("diff", help="what changed in the game between two versions")
	diff.add_argument("old", nargs="?", help="commit, branch or tag of the main or the data repository (default: the newest nightly)")
	diff.add_argument("new", nargs="?", default=WORKTREE, help="same; default: the files on disk")
	diff.add_argument("--data", help="the data/editor repository (default: the checkout's)")
	diff.add_argument("--catalog", action="append", metavar="STEM", help="only this data file, e.g. spells; may be repeated")
	diff.add_argument("--names", type=int, default=12, help="names listed per shared change (default 12)")
	diff.add_argument("--raw", action="store_true", help="every changed field instead of the readable summary")
	diff.set_defaults(run=command_diff)

	textconv = commands.add_parser("textconv", help="print a data file as text")
	textconv.add_argument("file")
	textconv.set_defaults(run=command_textconv)

	merge = commands.add_parser("merge", help="three-way merge, the result is written to OURS")
	for name in ("base", "ours", "theirs", "path"):
		merge.add_argument(name)
	merge.set_defaults(run=command_merge)

	setup = commands.add_parser("setup", help="register the git drivers in this checkout's data repositories")
	setup.add_argument("--remove", action="store_true", help="take them out again")
	setup.set_defaults(run=command_setup)

	args = parser.parse_args(argv)
	for stream in (sys.stdout, sys.stderr):
		if hasattr(stream, "reconfigure"):
			stream.reconfigure(encoding="utf-8", newline="\n")
	try:
		return args.run(args)
	except (RuntimeError, gamedata_schema.DecoderUnavailable) as error:
		print("error: {}".format(error), file=sys.stderr)
		return 2


if __name__ == "__main__":
	sys.exit(main())
