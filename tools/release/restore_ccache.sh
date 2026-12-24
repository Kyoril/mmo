#!/usr/bin/env bash
# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
#
# Unpacks the newest compiler cache that "Linux Servers" (.github/workflows/ccpp.yml) saved on develop.
# It travels as a workflow artifact, not through actions/cache: the Docker layers keep that store
# (10 GB per repository) full, and the oldest entries fall out of it.
#
# Without a cache the build is only slower, so nothing here may fail the job.
#
# Usage: GH_TOKEN=... CCACHE_DIR=... tools/release/restore_ccache.sh <owner/name> [artifact]
set -uo pipefail

repo="$1"
name="${2:-ccache-linux}"

cold() {
	echo "::warning::no compiler cache ($1), building from scratch"
	exit 0
}

mkdir -p "$CCACHE_DIR"
# Only what this repository's own develop runs saved: a pull request from a fork can upload an
# artifact of the same name, and its object files must not end up in the gate.
id=$(gh api "repos/$repo/actions/artifacts?name=$name&per_page=30" --jq '
	[.artifacts[] | select(.expired | not)
		| select(.workflow_run.head_branch == "develop" and .workflow_run.head_repository_id == .workflow_run.repository_id)]
	| sort_by(.created_at) | last | .id // empty') || cold "listing failed"
if [ -z "$id" ]; then cold "none saved yet"; fi

archive=$(mktemp -d)
trap 'rm -rf "$archive"' EXIT
timeout 300 gh api "repos/$repo/actions/artifacts/$id/zip" > "$archive/cache.zip" || cold "download failed"
python3 -m zipfile -e "$archive/cache.zip" "$archive" || cold "broken download"
tar -xf "$archive/ccache.tar" -C "$CCACHE_DIR" || cold "broken archive"
echo "compiler cache restored from artifact $id ($(du -sh "$CCACHE_DIR" | cut -f1))"
