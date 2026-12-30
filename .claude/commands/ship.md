---
description: Merge the current feature branch into develop after a green fast gate (runs it if needed), then push develop.
---

Merge the current feature branch into develop. The merge tier is the fast gate (protocol
check, build, unit tests, tool tests; Windows only). Linux and E2E run nightly on develop
and before releases (/release), not here. After the merge, develop is pushed.

## Step 0

Record the current branch name — every `<branch>` below means that name.

## Preconditions — refuse (say which check failed) and STOP unless both hold:

1. Current branch is not `develop`.
2. `git status --porcelain` prints nothing. (The gate stamps HEAD; uncommitted work would
   ride along unchecked.) Submodule pointer changes must be committed too.

## Gate

1. Read `tools/gate/last_report.json`. It satisfies the merge if it exists, `passed` is
   `true`, `commit` equals `git rev-parse HEAD`, and `dirty` is `false` — fast or full tier.
   That `develop` has moved on since is no reason to run it again unless the merge conflicts.
   A report without the `dirty` field (written before it existed) does not satisfy this;
   rerun the fast gate.
2. Otherwise run `powershell -NoProfile -ExecutionPolicy Bypass -File tools/gate/verify.ps1 -Tier fast`.
   If it is red, report it exactly as /gate does (failing step, quoted log lines) and STOP.
3. Run `python tools/gate/serialization_warning.py`. If it prints anything, show it and ask
   the user whether the listed edits change a packet's wire format without a protocol
   version bump. If they confirm it IS a wire-format change without a protocol version
   bump, STOP without merging and tell them to bump `mmo::auth::ProtocolVersion` and/or
   `mmo::game::ProtocolVersion`, then run `python tools/protocol_version_check.py --update`
   (see CLAUDE.md "Network Protocol Changes"). Merge only if they say it is not a wire
   change or the bump is already in.

## Merge

0. `git fetch origin`. If the local `develop` is behind `origin/develop`, fast-forward it first in the checkout that
   holds it (`git merge --ff-only origin/develop`). If that is refused, STOP and report the diverged branches.
1. Find the checkout holding develop: in `git worktree list --porcelain`, the `worktree`
   line of the block containing `branch refs/heads/develop`.
   - Held by another checkout `<X>`: if `<X>` is not `H:/mmo` and may belong to a live
     session, ask the user before merging there. Before merging, check that `<X>` has no
     merge/rebase in progress (`git -C <X> status` must not mention an unmerged state or
     "rebase in progress"). Unrelated local modifications in `<X>` are fine (git refuses the
     merge if they would be overwritten — then report it and STOP). Then
     `git -C <X> merge --no-ff <branch> -m "Merge <branch> (gate green at <first 8 chars of report commit>)"`
     and `git checkout --detach` in the current checkout.
   - Held by nobody: `git checkout develop` here, then the same `git merge --no-ff ...`.
     If the current checkout is a `.claude/worktrees/*` worktree, `git checkout --detach`
     afterwards so develop is free for other checkouts.
2. If the branch changed a submodule pointer, run
   `git -C <checkout that merged> -c protocol.file.allow=always submodule update` so that
   checkout is not left dirty. If that checkout is `H:/mmo` or another checkout the user
   works in, ask the user first: the update can detach their submodule branch (e.g.
   `data/editor` on `master`).
3. `git branch -d <branch>` only after the current checkout is no longer on `<branch>`
   (it was detached or switched to develop above).
4. Push from the checkout that merged: `git push --recurse-submodules=check origin develop`.
   - The check refuses a data commit GitHub does not have: report it and STOP, the user pushes the data repository.
   - Rejected because `origin/develop` moved: `git fetch origin`, `git merge origin/develop`, push once more. A
     conflict is reported, not resolved.
5. Report the merge commit hash and whether the push went through, and remind the user that Linux and E2E for it run in tonight's
   nightly gate (or now via /release if they intend to publish).

## Hard rules

- Push only `develop`, only after a green gate and the merge above. No other branch or repository.
- NEVER use `--force`, `git reset`, or history rewrites to satisfy a precondition.
- If the merge conflicts, `git merge --abort` in that checkout, return to the feature
  branch, and report the conflict instead of resolving it silently.
