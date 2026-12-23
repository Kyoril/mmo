# Game data diff: design

Approved by the maintainer on 2026-12-23.

## Why

The game data (`data/editor/data/*.data`, `data/client/ClientDB/*.data`) is binary protobuf. Git shows
no difference and cannot merge it, and the patch notes only learn about new and renamed entries: a
changed number is missing unless somebody wrote it into a commit message.

## Goals

- See what changed between two commits, branches or nightlies in terms of the game: names instead of
  ids, "Cast time: 2.5 s -> 3 s" instead of `casttime 2500 -> 3000`.
- The nightly patch notes get the changed values players notice.
- `git diff` shows data files as text, `git merge` merges them by entry and field.

Non-goals: a second, textual copy of the data in git; a comparison view in the editor (could come
later on the same library); changing the bug loop.

## Approaches

1. **One tool on top of the bug loop's `data_diff.py` and `data_merge.py`** (chosen): the decoding and
   the three-way merge exist and are tested, only the translation into readable facts is new.
2. JSON next to the binary files: readable everywhere, but two copies that can drift apart.
3. A comparison view in the editor: does not help the unattended patch notes.

## Design

`tools/data_diff/`:

- `gamedata_schema.py` compiles the schemas (protoc of the build, else `grpc_tools`) and reads enum
  names from the C++ headers, so no table has to be kept in step by hand.
- `gamedata_facts.py` turns an entry into `{label: value}` with resolved names. Only what a player can
  notice becomes a fact. Positions, rotations, flags and internal links do not.
- `gamedata_diff.py` compares the facts of two versions and renders them. Each side is translated with
  its own names. The same change on several entries becomes one line. Entries that changed only in
  internal fields are counted, never silently dropped.
- `gamedata.py` is the command line: `diff`, `textconv`, `merge`, `setup`.

Patch notes: `tools/release/data_changes.py` adds the rendered changes to the model's input, limited to
20,000 characters. When it is too long, it says what was left out. A failure leaves the notes as they
were before: a release never fails because of them.

Git: `setup` registers a diff and a merge driver in the two data repositories of a checkout, through
`git config` and `info/attributes`. No data commit is needed. A conflict keeps our version, names the
entry and field on stderr and leaves the file unmerged.
