# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""A readable copy of the binary game data, one text file per data file, for the proposal stage:
it can search files, but it cannot decode them."""

import glob
import os
import shutil

from . import data_diff

# Names the revision the copy was made from; written last, so a copy without it is not complete.
MARKER = "REVISION"
# Written first: says that this module made the folder and may replace it.
OWNER = ".made-by-the-feedback-loop"


def _complete_for(target, revision):
	try:
		with open(os.path.join(target, MARKER), "r", encoding="utf-8") as handle:
			return handle.read().strip() == revision
	except OSError:
		return False


def refresh(decoder, worktree_path, revision, target, log, render=data_diff.text_lines):
	"""Brings `target` to the data files of the worktree, which is at `revision` (the develop commit,
	which also pins the data repositories). Returns the folder, or None when there is no usable copy."""
	if decoder is None:
		return None
	if _complete_for(target, revision):
		return target
	try:
		if os.path.isdir(target):
			if os.listdir(target) and not os.path.exists(os.path.join(target, OWNER)):
				log("game data text: {} was not made by the loop; left alone".format(target))
				return None
			shutil.rmtree(target)
		os.makedirs(target)
		with open(os.path.join(target, OWNER), "w", encoding="utf-8"):
			pass
		for path in sorted(glob.glob(os.path.join(worktree_path, "data", "editor", "data", "*.data"))):
			stem = os.path.splitext(os.path.basename(path))[0]
			with open(path, "rb") as handle:
				message = decoder.decode(stem, handle.read())
			if message is None:
				continue
			with open(os.path.join(target, stem + ".txt"), "w", encoding="utf-8") as handle:
				handle.write("\n".join(render(message)) + "\n")
		with open(os.path.join(target, MARKER), "w", encoding="utf-8") as handle:
			handle.write(revision)
	except Exception as error:  # protobuf raises its own types; without the copy a proposal is still possible
		log("game data text: cannot be written: {}".format(str(error)[:300]))
		return None
	return target
