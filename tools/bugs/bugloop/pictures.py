# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Pictures of what a parked build looks like before and after the change. An AI step with read-only
tools orders them; this module checks every order, takes the pictures with the project's own tools
in the fix worktree, and lets the AI step judge them. Nothing here decides about the build itself."""

import collections
import contextlib
import datetime
import json
import os
import re
import shutil
import struct
import subprocess

from . import data_diff, gamedata_text, inputs, verdicts
from .claude import REVIEW_TOOLS
from .procs import run_with_tree_kill

MAX_ORDERS = 3
CORRECTIONS = 2
LUA_LIMIT = 4000
FILE_LIMIT = 4 * 1024 * 1024
DATA_DIFF_LIMIT = 20000
# One picture; a scenario that never ends is killed after this.
SHOT_SECONDS = 300
LOCK_WAIT_SECONDS = 120
PROGRAMS = ("ui_test", "mmo_edit")
SCENARIOS = "tools/ui_test/scenarios"
# What the AI may order. Kinds are added here once the tools can take them.
KINDS = ("window", "place", "figure")
WINDOW_SIZES = ((640, 1920), (360, 1080))
# Exit code of the tools when what the picture is about does not exist.
EXIT_MISSING = 4  # not 3, with which abort() ends a program
# Share of changed pixels up to which a pair counts as the same. ui_test repeats itself exactly.
# Two runs of the editor differed by at most 0.000035 at water, smoke and grass.
SAME_UP_TO = {"window": 0.0, "place": 0.0002, "figure": 0.0002}
TARGETS = ("creature", "object", "areaTrigger", "point")
PLACE_SIZE = "1280x720"
# How far around the camera creatures and objects stand in the picture, in metres.
PLACE_SPAWNS = "120"
MAX_ITEMS = 12
EDITOR_DATA = "data/editor/data/"
CLIENT_DATA = "data/client/ClientDB/"

NO_PICTURE_NEEDED = "Die Änderung betrifft nur Server, Tests, Werkzeuge oder Dokumentation."
GAVE_UP = "Die Bilder ließen sich in {} Versuchen nicht aufnehmen."

_CLIP = re.compile(r"[A-Za-z0-9_ .|-]{0,100}")
_FRAME = re.compile(r"[A-Za-z_][A-Za-z0-9_]{0,99}")
_SERVER_ONLY = ("src/login_server/", "src/realm_server/", "src/world_server/", "src/shared/game_server/", "src/tests/", "src/e2e_client/",
	"tools/", "docs/", "e2e/", ".github/")
_NO_REBUILD = ("src/login_server/", "src/realm_server/", "src/world_server/", "src/shared/game_server/", "src/tests/")

# `missing`: what the picture is about does not exist. `error`: what went wrong, also next to a usable picture.
Shot = collections.namedtuple("Shot", "ok missing error")


class PictureError(RuntimeError):
	"""The set could not be taken; costs one attempt."""


class Answered(RuntimeError):
	"""The pictures are not wanted any more: the maintainer answered, or the branch moved on."""


class OutOfTime(RuntimeError):
	"""The entry used up its time; what is finished is still published."""


def needs_no_picture(changes):
	"""The reason (German, shown on the page) when nothing in the change can be seen, else None."""
	hidden = all(change.path.startswith(_SERVER_ONLY) or change.path.endswith(".md") for change in changes)
	return NO_PICTURE_NEEDED if hidden else None


def needs_rebuild(changes):
	"""Whether the programs that take the pictures differ between the two commits."""
	return any(change.path.startswith(("src/", "deps/", "cmake/")) and not change.path.startswith(_NO_REBUILD) for change in changes)


def view(order):
	"""What the picture depends on: two orders that differ only in title or frame give the same one."""
	return {key: value for key, value in order.items() if key not in ("title", "frame")}


def _number(value, low, high):
	return isinstance(value, (int, float)) and not isinstance(value, bool) and low <= value <= high


def check_order(order, facts):
	"""Why an order is refused, or None. `facts`: what exists at the build ("scenarios": names)."""
	if not isinstance(order, dict) or order.get("kind") not in KINDS:
		return "kind must be one of " + ", ".join(KINDS)
	if not isinstance(order.get("title"), str) or not order["title"].strip():
		return "title is empty"
	return {"window": _check_window, "place": _check_place, "figure": _check_figure}[order["kind"]](order, facts)


def _is_id(value, low=1):
	return isinstance(value, int) and _number(value, low, 2 ** 31)


def _check_figure(order, facts):
	"""Whether the ids exist is left to the editor, which names the one that does not."""
	creature, model, items = order.get("creature"), order.get("model"), order.get("items")
	if not _is_id(creature, 0) or not _is_id(model, 0) or bool(creature) == bool(model):
		return "give either creature or model, the other is 0"
	if not isinstance(items, list) or not all(_is_id(item) for item in items) or len(items) > MAX_ITEMS:
		return "items must be at most {} ids".format(MAX_ITEMS)
	if creature and items:
		return "items are for a model; a creature wears what its data says"
	if not isinstance(order.get("animation"), str) or not _CLIP.fullmatch(order["animation"]):
		return "animation must be the name of a clip"
	if order.get("view") not in ("front", "back", "side") or order.get("crop") not in ("full", "upper"):
		return "view must be front, back or side, crop full or upper"
	return None


def _check_place(order, facts):
	if not _number(order.get("map"), 0, 2 ** 32) or order["map"] not in facts["maps"]:
		return "there is no map {!r}".format(order.get("map"))[:200]
	if order.get("target") not in TARGETS:
		return "target must be one of " + ", ".join(TARGETS)
	if order["target"] == "point":
		point = order.get("point")
		if not isinstance(point, list) or len(point) not in (2, 3) or not all(_number(value, -20000, 20000) for value in point):
			return "point must be [x, z] or [x, y, z]"
	elif not all(_is_id(order.get(key), 0) for key in ("id", "index")):
		return "id and index must be whole numbers from 0"
	for key, low, high in (("distance", 1, 150), ("yaw", 0, 360), ("pitch", -80, 30), ("time", 0, 1)):
		if not _number(order.get(key), low, high):
			return "{} must be {} to {}".format(key, low, high)
	return None


def read_maps(decoder, worktree_path):
	"""{map id: world name} of the checkout; empty when the data cannot be read."""
	try:
		with open(os.path.join(worktree_path, "data", "editor", "data", "maps.data"), "rb") as handle:
			maps = decoder.decode("maps", handle.read())
		return {entry.id: entry.directory for entry in maps.entry if _FRAME.fullmatch(entry.directory)}
	except Exception:  # without the data no places can be ordered; the windows still can
		return {}


def data_copies_differ(worktree_path, changes):
	"""Whether a changed data file is not the same for editor and client. Pictures show the client's looks and the
	editor's creatures, so with two different copies players may see something else."""
	for name in {os.path.basename(change.path) for change in changes
			if change.path.endswith(".data") and change.path.startswith((EDITOR_DATA, CLIENT_DATA))}:
		copies = []
		for folder in (EDITOR_DATA, CLIENT_DATA):
			with contextlib.suppress(FileNotFoundError):
				with open(os.path.join(worktree_path, *folder.split("/"), name), "rb") as handle:
					copies.append(handle.read())
		if len(copies) == 2 and copies[0] != copies[1]:
			return True
	return False


def _check_window(order, facts):
	scenario, lua = order.get("scenario") or "", order.get("lua") or ""
	if not isinstance(scenario, str) or not isinstance(lua, str) or bool(scenario) == bool(lua.strip()):
		return "give either scenario or lua"
	if scenario and scenario not in facts["scenarios"]:
		return "there is no scenario {!r}".format(scenario)[:200]
	if len(lua) > LUA_LIMIT:
		return "lua has {} characters, the limit is {}".format(len(lua), LUA_LIMIT)
	if order.get("screen") not in ("game", "glue"):
		return "screen must be game or glue"
	if not isinstance(order.get("frame"), str) or not _FRAME.fullmatch(order["frame"]):
		return "frame must be the global name of a frame"
	for key, (low, high) in zip(("width", "height"), WINDOW_SIZES):
		if not _number(order.get(key), low, high):
			return "{} must be {} to {}".format(key, low, high)
	return None


def placed_object(content):
	"""What a .wobj file places, as "model at [x, y, z]"; "nothing" for a file that does not exist."""
	if not content:
		return "nothing"
	offset = 8 + struct.unpack_from("<I", content, 4)[0] + 8 + 8  # version chunk, header of the entity chunk, unique id
	length = struct.unpack_from("<H", content, offset)[0]
	asset = content[offset + 2:offset + 2 + length].decode("utf-8")
	return "{} at [{}]".format(asset, ", ".join("{:.2f}".format(value) for value in struct.unpack_from("<3f", content, offset + 2 + length)))


def data_changes(decoder, worktree, changes, base, head):
	"""The changed values of the game data and the objects placed in the world as text, one per line."""
	lines = []
	for change in changes:
		if change.path.startswith("data/client/Worlds/") and change.path.endswith(".wobj"):
			with contextlib.suppress(struct.error, UnicodeDecodeError):
				before, after = [placed_object(worktree.file_bytes(rev, change.path)) for rev in (base, head)]
				# Same place and model: something else about it changed, for example how it is turned.
				lines.append("world {}: {}".format(change.path.split("/")[3], after + " changed" if before == after else before + " -> " + after))
			continue
		if decoder is None or not change.path.startswith(EDITOR_DATA) or not change.path.endswith(".data"):
			continue
		stem = os.path.splitext(os.path.basename(change.path))[0]
		try:
			sides = [data_diff.leaf_items(decoder.decode(stem, worktree.file_bytes(rev, change.path))) for rev in (base, head)]
		except Exception as error:  # the AI step still has the names of the files
			lines.append("{}: cannot be read ({})".format(change.path, str(error)[:200]))
			continue
		lines += ["{} {}: {!r} -> {!r}".format(stem, leaf["path"], leaf["before"], leaf["after"]) for leaf in data_diff.diff_leaves(*sides)]
	text = "\n".join(lines)
	return text if len(text) <= DATA_DIFF_LIMIT else text[:DATA_DIFF_LIMIT] + "\n... (truncated)"


class Photographer:
	"""Runs the tools. Every value of an order that reaches a command line was checked before, and no shell is involved."""

	def __init__(self, worktree_path, folder, config="Debug", run=run_with_tree_kill):
		self.root = os.path.abspath(worktree_path)
		self.folder = folder
		self.bin = os.path.join(self.root, "bin", config)
		self.run = run

	def _run(self, command, timeout):
		try:
			return self.run(command, cwd=self.folder, capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=timeout), ""
		except subprocess.TimeoutExpired:
			return None, "it did not finish within {:.0f} s".format(timeout)
		except OSError as error:
			raise PictureError("cannot start {}: {}".format(os.path.basename(command[0]), error)) from error

	def scenario_text(self, order):
		"""The scenario of an order, from the commit that is checked out now; "" for the other kinds."""
		if order["kind"] != "window":
			return ""
		if order.get("lua"):
			return order["lua"]
		with open(os.path.join(self.root, *SCENARIOS.split("/"), order["scenario"] + ".lua"), "r", encoding="utf-8") as handle:
			return handle.read()

	def take(self, order, scenario_text, name, world="", timeout=SHOT_SECONDS):
		"""Takes one picture of the commit that is checked out now, to <folder>/<name>.png. `world`: name of the world of a place."""
		for stale in (self.path(name), os.path.join(self.folder, "status.json"), os.path.join(self.folder, "capture_view.log"),
				os.path.join(self.folder, name + ".json.log")):
			if os.path.exists(stale):
				os.remove(stale)
		if order["kind"] == "window":
			return self._take_window(order, scenario_text, name, timeout)
		if order["kind"] == "figure":
			return self._take_figure(order, name, timeout)
		return self._take_place(order, name, world, timeout)

	def _take_window(self, order, scenario_text, name, timeout):
		picture, status = self.path(name), os.path.join(self.folder, "status.json")
		scenario = os.path.join(self.folder, name + ".lua")
		with open(scenario, "w", encoding="utf-8", newline="\n") as handle:
			handle.write(scenario_text)
		tools = os.path.join(self.root, "tools", "ui_test")
		completed, error = self._run([os.path.join(self.bin, "ui_test.exe"), "--hidden", "--fixed-step", "--sandbox", "--no-watch",
			"--" + order["screen"], "--scenario", scenario, "--require-frame", order["frame"],
			"--size", "{}x{}".format(int(order["width"]), int(order["height"])), "--screenshot", os.path.basename(picture),
			"--data", os.path.join(self.root, "data", "client"), "--tools", tools, "--out", self.folder], timeout)
		if completed is None:
			return Shot(False, False, error)
		errors = self._status_errors(status)
		if completed.returncode == EXIT_MISSING:
			return Shot(False, True, errors or "there is no frame " + order["frame"])
		if completed.returncode not in (0, 1):
			return Shot(False, False, errors or "exit code {}".format(completed.returncode))
		return self._result(picture, errors)

	def _take_place(self, order, name, world, timeout):
		if not world or not os.path.isfile(os.path.join(self.root, "data", "client", "Worlds", world, world + ".hwld")):
			return Shot(False, True, "there is no map {}".format(order["map"]))
		target = {"point": order["point"]} if order["target"] == "point" else {order["target"]: order["id"], "index": order["index"]}
		shot = dict({key: order[key] for key in ("distance", "yaw", "pitch", "time")}, target=target)
		with open(os.path.join(self.folder, name + ".json"), "w", encoding="utf-8") as handle:
			json.dump(shot, handle)
		return self._take_editor(["--capture-view", "Worlds/{0}/{0}.hwld".format(world), "--aim", name + ".json", "--out", name + ".png",
			"--size", PLACE_SIZE, "--grass", "--foliage-lods", "--fog", "--repeatable", "--warmup", "90", "--spawns", PLACE_SPAWNS], "capture_view.log", name, timeout)

	def _take_figure(self, order, name, timeout):
		shot = {"creature": order["creature"]} if order["creature"] else {"model": order["model"], "items": order["items"]}
		if order["animation"]:
			shot["animation"] = order["animation"]
		shot.update(view=order["view"], crop=order["crop"], out=name + ".png")
		with open(os.path.join(self.folder, name + ".json"), "w", encoding="utf-8") as handle:
			json.dump({"shots": [shot]}, handle)
		return self._take_editor(["--capture-figures", name + ".json"], name + ".json.log", name, timeout)

	def _take_editor(self, arguments, log, name, timeout):
		config = os.path.join(self.folder, "config")
		os.makedirs(config, exist_ok=True)
		data = os.path.join(self.root, "data").replace(os.sep, "/")
		with open(os.path.join(config, "model_editor.cfg"), "w", encoding="utf-8", newline="\n") as handle:
			handle.write('version = 1\n\ndata =\n(\n\tassetRegistryPath = "{0}/client"\n\tprojectPath = "{0}/editor/data"\n'
				'\tclientDataPath = "{0}/client/ClientDB"\n\titemDisplayPreviewCharacter = ""\n)\n'.format(data))
		command = [os.path.join(self.bin, "mmo_edit.exe")] + arguments
		completed, error = self._run(command, timeout)
		if completed is not None and completed.returncode not in (0, 1, EXIT_MISSING):
			# The editor crashes once in a while on start; a second run settles whether it is this picture.
			completed, error = self._run(command, timeout)
		if completed is None:
			return Shot(False, False, error)
		try:
			with open(os.path.join(self.folder, log), "r", encoding="utf-8", errors="replace") as handle:
				lines = [line.strip() for line in handle]
			last = "; ".join([line for line in lines if "apture: " in line][-3:] or lines[-3:])[:1000]
		except OSError:
			last = ""
		if completed.returncode == EXIT_MISSING:
			return Shot(False, True, last)
		if completed.returncode != 0:
			return Shot(False, False, "exit code {}: {}".format(completed.returncode, last))
		return self._result(self.path(name), "")

	@staticmethod
	def _result(picture, errors):
		if not os.path.exists(picture):
			return Shot(False, False, errors or "the program wrote no picture")
		if os.path.getsize(picture) > FILE_LIMIT:
			return Shot(False, False, "the picture is larger than 4 MB")
		return Shot(True, False, errors)

	@staticmethod
	def _status_errors(path):
		try:
			with open(path, "r", encoding="utf-8", errors="replace") as handle:
				return "; ".join(str(error) for error in json.load(handle)["errors"][:5])[:1500]
		except (OSError, ValueError, KeyError, TypeError):
			return ""

	def path(self, name):
		return os.path.join(self.folder, name + ".png")

	def difference(self, first, second):
		"""Share of the pixels that differ between two pictures, or None when that is not known."""
		completed, _ = self._run([os.path.join(self.bin, "ui_test.exe"), "--compare", self.path(first), self.path(second)], 60)
		try:
			answer = json.loads(completed.stdout) if completed is not None else {}
			return float(answer["changed"]) if answer["sameSize"] else 1.0
		except (ValueError, KeyError, TypeError):
			return None


class Session:
	"""One attempt at the pictures of one build. `wanted` raises Answered when they are not wanted any more; `photographer`
	is replaceable for tests. The gate lock is held while programs are built or run, never while the AI step thinks."""

	def __init__(self, bug_dir, data_target, runner, prompts, schemas, worktree, verifier, decoder, config, lock, clock, log, wanted,
			photographer=None):
		self.folder = os.path.join(os.path.realpath(bug_dir), "pictures")
		self.data_target = os.path.realpath(data_target)
		self.runner = runner
		self.prompts = prompts
		self.schemas = schemas
		self.worktree = worktree
		self.verifier = verifier
		self.decoder = decoder
		self.config = config
		self.lock = lock
		self.clock = clock
		self.log = log
		self.wanted = wanted
		self.photographer = photographer or Photographer(worktree.path, self.folder, verifier.config)
		self.deadline = None
		# Programs built for the commit that is checked out.
		self.built = set()

	def run(self, verdict, feature, diff_text, base, head, programs_ready, on_programs_ready):
		"""Returns (picture set for the API, {file name: path}). The first build of the programs may take long and is
		outside the time of the entry; `on_programs_ready` is called after it."""
		changes = self.worktree.changes(base, head)
		self.worktree.checkout(head)
		facts = self._facts()
		answer = self._order(verdict, feature, diff_text, changes, base, head, facts)
		if answer["nothing"]:
			return self._none(head, answer["nothing"]), {}
		orders = {index: order for index, order in enumerate(answer["orders"], 1)}
		scenarios, accepted, reasons = {}, {}, []
		self.wanted()
		with self.lock(timeout_seconds=LOCK_WAIT_SECONDS):
			if not programs_ready:
				self._build(PROGRAMS, self.config.step_timeout_seconds)
				on_programs_ready()
			self.deadline = self.clock() + datetime.timedelta(minutes=self.config.picture_minutes)
			shots = self._take(orders, scenarios, facts, "after")
		try:
			for corrections in range(CORRECTIONS, -1, -1):
				following = {}
				for look in self._look(orders, shots, "after", corrections):
					index, order = look["index"], orders[look["index"]]
					if look["verdict"] == "good" and shots[index].ok:
						if any(view(order) == view(entry["order"]) for entry in accepted.values()):
							continue
						accepted[index] = {"order": order, "remark": look["remark"], "before": None, "note": "no-before"}
					elif look["verdict"] == "reframe" and corrections:
						following[index] = look["order"]
					else:
						reasons.append(look["reason"] or shots[index].error)
				if not following:
					break
				orders = following
				with self._locked():
					shots = self._take(orders, scenarios, facts, "after")
			if accepted:
				differ = data_copies_differ(self.worktree.path, changes)
				self._add_before(accepted, scenarios, changes, base)
				for entry in accepted.values() if differ else ():
					if entry["order"]["kind"] != "window":
						entry["note"] = "data-differs"
		except OutOfTime:
			self.log("pictures: out of time with {} finished".format(len(accepted)))
			if not accepted:
				raise PictureError("no picture within {} minutes".format(self.config.picture_minutes)) from None
		if not accepted:
			return self._none(head, " ".join(reason for reason in reasons if reason)[:900] or "Kein Bild zeigte die Änderung."), {}
		return self._set(head, accepted)

	@staticmethod
	def _none(head, reason):
		return {"head": head, "state": "none", "reason": reason, "items": []}

	def _set(self, head, accepted):
		items, files = [], {}
		for number, index in enumerate(sorted(accepted), 1):
			entry = accepted[index]
			names = {side: "{}-{}".format(number, side) if source else None
				for side, source in (("before", entry["before"]), ("after", "{}-after".format(index)))}
			items.append({"title": entry["order"]["title"], "kind": entry["order"]["kind"], "remark": entry["remark"],
				"before": names["before"], "after": names["after"], "note": entry["note"]})
			for side, name in names.items():
				if name:
					files[name] = self.photographer.path("{}-{}".format(index, side))
		return {"head": head, "state": "ready", "reason": "", "items": items}, files

	def _facts(self):
		"""What exists at the commit that is checked out."""
		return {"scenarios": self._scenarios(), "maps": read_maps(self.decoder, self.worktree.path)}

	def _scenarios(self):
		folder = os.path.join(self.worktree.path, *SCENARIOS.split("/"))
		return sorted(name[:-4] for name in os.listdir(folder) if name.endswith(".lua")) if os.path.isdir(folder) else []

	def _remaining(self, limit=None):
		seconds = (self.deadline - self.clock()).total_seconds()
		if seconds <= 0:
			raise OutOfTime()
		return seconds if limit is None else min(seconds, limit)

	@contextlib.contextmanager
	def _locked(self):
		"""The lock for a later stage: worth waiting for, because the AI step already did its work."""
		from .winlock import LockBusy
		try:
			held = self.lock(timeout_seconds=self._remaining())
			held.__enter__()
		except LockBusy:
			raise OutOfTime() from None
		try:
			yield
		finally:
			held.__exit__(None, None, None)

	def _build(self, programs, timeout):
		missing = [program for program in programs if program not in self.built]
		if not missing:
			return
		if not self.verifier.ensure_configured():
			raise PictureError("the worktree build could not be configured: " + self.verifier.last_output[-1000:])
		if not self.verifier.build(missing, timeout=timeout, parallel=True):
			raise PictureError("the picture programs could not be built: " + self.verifier.last_output[-1000:])
		self.built.update(missing)

	# ---- the AI step

	def _order(self, verdict, feature, diff_text, changes, base, head, facts):
		"""The orders for this head. Kept on disk, so an attempt that only waited for the lock does not ask again; an
		attempt that failed asks anew (forget_orders)."""
		kept = os.path.join(self.folder, "orders.json")
		try:
			with open(kept, "r", encoding="utf-8") as handle:
				stored = json.load(handle)
			if stored["head"] == head:
				return verdicts.parse_pictures(stored["answer"])
		except (OSError, ValueError, KeyError, TypeError):
			pass
		shutil.rmtree(self.folder, ignore_errors=True)
		os.makedirs(self.folder)
		data_dir = gamedata_text.refresh(self.decoder, self.worktree.path, head, self.data_target, self.log)
		raw = self.runner.structured(self.prompts["pictures"], inputs.build_pictures_input(verdict, feature, diff_text,
			data_changes(self.decoder, self.worktree, changes, base, head), data_dir, facts, KINDS),
			self.schemas["pictures"], REVIEW_TOOLS, self.worktree.path, self.config.step_timeout_seconds,
			add_dirs=[data_dir] if data_dir else [])
		answer = verdicts.parse_pictures(raw)
		with open(kept, "w", encoding="utf-8") as handle:
			json.dump({"head": head, "answer": answer}, handle, indent=1, ensure_ascii=False)
		return answer

	def forget_orders(self):
		with contextlib.suppress(OSError):
			os.remove(os.path.join(self.folder, "orders.json"))

	def _look(self, orders, shots, side, corrections):
		self.wanted()
		pictures = []
		for index, order in orders.items():
			shot = shots[index]
			paths = {side: self.photographer.path("{}-{}".format(index, side)) if shot.ok else None}
			if side == "before":
				paths["after"] = self.photographer.path("{}-after".format(index))
			pictures.append({"index": index, "order": order, "files": paths, "problem": shot.error})
		raw = self.runner.structured(self.prompts["pictures_look"], inputs.build_look_input(pictures, side, corrections),
			self.schemas["pictures_look"], REVIEW_TOOLS, self.worktree.path, self._remaining(self.config.step_timeout_seconds),
			add_dirs=[self.folder])
		return verdicts.parse_look(raw, list(orders))

	# ---- taking

	def _take(self, orders, scenarios, facts, side):
		"""Pictures of the commit that is checked out. The scenario always is the one of the build, also for "before"."""
		shots = {}
		for index, order in orders.items():
			refused = check_order(order, facts) if side == "after" else None
			if refused:
				shots[index] = Shot(False, False, "refused: " + refused)
				continue
			if side == "after":
				scenarios[index] = self.photographer.scenario_text(order)
			# ui_test also compares the pictures.
			self._build(["ui_test"] if order["kind"] == "window" else PROGRAMS, self._remaining())
			shots[index] = self.photographer.take(order, scenarios[index], "{}-{}".format(index, side), facts["maps"].get(order.get("map"), ""),
				self._remaining(SHOT_SECONDS))
		return shots

	def _add_before(self, accepted, scenarios, changes, base):
		self.wanted()
		orders = {index: entry["order"] for index, entry in accepted.items()}
		with self._locked():
			self.worktree.checkout(base)
			if needs_rebuild(changes):
				self.built.clear()
			try:
				shots = self._take(orders, scenarios, self._facts(), "before")
			except PictureError as error:
				self.log("pictures: no earlier state: " + str(error)[:500])
				return
		for index, shot in shots.items():
			if shot.missing:
				accepted[index]["note"] = "new"
		taken = {index: orders[index] for index, shot in shots.items() if shot.ok}
		if not taken:
			return
		for look in self._look(taken, shots, "before", 0):
			if look["verdict"] != "good":
				continue
			entry, index = accepted[look["index"]], look["index"]
			changed = self.photographer.difference("{}-before".format(index), "{}-after".format(index))
			entry["before"] = "{}-before".format(index)
			entry["note"] = "same" if changed is not None and changed <= SAME_UP_TO[entry["order"]["kind"]] else ""
