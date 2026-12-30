#!/usr/bin/env python3
# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Which changes of the game data schema an approved wish may make: additions, nothing else."""

import importlib.util
import os
import sys
import unittest

sys.dont_write_bytecode = True

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(REPO_ROOT, "tools", "bugs"))

from bugloop import data_diff, proto_additions  # noqa: E402

PROTOC = data_diff.find_protoc(REPO_ROOT) or data_diff.find_protoc("H:/mmo")
SOURCE = """syntax = "proto2";
package mmo.proto;
enum Kind { A = 0; B = 1; D = 5; }
message Row {
	reserved 7, 20 to 30;
	required uint32 id = 1;
	optional string name = 2;
	optional int32 price = 3 [default = 5];
	oneof target { uint32 unit = 4; uint32 object = 5; }
	map<uint32, string> texts = 6;
	message Part { optional uint32 x = 1; }
}
message Rows { repeated Row entry = 1; }
"""


@unittest.skipUnless(PROTOC or importlib.util.find_spec("grpc_tools"), "needs a protobuf compiler")
class AdditionTests(unittest.TestCase):
	def check(self, old, new, **files):
		self.assertIn(old, SOURCE)
		after = dict({"rows.proto": SOURCE.replace(old, new)}, **{name + ".proto": text for name, text in files.items()})
		return proto_additions.check({"rows.proto": SOURCE}, after, PROTOC)

	def allowed(self, old, new, *expected, **files):
		added, violations = self.check(old, new, **files)
		self.assertEqual(violations, [])
		self.assertEqual(added, list(expected))

	def refused(self, old, new, text, **files):
		_, violations = self.check(old, new, **files)
		self.assertTrue(any(text in violation for violation in violations), violations)

	END = "	message Part {"

	def test_additions(self):
		self.allowed(self.END, "	optional uint32 dye = 8;\n" + self.END, "Row.dye = 8 (optional uint32)")
		self.allowed(self.END, "	repeated Part parts = 8;\n" + self.END, "Row.parts = 8 (repeated Part)")
		self.allowed(self.END, "	map<uint32, uint32> more = 8;\n" + self.END, "Row.more = 8 (repeated MoreEntry)")
		self.allowed("message Rows", "message Dye { required uint32 id = 1; }\nmessage Rows", "message Dye")
		self.allowed("D = 5;", "D = 5; E = 6;", "Kind.E = 6")
		self.allowed("x = 1;", "x = 1; optional uint32 y = 2;", "Row.Part.y = 2 (optional uint32)")
		self.allowed("message Rows", "enum Tone { WARM = 0; }\nmessage Rows", "enum Tone")
		self.allowed("message Rows", "message Rows", "file dyes.proto", dyes='syntax = "proto2";\npackage mmo.proto;\nmessage Dyes { }\n')

	def test_comments_and_order_do_not_matter(self):
		self.allowed("	optional string name = 2;\n	optional int32 price = 3 [default = 5];",
			"	// the price\n	optional int32 price = 3 [default = 5];\n	optional string name = 2;")

	def test_removed_or_renamed(self):
		self.refused("	optional string name = 2;\n", "", "Row.name = 2 was removed")
		self.refused("name = 2", "title = 2", "renamed to title")
		self.refused("message Rows", "message Lines", "message Rows was removed or renamed")
		self.refused("message Part { optional uint32 x = 1; }", "", "message Row.Part was removed")
		self.refused("enum Kind", "enum Sort", "enum Kind was removed or renamed")
		added, violations = proto_additions.check({"rows.proto": SOURCE}, {"lines.proto": SOURCE}, PROTOC)
		self.assertTrue(any("file rows.proto was removed" in violation for violation in violations))

	def test_changed_fields(self):
		self.refused("name = 2", "name = 9", "Row.name = 2 was removed or renumbered")
		self.refused("optional string name", "optional bytes name", "changed its type")
		self.refused("repeated Row entry", "repeated Row.Part entry", "changed its type")
		self.refused("optional string name", "repeated string name", "changed to repeated")
		self.refused("optional string name", "required string name", "changed to required")
		self.refused("default = 5", "default = 6", "changed its default")
		self.refused(" [default = 5]", "", "changed its default")
		self.refused("uint32 unit = 4;", "", "Row.unit = 4 was removed")

	def test_new_fields_that_break_old_data(self):
		self.refused(self.END, "	required uint32 dye = 8;\n" + self.END, "is required")
		self.refused("uint32 object = 5;", "uint32 object = 5; uint32 dye = 8;", "existing oneof")

	def test_reserved_numbers_stay_reserved(self):
		self.refused("reserved 7, 20 to 30;\n", "reserved 20 to 30;\n	optional uint32 dye = 7;\n", "no longer reserves 7")
		self.refused("20 to 30", "20 to 24, 26 to 30", "no longer reserves 20 to 30")
		self.allowed("20 to 30", "20 to 24, 25 to 31")
		self.refused(self.END, "	optional uint32 dye = 7;\n" + self.END, "cannot be compiled")

	def test_enum_values_only_at_the_end(self):
		self.refused("D = 5;", "C = 2; D = 5;", "not at the end")
		self.refused("D = 5;", "D = 5; C = 2;", "not a new highest number")
		self.refused("B = 1;", "", "existing values changed")

	def test_file_level_changes(self):
		self.refused("package mmo.proto;", "package mmo.other;", "changed its package")
		self.refused("message Rows", "message Rows", "not proto2", dyes='syntax = "proto3";\npackage mmo.proto;\nmessage Dyes { }\n')
		self.refused("message Rows", "message Rows", "cannot be compiled", dyes='syntax = "proto2";\npackage mmo.proto;\nmessage Rows { }\n')

	def test_it_fails_closed(self):
		self.refused("message Rows {", "message Rows ", "cannot be compiled")
		self.assertTrue(proto_additions.check({"a.proto": SOURCE}, {"../a.proto": SOURCE}, PROTOC)[1])

	def test_the_real_schemas_compile(self):
		folder = os.path.join(REPO_ROOT, "src", "shared", "proto_data")
		sources = {}
		for name in os.listdir(folder):
			if name.endswith(".proto"):
				with open(os.path.join(folder, name), encoding="utf-8") as handle:
					sources[name] = handle.read()
		self.assertEqual(proto_additions.check(sources, dict(sources), PROTOC), ([], []))


class NoCompilerTests(unittest.TestCase):
	def test_without_a_compiler_nothing_passes(self):
		original = proto_additions._command

		def missing(protoc):
			raise proto_additions.SchemaError("no protobuf compiler")

		proto_additions._command = missing
		self.addCleanup(setattr, proto_additions, "_command", original)
		self.assertTrue(proto_additions.check({"a.proto": SOURCE}, {"a.proto": SOURCE}, "nowhere")[1])


if __name__ == "__main__":
	unittest.main()
