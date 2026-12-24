#!/usr/bin/env python3
# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""The services of the realm (src/realm_server/services) are reached by messages only.

One day they run in processes of their own, so none of them may know a session, a world node or another
service. A forbidden include is where that starts.

    python tools/tests/test_realm_service_boundaries.py
"""

import os
import re
import unittest

REALM_DIR = os.path.normpath(os.path.join(os.path.dirname(__file__), "..", "..", "src", "realm_server"))
FORBIDDEN_FILES = {"player.h", "player_manager.h", "player_group.h", "world.h", "world_manager.h"}
FORBIDDEN_FOLDERS = {"sessions", "modules"}
INCLUDE = re.compile(r'^\s*#\s*include\s*["<]([^">]+)[">]', re.MULTILINE)


def find_violations(path, text):
	"""Forbidden includes of one file. `path` is relative to src/realm_server, with forward slashes."""
	parts = path.split("/")
	own_service = parts[1] if parts[0] == "services" and len(parts) > 2 else None
	violations = []
	for include in INCLUDE.findall(text):
		target = include.replace("\\", "/").split("/")
		name = target[-1]
		if name in FORBIDDEN_FILES or FORBIDDEN_FOLDERS.intersection(target[:-1]):
			violations.append(f"{path} includes {include}")
		elif "services" in target[:-1] or ".." in target:
			index = target.index("services") if "services" in target else len(target) - 3
			service = target[index + 1] if 0 <= index + 1 < len(target) - 1 else None
			if service not in (None, "..", own_service, "messaging") and not name.endswith("_messages.h"):
				violations.append(f"{path} includes {include}")
	return violations


class RealmServiceBoundariesTest(unittest.TestCase):
	def test_services_know_no_sessions_and_no_other_service(self):
		violations = []
		files = 0
		for folder in ("messaging", "services"):
			for root, _, names in os.walk(os.path.join(REALM_DIR, folder)):
				for name in names:
					if name.endswith((".h", ".cpp")):
						full = os.path.join(root, name)
						with open(full, encoding="utf-8") as file:
							violations += find_violations(os.path.relpath(full, REALM_DIR).replace("\\", "/"), file.read())
						files += 1
		self.assertGreater(files, 0)
		self.assertEqual(violations, [])

	def test_forbidden_includes_are_found(self):
		path = "services/channels/channel_service.cpp"
		for include in ("player.h", "realm_server/player_manager.h", "../../world.h", "sessions/whisper.h", "modules/guild_module.h",
				"services/directory/directory_service.h", "../directory/directory_service.h"):
			with self.subTest(include=include):
				self.assertEqual(len(find_violations(path, f'#include "{include}"\n')), 1)

	def test_messages_and_own_files_are_allowed(self):
		path = "services/channels/channel_service.cpp"
		for include in ("channel_rooms.h", "services/channels/channel_rooms.h", "services/directory/directory_messages.h",
				"../directory/directory_messages.h", "messaging/message_bus.h", "../../messaging/message_bus.h", "database.h", "base/typedefs.h"):
			with self.subTest(include=include):
				self.assertEqual(find_violations(path, f'#include "{include}"\n'), [])


if __name__ == "__main__":
	unittest.main()
