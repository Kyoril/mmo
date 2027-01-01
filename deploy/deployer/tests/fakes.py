# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""Shared test doubles for the deployer tests."""

import dataclasses
import datetime
import hashlib
import io
import json
import os
import subprocess
import tempfile
import zipfile
from pathlib import Path

from mmo_deployer.config import load_config

BASE_ENV = {
	"GITHUB_REPO": "Kyoril/mmo",
	"DATA_REPO_URL": "https://github.com/Kyoril/mmo-data",
	"PORTAINER_URL": "https://portainer.local",
	"PORTAINER_TOKEN": "token",
	"PORTAINER_STACK_ID": "7",
	"PORTAINER_ENDPOINT_ID": "2",
	"REALMS": json.dumps([{"name": "realm01", "url": "http://mmo-dev-realm-01:8092/", "password": "pw"}]),
	"LOGIN_URL": "http://mmo-dev-login:8090",
	"LOGIN_PASSWORD": "pw",
	"MYSQL_HOST": "host.docker.internal",
	"MYSQL_USER": "deployer",
	"MYSQL_PASSWORD": "secret",
	"BACKUP_DATABASES": "mmo_login,mmo_realm_01",
}


def make_config(tmp, **overrides):
	cfg = load_config(BASE_ENV)
	return dataclasses.replace(cfg, patch_root=Path(tmp) / "patch", state_dir=Path(tmp) / "state", **overrides)


class FakeClock:
	def __init__(self, start):
		self.current = start
		self.slept = 0

	def now(self):
		return self.current

	def sleep(self, seconds):
		self.current += datetime.timedelta(seconds=seconds)
		self.slept += seconds


def _can_symlink():
	"""True if a directory symlink can be created and atomically replaced, as flip_current does."""
	with tempfile.TemporaryDirectory() as tmp:
		try:
			os.symlink(tmp, os.path.join(tmp, "link"), target_is_directory=True)
			os.symlink(tmp, os.path.join(tmp, "link.new"), target_is_directory=True)
			os.replace(os.path.join(tmp, "link.new"), os.path.join(tmp, "link"))
			return True
		except (OSError, NotImplementedError):
			return False


# Windows cannot create symlinks without developer mode, and even with it cannot replace a
# directory symlink in place; the Linux CI gate runs these tests.
CAN_SYMLINK = _can_symlink()

SOURCE_TXT = (
	'version = 0\nroot = (type = "fs", from = ".", to = "", entries = {\n'
	'\t(type = "fs", from = "mmo_client.exe")\n'
	'\t(type = "fs", from = "Launcher.exe")\n'
	'\t(type = "fs", from = "../../data/client", to = "Data")\n})\n'
)


def git(repo, *args):
	return subprocess.run(
		["git", "-C", str(repo), "-c", "user.name=Test", "-c", "user.email=test@example.com"] + list(args),
		check=True, capture_output=True, text=True).stdout.strip()


def make_git_repo(path, files):
	"""Creates a repo at `path` with one commit holding `files` ({relative path: text}); returns its sha."""
	os.makedirs(path, exist_ok=True)
	git(path, "init", "-q")
	for name, text in files.items():
		full = os.path.join(path, name)
		os.makedirs(os.path.dirname(full), exist_ok=True)
		with open(full, "w", encoding="utf-8") as handle:
			handle.write(text)
	git(path, "add", "-A")
	git(path, "commit", "-q", "-m", "data")
	return git(path, "rev-parse", "HEAD")


def _zip(files):
	buffer = io.BytesIO()
	with zipfile.ZipFile(buffer, "w") as archive:
		for name, data in files.items():
			archive.writestr(name, data)
	return buffer.getvalue()


MACOS_CLIENT = {
	"mmo_client.app/": b"",
	"mmo_client.app/Contents/Info.plist": b"plist",
	"mmo_client.app/Contents/MacOS/mmo_client": b"mac client",
}


MACOS_LAUNCHER = {
	"Launcher.app/": b"",
	"Launcher.app/Contents/Info.plist": b"launcher plist",
	"Launcher.app/Contents/MacOS/Launcher": b"mac launcher",
}


def make_overlay(files, delete=(), warnings=(), schema=1):
	"""Returns the entries of a client-overlay.zip: the cooked files plus overlay.json."""
	manifest = {"schema": schema, "delete": list(delete), "warnings": list(warnings)}
	return dict(files, **{"overlay.json": json.dumps(manifest).encode("utf-8")})


def make_release_assets(commit, data_commit, binaries=None, source_txt=SOURCE_TXT, changes=None, sha_override=None,
		macos=None, macos_sha_override=None, overlay=None, overlay_sha_override=None):
	"""Returns {asset name: bytes} for a release: client-bin.zip and a matching release.json.

	macos: {zip entry: bytes} of a client-macos.zip to add (MACOS_CLIENT is a valid one).
	overlay: {zip entry: bytes} of a client-overlay.zip to add (see make_overlay).
	"""
	binaries = binaries if binaries is not None else {"mmo_client.exe": b"client", "Launcher.exe": b"launcher"}
	files = dict(binaries)
	if source_txt is not None:
		files = dict({"source.txt": source_txt}, **files)
	zip_bytes = _zip(files)
	manifest = {
		"schema": 1,
		"commit": commit,
		"image_tag": commit,
		"data_client_commit": data_commit,
		"data_editor_commit": "0" * 40,
		"created_at": "2026-10-07T00:50:00Z",
		"assets": {"client-bin.zip": {"sha256": sha_override or hashlib.sha256(zip_bytes).hexdigest(), "size": len(zip_bytes)}},
		"gate": {"passed": True, "steps": []},
		"changes": changes if changes is not None else ["fix(loot): roll on the right table"],
	}
	assets = {"client-bin.zip": zip_bytes}
	if macos is not None:
		macos_bytes = _zip(macos)
		manifest["assets"]["client-macos.zip"] = {
			"sha256": macos_sha_override or hashlib.sha256(macos_bytes).hexdigest(), "size": len(macos_bytes)}
		assets["client-macos.zip"] = macos_bytes
	if overlay is not None:
		overlay_bytes = _zip(overlay)
		manifest["assets"]["client-overlay.zip"] = {
			"sha256": overlay_sha_override or hashlib.sha256(overlay_bytes).hexdigest(), "size": len(overlay_bytes)}
		assets["client-overlay.zip"] = overlay_bytes
	assets["release.json"] = json.dumps(manifest).encode("utf-8")
	return assets


class FakeGitHub:
	def __init__(self):
		self.releases = []
		self.assets = {}
		self.list_error = None
		self.dispatches = []
		self.dispatch_error = None

	def dispatch_workflow(self, workflow, ref):
		self.dispatches.append((workflow, ref))
		if self.dispatch_error:
			raise self.dispatch_error

	def add_release(self, tag, commit, assets, created_at):
		release = {
			"tag_name": tag, "target_commitish": commit, "created_at": created_at, "draft": False,
			"assets": [{"name": name, "id": index} for index, name in enumerate(sorted(assets))],
		}
		for name, data in assets.items():
			self.assets[(tag, name)] = data
		self.releases.append(release)
		return release

	def list_releases(self, prefix):
		if self.list_error:
			raise self.list_error
		matching = [r for r in self.releases if r["tag_name"].startswith(prefix)]
		return sorted(matching, key=lambda r: r["created_at"], reverse=True)

	def newest_versioned_release(self, prefix):
		def version(release):
			return tuple(int(part) for part in release["tag_name"][len(prefix):].split("."))

		matching = [r for r in self.releases if r["tag_name"].startswith(prefix)]
		return max(matching, key=version) if matching else None

	def download_asset(self, release, name, dest):
		key = (release["tag_name"], name)
		if key not in self.assets:
			raise KeyError(name)
		with open(dest, "wb") as handle:
			handle.write(self.assets[key])

	def fetch_manifest(self, release, scratch_dir, name="release.json"):
		return json.loads(self.assets[(release["tag_name"], name)].decode("utf-8"))


def make_launcher_assets(version, binary=b"pinned launcher", sha_override=None, macos=None, macos_sha_override=None):
	"""Returns {asset name: bytes} for a launcher-v* release.

	macos: {zip entry: bytes} of a launcher-macos.zip to add (MACOS_LAUNCHER is a valid one).
	"""
	info = {"version": version, "commit": "f" * 40, "size": len(binary),
		"sha256": sha_override or hashlib.sha256(binary).hexdigest()}
	assets = {"Launcher.exe": binary}
	if macos is not None:
		macos_bytes = _zip(macos)
		info["macos"] = {"sha256": macos_sha_override or hashlib.sha256(macos_bytes).hexdigest(), "size": len(macos_bytes)}
		assets["launcher-macos.zip"] = macos_bytes
	assets["launcher-release.json"] = json.dumps(info).encode("utf-8")
	return assets


class FakeApi:
	def __init__(self, name, health=None, schedule_error=None):
		self.name = name
		self.health = health or (lambda: True)
		self.schedule_error = schedule_error
		self.schedule_result = True
		self.calls = []

	def uptime(self):
		self.calls.append("uptime")
		if not self.health():
			raise OSError("connection refused")
		return 10

	def schedule_shutdown(self, delay):
		self.calls.append(("shutdown", delay))
		if self.schedule_error:
			raise self.schedule_error
		return self.schedule_result

	def cancel_shutdown(self):
		self.calls.append("cancel")


class FakePortainer:
	def __init__(self, tag="old"):
		self.tag = tag
		self.deploys = []
		# Container states before any redeploy (what the shutdown wait sees)...
		self.states = {"realm_server_01": "exited", "world_node_01": "exited"}
		# ...and after one: a callable of the deployed tag, so a test can break only one release.
		self.deployed_states = lambda tag: {"realm_server_01": "running", "world_node_01": "running"}
		self.states_error = None
		self.ping_error = None
		self.redeploy_error = None
		self.redeploy_error_tags = None
		# Portainer carries on with an update whose request timed out: the tag still changes.
		self.redeploy_applies_despite_error = False

	def ping(self):
		if self.ping_error:
			raise self.ping_error

	def current_tag(self):
		return self.tag

	def redeploy(self, tag):
		self.deploys.append(tag)
		if self.redeploy_error and (self.redeploy_error_tags is None or tag in self.redeploy_error_tags):
			if self.redeploy_applies_despite_error:
				self.tag = tag
			raise self.redeploy_error
		self.tag = tag

	def service_states(self):
		if self.states_error:
			raise self.states_error
		if self.deploys:
			return dict(self.deployed_states(self.tag))
		return dict(self.states)


class FakeNotifier:
	def __init__(self):
		self.messages = []

	def send(self, text):
		self.messages.append(text)


class FakePatchDir:
	def __init__(self, root, releases, current=None):
		self.root = Path(root)
		self.release_set = set(releases)
		self.current = current
		self.flips = []
		self.pruned = []

	def has_release(self, sha):
		return sha in self.release_set

	def flip_current(self, sha):
		if sha not in self.release_set:
			raise FileNotFoundError(sha)
		self.flips.append(sha)
		self.current = sha

	def prune(self, keep, protect):
		self.pruned.append((keep, set(protect)))
		return []


class FakeStager:
	def __init__(self):
		self.staged = []
		self.error = None
		self.manifests = {}

	def stage(self, release):
		self.staged.append(release["target_commitish"])
		if self.error:
			raise self.error
		return self.manifests.get(release["target_commitish"], {"changes": ["fix(loot): roll on the right table"]})


class FakeMaintenance:
	def __init__(self, outcome="deployed", rollback_ok=True):
		self.outcome = outcome
		self.rollback_ok = rollback_ok
		self.runs = []
		self.rollbacks = []

	def run(self, state):
		self.runs.append(state.staged)
		return self.outcome

	def rollback_to(self, sha):
		self.rollbacks.append(sha)
		return self.rollback_ok
