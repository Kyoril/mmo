#!/usr/bin/env python3
# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""Decides which steps of the fast gate a change needs, from the files it changes.

    python tools/gate/select_steps.py [--base <ref>]

The fast gate ran every step for every change: a one-line fix in a Python tool waited half an
hour for the Windows and Linux C++ builds and their test suites. Now a change runs what it can
affect:

    only documentation (*.md, docs/)       protocol check only
    tools/<area>/... (Python tools)        the tool tests of that area
    tools/gate/, tools/tests/ helpers      every tool test
    data/client, data/editor               every tool test (the data tests read them)
    e2e/                                   the tool tests that name it, no C++ build
    deploy/                                the deployer tests; the texture limits also their data test
    src/                                   the C++ build and tests, and the tool tests of tools
                                           that read src/
    anything else (deps/, cmake/,
    CMakeLists.txt, .github/, ...)         every step

The files are the merge base with --base up to HEAD, plus uncommitted ones. The base is the local
develop: what is merged there has passed its own gate, also when it is not pushed yet. For a HEAD
that develop already contains it is origin/develop, so a gate on develop itself never sees "no change". If
git cannot answer, every step runs. The full tier (nightly, release) never uses this: it runs
everything. Prints a JSON object:

    {"cpp": bool, "tool_tests": "all" | "none" | [module, ...], "deployer": bool,
     "files": int, "reason": str}
"""

from __future__ import annotations

import argparse
import json
import os
import re
import subprocess
import sys

TESTS_DIR = os.path.join("tools", "tests")
# Changes in these parts of tools/ can affect any tool test.
ALL_TOOL_TESTS = ("tools/gate/", "tools/tests/__init__.py")
# Data the tool tests read.
DATA_ROOTS = ("data/client", "data/editor")
DOC_SUFFIXES = (".md",)
DOC_ROOTS = ("docs/",)
QUOTES = "[\"'/\\\\]"


def changed_files(base: str, cwd: str = ".") -> list[str] | None:
	"""Files changed since the merge base with `base`, committed or not; None when git cannot tell."""
	def git(*args):
		proc = subprocess.run(["git", *args], cwd=cwd, capture_output=True, text=True, encoding="utf-8", errors="replace")
		if proc.returncode != 0:
			raise RuntimeError(proc.stderr.strip())
		return proc.stdout

	try:
		merge_base = git("merge-base", "HEAD", base).strip()
		# A checkout may set diff.ignoreSubmodules=all, which would hide a new data/client or data/editor
		# commit. "dirty" still reports a moved pointer, only not loose files inside the submodule.
		files = set(git("diff", "--ignore-submodules=none", "--name-only", merge_base, "HEAD").splitlines())
		for line in git("status", "--porcelain", "--untracked-files=all", "--ignore-submodules=dirty").splitlines():
			path = line[3:].strip().strip('"')
			if " -> " in path:
				path = path.split(" -> ", 1)[1]
			files.add(path)
	except (OSError, RuntimeError):
		return None
	return sorted(path.replace("\\", "/") for path in files if path)


def default_base(cwd: str = ".") -> str:
	"""The local develop, or origin/develop when there is none or it already contains HEAD."""
	try:
		contained = subprocess.run(["git", "merge-base", "--is-ancestor", "HEAD", "develop"], cwd=cwd, capture_output=True).returncode
	except OSError:
		contained = 0
	# 1 is "no"; 0 is "yes", anything else an error such as a missing branch.
	return "develop" if contained == 1 else "origin/develop"


def _area(path: str) -> str | None:
	"""The area of a tools/ file: its first directory under tools/, or the stem of a top-level script."""
	parts = path.split("/")
	if len(parts) < 2 or parts[0] != "tools":
		return None
	if len(parts) == 2:
		return os.path.splitext(parts[1])[0]
	return parts[1]


def _imports(source: str, module: str) -> bool:
	name = re.escape(module)
	return re.search(r"(^|\s)(import|from)\s+" + name + r"(\s|$|\.|,)", source, re.MULTILINE) is not None


def _mentions(source: str, area: str) -> bool:
	"""True when a test's source names the area as a path segment or a quoted name ("bugs",
	tools/world, parents[1] / "world") or imports the module of a top-level script."""
	name = re.escape(area)
	return re.search(QUOTES + name + "[\"'/\\\\.]", source) is not None or _imports(source, area)


def _read(path: str) -> str:
	with open(path, encoding="utf-8", errors="replace") as handle:
		return handle.read()


def tool_test_modules(areas: set[str], tests_dir: str = TESTS_DIR) -> list[str]:
	"""Test modules that name one of `areas`, themselves or through a helper module of tests_dir they
	import (world_fixtures puts tools/world on the path for most world tests)."""
	names = sorted(os.listdir(tests_dir))
	helpers = {name[:-3]: _read(os.path.join(tests_dir, name)) for name in names
		if name.endswith(".py") and not name.startswith("test_")}
	modules = []
	for name in names:
		if not (name.startswith("test_") and name.endswith(".py")):
			continue
		source = _read(os.path.join(tests_dir, name))
		used = [text for helper, text in helpers.items() if _imports(source, helper)]
		if any(_mentions(text, area) for text in [source] + used for area in areas):
			modules.append(name[:-3])
	return modules


def areas_reading_sources(tools_dir: str = "tools") -> set[str]:
	"""The tools areas with a Python file that names src/, so a C++ change can affect their tests."""
	areas = set()
	for folder, folders, names in os.walk(tools_dir):
		folders[:] = [name for name in folders if name not in ("tests", "__pycache__", "logs", "reports")]
		for name in names:
			path = os.path.join(folder, name)
			if name.endswith(".py") and _mentions(_read(path), "src"):
				areas.add(_area("tools/" + os.path.relpath(path, tools_dir).replace("\\", "/")))
	return areas


def select(files: list[str] | None, tests_dir: str = TESTS_DIR, tools_dir: str = "tools") -> dict:
	everything = {"cpp": True, "tool_tests": "all", "deployer": True}
	if files is None:
		return dict(everything, files=0, reason="git could not list the changed files: every step runs")
	deployer = False
	all_tools = False
	sources = False
	areas: set[str] = set()
	own_tests: set[str] = set()
	unknown = []
	for path in files:
		if path.endswith(DOC_SUFFIXES) or path.startswith(DOC_ROOTS):
			continue
		if path.startswith(DATA_ROOTS) or path.startswith(ALL_TOOL_TESTS):
			all_tools = True
		elif path.startswith("tools/tests/"):
			name = os.path.basename(path)
			if name.startswith("test_") and name.endswith(".py"):
				own_tests.add(name[:-3])
			elif name.endswith(".py"):
				# A helper (world_fixtures): every test that imports it.
				areas.add(name[:-3])
			else:
				all_tools = True
		elif path.startswith("tools/"):
			areas.add(_area(path))
		elif path.startswith("e2e/"):
			areas.add("e2e")
		elif path.startswith("src/"):
			sources = True
		elif path.startswith("deploy/"):
			deployer = True
			if path == "deploy/patch/texture_limits.txt":
				own_tests.add("test_texture_limits")
		else:
			unknown.append(path)
	if unknown:
		return dict(everything, files=len(files), reason="changes outside src/, e2e/, tools/, data/, deploy/ and docs ({}{}): every step runs".format(
			", ".join(unknown[:3]), ", ..." if len(unknown) > 3 else ""))
	if sources:
		areas |= areas_reading_sources(tools_dir) | {"src"}
	if all_tools:
		tool_tests = "all"
	else:
		modules = set(tool_test_modules(areas, tests_dir))
		modules |= {name for name in own_tests if os.path.exists(os.path.join(tests_dir, name + ".py"))}
		tool_tests = sorted(modules) or "none"
	parts = []
	if tool_tests == "all":
		parts.append("every tool test")
	elif tool_tests != "none":
		parts.append("{} tool test module(s) for {}".format(len(tool_tests), ", ".join(sorted(areas | own_tests))))
	if deployer:
		parts.append("the deployer tests")
	reason = ("C++ change: the C++ build and tests" + (", " if parts else "") + ", ".join(parts)) if sources else "no C++ change: " + (", ".join(parts) if parts else "nothing beyond the protocol check")
	return {"cpp": sources, "tool_tests": tool_tests, "deployer": deployer, "files": len(files), "reason": reason}


def main(argv=None) -> int:
	parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
	parser.add_argument("--base", default=None)
	args = parser.parse_args(argv)
	print(json.dumps(select(changed_files(args.base or default_base()))))
	return 0


if __name__ == "__main__":
	sys.exit(main())
