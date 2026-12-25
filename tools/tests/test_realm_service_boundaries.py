#!/usr/bin/env python3
# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""The services of the realm (src/realm_server/services) are reached by messages only.

One day they run in processes of their own, so none of them may know a session, a world node or another
service, and no session or module may know a service or the REST API. A forbidden include is where that starts.

    python tools/tests/test_realm_service_boundaries.py
"""

import os
import re
import unittest

REALM_DIR = os.path.normpath(os.path.join(os.path.dirname(__file__), "..", "..", "src", "realm_server"))
FORBIDDEN_FILES = {"player.h", "player_manager.h", "world.h", "world_manager.h"}
FORBIDDEN_FOLDERS = {"sessions", "modules"}
REST_FILES = {"web_client.h", "web_service.h", "cluster_report.h", "rest_forms.h"}
# What only the hub has, besides the services.
HUB_FILES = REST_FILES | {"hub.h", "login_connector.h", "node_server.h"}
PARTS = ("services", "sessions", "modules")
INCLUDE = re.compile(r'^\s*#\s*include\s*["<]([^">]+)[">]', re.MULTILINE)


def find_violations(path, text):
	"""Forbidden includes of one file. `path` is relative to src/realm_server, with forward slashes."""
	parts = path.split("/")
	is_worker = parts[0] in ("sessions", "modules", "worker.h", "worker.cpp")
	is_hub = parts[0] in ("hub.h", "hub.cpp")
	is_program = parts[0] in ("program.h", "program.cpp")
	own_service = parts[1] if parts[0] == "services" and len(parts) > 2 else None
	violations = []
	for include in INCLUDE.findall(text):
		target = include.replace("\\", "/").split("/")
		name = target[-1]
		if is_worker:
			# The library of the REST API is called web_services.
			if (name in HUB_FILES and "web_services" not in target) or ("services" in target[:-1] and not name.endswith("_messages.h")):
				violations.append(f"{path} includes {include}")
			continue
		if is_program:
			if name in FORBIDDEN_FILES or name in HUB_FILES - {"hub.h"} or set(PARTS).intersection(target[:-1]):
				violations.append(f"{path} includes {include}")
			continue
		if is_hub:
			if name in FORBIDDEN_FILES or name == "worker.h" or FORBIDDEN_FOLDERS.intersection(target[:-1]):
				violations.append(f"{path} includes {include}")
			continue
		if name in FORBIDDEN_FILES or FORBIDDEN_FOLDERS.intersection(target[:-1]):
			violations.append(f"{path} includes {include}")
		elif "services" in target[:-1] or ".." in target:
			index = target.index("services") if "services" in target else len(target) - 3
			service = target[index + 1] if 0 <= index + 1 < len(target) - 1 else None
			if service not in (None, "..", own_service, "messaging") and not name.endswith("_messages.h"):
				violations.append(f"{path} includes {include}")
	return violations


class RealmServiceBoundariesTest(unittest.TestCase):
	def check(self, folders):
		violations = []
		files = 0
		for folder in folders:
			for root, _, names in os.walk(os.path.join(REALM_DIR, folder)):
				for name in names:
					if name.endswith((".h", ".cpp")):
						full = os.path.join(root, name)
						with open(full, encoding="utf-8") as file:
							violations += find_violations(os.path.relpath(full, REALM_DIR).replace("\\", "/"), file.read())
						files += 1
		self.assertGreater(files, 0)
		self.assertEqual(violations, [])

	def test_services_know_no_sessions_and_no_other_service(self):
		self.check(("messaging", "services"))

	def test_sessions_know_only_the_messages_of_services(self):
		self.check(("sessions", "modules"))
		for name in sorted(FORBIDDEN_FILES):
			self.assertTrue(os.path.exists(os.path.join(REALM_DIR, "sessions", name)), f"{name} belongs into sessions/")

	def test_program_knows_only_hub_and_worker(self):
		for name in ("program.h", "program.cpp", "hub.h", "hub.cpp", "worker.h", "worker.cpp"):
			with open(os.path.join(REALM_DIR, name), encoding="utf-8") as file:
				self.assertEqual(find_violations(name, file.read()), [])

	def test_includes_of_program_hub_and_worker(self):
		for path, include, count in (("program.cpp", "hub.h", 0), ("program.cpp", "worker.h", 0), ("program.cpp", "messaging/message_bus.h", 0),
				("program.cpp", "services/gate/gate_messages.h", 1), ("program.cpp", "sessions/realm_state.h", 1), ("program.cpp", "modules/pet_module.h", 1),
				("program.cpp", "login_connector.h", 1), ("hub.cpp", "services/gate/gate_service.h", 0), ("hub.cpp", "login_connector.h", 0),
				("hub.h", "sessions/realm_state.h", 1), ("hub.cpp", "modules/pet_module.h", 1), ("hub.cpp", "worker.h", 1),
				("worker.cpp", "sessions/player.h", 0), ("worker.cpp", "services/directory/directory_messages.h", 0),
				("worker.cpp", "services/directory/directory_service.h", 1), ("worker.h", "hub.h", 1), ("worker.cpp", "nodes/node_server.h", 1)):
			with self.subTest(path=path, include=include):
				self.assertEqual(len(find_violations(path, f'#include "{include}"\n')), count)

	def test_only_the_bus_knows_the_number_of_the_worker(self):
		files = 0
		for root, _, names in os.walk(REALM_DIR):
			for name in names:
				if not name.endswith((".h", ".cpp")) or os.path.basename(root) == "messaging":
					continue
				with open(os.path.join(root, name), encoding="utf-8") as file:
					self.assertNotIn("LocalWorker", file.read(), f"{name}: ask the bus for its worker")
				files += 1
		self.assertGreater(files, 0)

	def test_includes_of_sessions(self):
		for path in ("sessions/player.cpp", "modules/placement_module.cpp"):
			for include, count in (("services/placement/shard_service.h", 1), ("../services/placement/shard_service.h", 1), ("web_service.h", 1),
					("cluster_report.h", 1), ("services/placement/placement_messages.h", 0), ("sessions/world.h", 0), ("player.h", 0),
					("login_connector.h", 1), ("messaging/message_bus.h", 0)):
				with self.subTest(path=path, include=include):
					self.assertEqual(len(find_violations(path, f'#include "{include}"\n')), count)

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
