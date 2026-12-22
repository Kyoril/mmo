# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""The default key bindings lead to actions that exist and do something."""
import re
import unittest
import xml.etree.ElementTree as ElementTree
from pathlib import Path

CLIENT = Path(__file__).resolve().parents[2] / "data" / "client"


def default_bindings():
    text = (CLIENT / "Config" / "DefaultBindings.cfg").read_text(encoding="utf-8")
    return re.findall(r"^bind\s+(\S+)\s+(\S+)", text, re.MULTILINE)


def handlers():
    root = ElementTree.parse(CLIENT / "Interface" / "Bindings.xml").getroot()
    return {binding.get("name"): binding.text or "" for binding in root.iter("Binding")}


def body(handler):
    """What is between the function's head and its end, without comments."""
    code = re.sub(r"--[^\n]*", "", handler)
    match = re.search(r"function\s*\([^)]*\)(.*)\bend\b", code, re.DOTALL)
    return match.group(1).strip() if match else ""


class DefaultBindings(unittest.TestCase):
    def test_dash_has_a_key(self):
        self.assertIn(("F", "DASH"), default_bindings())

    def test_no_key_is_bound_twice(self):
        keys = [key for key, _ in default_bindings()]
        self.assertEqual(sorted(keys), sorted(set(keys)))

    def test_every_bound_action_does_something(self):
        actions = handlers()
        for key, action in default_bindings():
            with self.subTest(key=key, action=action):
                self.assertIn(action, actions)
                self.assertTrue(body(actions[action]), f"{action} has an empty handler")


if __name__ == "__main__":
    unittest.main()
