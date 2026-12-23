# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Schemas, enum names and decoding for the game data tools.

The decoding itself is the bug loop's (tools/bugs/bugloop/data_diff.py); this module finds a
protobuf compiler for it and reads enum names out of the C++ headers, so that no table here has
to be kept in step with the game."""

import atexit
import os
import re
import shutil
import sys
import tempfile

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
if os.path.join(REPO_ROOT, "tools", "bugs") not in sys.path:
	sys.path.insert(0, os.path.join(REPO_ROOT, "tools", "bugs"))

from bugloop import data_diff  # noqa: E402

DecoderUnavailable = data_diff.DecoderUnavailable


def _compile_with_grpc_tools(proto_dir):
	try:
		from grpc_tools import protoc
	except ImportError:
		raise DecoderUnavailable("no protobuf compiler: build the project once or `pip install grpcio-tools`")
	out_dir = tempfile.mkdtemp(prefix="mmo_data_diff_")
	protos = sorted(name for name in os.listdir(proto_dir) if name.endswith(".proto"))
	arguments = ["protoc", "-I" + proto_dir, "-I" + os.path.join(os.path.dirname(protoc.__file__), "_proto"), "--python_out=" + out_dir]
	if protoc.main(arguments + [os.path.join(proto_dir, name) for name in protos]) != 0:
		raise DecoderUnavailable("grpc_tools could not compile the schemas in " + proto_dir)
	sys.path.insert(0, out_dir)


def open_decoder(repo_root=REPO_ROOT):
	"""A DataDecoder for the schemas of `repo_root`; DecoderUnavailable without a compiler."""
	protoc = data_diff.find_protoc(repo_root)
	proto_dir = os.path.join(repo_root, "src", "shared", "proto_data")
	decoder = data_diff.DataDecoder(repo_root, protoc, None if protoc else lambda: _compile_with_grpc_tools(proto_dir))
	# Both compilers put their output folder first on the path. git starts this once per file
	# version, so the folders would pile up.
	if os.path.basename(sys.path[0]).startswith("mmo_"):
		atexit.register(shutil.rmtree, sys.path[0], ignore_errors=True)
	return decoder


def data_stem(path, known):
	"""The data file `path` is a version of, as one of the `known` stems, or None. git hands its
	drivers temporary copies, named x1Y2z3_items.data or git-blob-x1Y2z3/items.data."""
	name = os.path.splitext(os.path.basename(path))[0]
	if name in known:
		return name
	matches = [stem for stem in known if name.endswith("_" + stem)]
	return max(matches, key=len) if matches else None


def known_stems(repo_root=REPO_ROOT):
	folder = os.path.join(repo_root, "src", "shared", "proto_data")
	return {name[:-6] for name in os.listdir(folder) if name.endswith(".proto")} | set(data_diff.SCHEMA_ALIASES)


def spaced(name):
	"""ModDamageDonePct -> "Mod Damage Done Pct"."""
	return re.sub(r"(?<=[a-z0-9])(?=[A-Z])", " ", name)


def parse_enum(source, namespace):
	"""{value: name} of `namespace X { enum Type { ... } }` in C++ source."""
	source = re.sub(r"//[^\n]*|/\*.*?\*/", "", source, flags=re.DOTALL)
	match = re.search(r"namespace\s+" + namespace + r"\s*\{\s*enum\s+Type[^{]*\{(.*?)\}", source, re.DOTALL)
	names = {}
	value = -1
	for item in match.group(1).split(",") if match else ():
		name, _, number = (part.strip() for part in item.partition("="))
		if not name:
			continue
		try:
			value = int(number, 0) if number else value + 1
		except ValueError:
			continue  # an alias of another value, such as Invalid_ = Count_
		if not name.endswith("_"):
			names.setdefault(value, name)
	return names


_ENUMS = {
	"effect": ("spell.h", "spell_effects"),
	"aura": ("aura.h", "aura_type"),
	"power": ("spell.h", "power_type"),
	"spell_mod": ("spell.h", "spell_mod_op"),
	"quality": ("item.h", "item_quality"),
	"item_stat": ("item.h", "item_stat"),
	"school": ("spell.h", "spell_school"),
}


class Enums:
	"""Names of the numbers in the data. An unknown number becomes "#n"."""

	def __init__(self, repo_root=REPO_ROOT):
		self._names = {}
		for key, (header, namespace) in _ENUMS.items():
			try:
				with open(os.path.join(repo_root, "src", "shared", "game", header), encoding="utf-8", errors="replace") as handle:
					self._names[key] = parse_enum(handle.read(), namespace)
			except OSError:
				self._names[key] = {}

	def name(self, key, value):
		name = self._names[key].get(value)
		return spaced(name) if name else "#{}".format(value)
