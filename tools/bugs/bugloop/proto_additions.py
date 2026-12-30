# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Decides whether a change of the game data schema only adds to it. All game data is stored with
these schemas, so anything but an addition can make every existing file unreadable. The schemas are
compiled and compared as descriptors: comments, layout and the order of fields do not matter."""

import os
import re
import subprocess
import sys
import tempfile

from google.protobuf import descriptor_pb2

FIELD = descriptor_pb2.FieldDescriptorProto
LABELS = {FIELD.LABEL_OPTIONAL: "optional", FIELD.LABEL_REQUIRED: "required", FIELD.LABEL_REPEATED: "repeated"}
FILE_NAME = re.compile(r"^[A-Za-z0-9_]+\.proto$")
COMPILE_TIMEOUT = 60


class SchemaError(RuntimeError):
	"""The schemas cannot be compiled, so nothing is known about the change."""


def _command(protoc):
	if protoc and os.path.isfile(protoc):
		return [protoc]
	try:
		import grpc_tools
	except ImportError:
		raise SchemaError("no protobuf compiler to check the schema with")
	return [sys.executable, "-m", "grpc_tools.protoc", "-I" + os.path.join(os.path.dirname(grpc_tools.__file__), "_proto")]


def compile_schemas(sources, protoc=None):
	"""{file name: FileDescriptorProto} of {file name: source text}."""
	for name in sources:
		if not FILE_NAME.match(name):
			raise SchemaError("unusable file name {!r}".format(name)[:200])
	if not sources:
		return {}
	with tempfile.TemporaryDirectory(prefix="mmo_bugloop_schema_") as folder:
		for name, text in sources.items():
			with open(os.path.join(folder, name), "w", encoding="utf-8", newline="") as handle:
				handle.write(text)
		output = os.path.join(folder, "descriptors.bin")
		try:
			completed = subprocess.run(_command(protoc) + ["-I" + folder, "--descriptor_set_out=" + output] + sorted(sources), cwd=folder,
				capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=COMPILE_TIMEOUT)
		except (OSError, subprocess.TimeoutExpired) as error:
			raise SchemaError("the protobuf compiler did not run: {}".format(error))
		if completed.returncode != 0:
			raise SchemaError((completed.stderr or completed.stdout or "protoc failed").replace(folder, "").strip()[:800])
		with open(output, "rb") as handle:
			return {proto.name: proto for proto in descriptor_pb2.FileDescriptorSet.FromString(handle.read()).file}


def _by_name(items):
	return {item.name: item for item in items}


def _syntax(proto):
	return proto.syntax or "proto2"


def _type(field):
	return field.type_name.rsplit(".", 1)[-1] if field.type_name else FIELD.Type.Name(field.type)[len("TYPE_"):].lower()


def _oneof(message, field):
	return message.oneof_decl[field.oneof_index].name if field.HasField("oneof_index") else None


def _covers(ranges, start, end):
	"""Whether the half-open number range start..end lies inside the union of `ranges`."""
	for low, high in sorted(ranges):
		if low <= start < high:
			start = high
		if start >= end:
			return True
	return start >= end


class _Comparison:
	def __init__(self):
		self.added = []
		self.violations = []

	def fields(self, path, before, after):
		old = {field.number: field for field in before.field}
		new = {field.number: field for field in after.field}
		groups = {group.name for group in before.oneof_decl}
		for number, field in old.items():
			label = "{}.{} = {}".format(path, field.name, number)
			other = new.get(number)
			if other is None:
				self.violations.append(label + " was removed or renumbered")
				continue
			for what, left, right in (("renamed to " + other.name, field.name, other.name),
					("changed its type", (field.type, field.type_name), (other.type, other.type_name)),
					("changed to " + LABELS.get(other.label, "?"), field.label, other.label),
					("changed its default", (field.HasField("default_value"), field.default_value), (other.HasField("default_value"), other.default_value)),
					("changed its options", field.options, other.options),
					("moved into or out of a oneof", _oneof(before, field), _oneof(after, other))):
				if left != right:
					self.violations.append("{} {}".format(label, what))
		for number in sorted(set(new) - set(old)):
			field = new[number]
			label = "{}.{} = {}".format(path, field.name, number)
			if field.label == FIELD.LABEL_REQUIRED:
				self.violations.append(label + " is required: existing data does not have it")
			elif _oneof(after, field) in groups:
				self.violations.append(label + " was added to an existing oneof")
			else:
				self.added.append("{} ({} {})".format(label, LABELS[field.label], _type(field)))

	def messages(self, path, before, after):
		old, new = _by_name(before), _by_name(after)
		for name, message in old.items():
			full = "{}.{}".format(path, name) if path else name
			other = new.get(name)
			if other is None:
				self.violations.append("message {} was removed or renamed".format(full))
				continue
			self.fields(full, message, other)
			self.messages(full, message.nested_type, other.nested_type)
			self.enums(full, message.enum_type, other.enum_type)
			kept = [(entry.start, entry.end) for entry in other.reserved_range]
			for entry in message.reserved_range:
				if not _covers(kept, entry.start, entry.end):
					self.violations.append("message {} no longer reserves {}".format(full,
						entry.start if entry.end == entry.start + 1 else "{} to {}".format(entry.start, entry.end - 1)))
			for reserved in sorted(set(message.reserved_name) - set(other.reserved_name)):
				self.violations.append("message {} no longer reserves the name {}".format(full, reserved))
			if message.options != other.options or list(message.extension_range) != list(other.extension_range) \
					or list(message.extension) != list(other.extension):
				self.violations.append("message {} changed its options or extensions".format(full))
		for name in new:
			# A map field brings a message of its own; the field is listed already.
			if name not in old and not new[name].options.map_entry:
				self.added.append("message {}".format("{}.{}".format(path, name) if path else name))

	def enums(self, path, before, after):
		old, new = _by_name(before), _by_name(after)
		for name, enum in old.items():
			full = "{}.{}".format(path, name) if path else name
			other = new.get(name)
			if other is None:
				self.violations.append("enum {} was removed or renamed".format(full))
				continue
			values = [(value.name, value.number) for value in enum.value]
			others = [(value.name, value.number) for value in other.value]
			if others[:len(values)] != values:
				self.violations.append("enum {}: existing values changed, or a new one is not at the end".format(full))
				continue
			highest = max(number for _, number in values)
			for value, number in others[len(values):]:
				if number <= highest:
					self.violations.append("enum {}: {} = {} is not a new highest number".format(full, value, number))
				else:
					self.added.append("{}.{} = {}".format(full, value, number))
			if enum.options != other.options:
				self.violations.append("enum {} changed its options".format(full))
		self.added += ["enum {}".format("{}.{}".format(path, name) if path else name) for name in new if name not in old]


def check(before, after, protoc=None):
	"""Compares two states of the schema folder, both {file name: source text}. Returns (added,
	violations), readable lines; a change is acceptable only without violations."""
	try:
		old, new = compile_schemas(before, protoc), compile_schemas(after, protoc)
	except SchemaError as error:
		return [], ["cannot be compiled: {}".format(error)]
	result = _Comparison()
	for name, proto in old.items():
		other = new.get(name)
		if other is None:
			result.violations.append("file {} was removed or renamed".format(name))
			continue
		if (proto.package, _syntax(proto), proto.options, list(proto.service), list(proto.extension)) != \
				(other.package, _syntax(other), other.options, list(other.service), list(other.extension)):
			result.violations.append("file {} changed its package, syntax, options, services or extensions".format(name))
		result.messages("", proto.message_type, other.message_type)
		result.enums("", proto.enum_type, other.enum_type)
	for name, proto in new.items():
		if name in old:
			continue
		result.added.append("file {}".format(name))
		if _syntax(proto) != "proto2":
			result.violations.append("file {} is not proto2 like all game data".format(name))
	return result.added, result.violations
