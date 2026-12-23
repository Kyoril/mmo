# Game data differences

The game data (`data/editor/data/*.data`, `data/client/ClientDB/*.data`) is binary protobuf. This
tool shows what changed in it, feeds the changed values to the patch notes and lets git diff and
merge it. It needs Python with `protobuf` and either a built `protoc` or `grpcio-tools`.

## What changed in the game?

```powershell
python tools/data_diff/gamedata.py diff                                        # newest nightly -> files on disk
python tools/data_diff/gamedata.py diff nightly-0.3.0.5217 nightly-0.3.0.5266  # two nightlies
python tools/data_diff/gamedata.py diff develop feature/x --catalog spells     # one data file of a branch
python tools/data_diff/gamedata.py diff develop feature/x --raw                # every field, untranslated
```

    ### Spells
    - Frostbolt (Rank 1) [Mage]: Effect School Damage: bonus factor 0.357 -> bonus factor 0.48

Versions are commits, branches or tags of the main repository, or commits of `data/editor`. The brackets
say whose spell it is. A change that three or more entries share is one line. Only what a player can
notice is translated (`gamedata_facts.py`). Entries that changed in other fields are counted, and
data files without a translation are named at the end; `--raw` shows both.

## git diff and git merge

```powershell
python tools/data_diff/gamedata.py setup            # once per checkout; --remove takes it out
```

This registers two drivers in the local git config of `data/client` and `data/editor`; nothing is
committed. The commands in there point at this checkout's copy of the tool. Afterwards
`git diff` shows data files as text and `git merge` merges them by entry and field.

A conflict names the entry and field, keeps our version in the working tree and leaves the file
unmerged. Two cases need care:

- **Id collision:** both sides added a different entry with the same id. One has to be renumbered,
  together with everything that refers to it, also in files that merged without a conflict.
- `data/client/ClientDB` holds byte copies of the editor's files. Resolve a conflict in
  `data/editor` and copy the result.

## Patch notes

`tools/release/data_changes.py` passes the same text, at most 20,000 characters, to the model that writes
the nightly's notes, see [docs/versioning.md](../../docs/versioning.md). To make a new field visible
there, add it to the catalog's function in `gamedata_facts.py`.

Tests: `python -m unittest tools.tests.test_gamedata_diff`.
