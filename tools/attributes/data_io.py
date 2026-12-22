# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""Loading of the protobuf modules and data tables shared by the attribute tools."""

import importlib
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
EDITOR = ROOT / "data/editor/data"
CLIENT_DB = ROOT / "data/client/ClientDB"
sys.path.insert(0, str(ROOT / ".agents/skills/mmo-spell-designer/scripts"))
from proto_runtime import find_protoc  # noqa: E402

_MODULES = {}


def find_any_protoc():
    try:
        return find_protoc(ROOT)
    except FileNotFoundError:
        common = subprocess.run(["git", "-C", str(ROOT), "rev-parse", "--path-format=absolute",
                                 "--git-common-dir"], capture_output=True, text=True, check=True)
        return find_protoc(Path(common.stdout.strip()).parent)


def load_modules():
    if not _MODULES:
        out = Path(tempfile.mkdtemp(prefix="attributes_proto_"))
        proto_dir = ROOT / "src/shared/proto_data"
        subprocess.run([str(find_any_protoc()), f"-I{proto_dir}", f"--python_out={out}",
                        *sorted(p.name for p in proto_dir.glob("*.proto"))], check=True, cwd=proto_dir)
        sys.path.insert(0, str(out))
        for proto in proto_dir.glob("*.proto"):
            _MODULES[proto.stem] = importlib.import_module(f"{proto.stem}_pb2")
    return _MODULES


def read(module, container, file_name):
    message = getattr(module, container)()
    message.ParseFromString((EDITOR / file_name).read_bytes())
    return message


def read_all():
    """(table name, table) of every editor table whose schema has the name of its file."""
    for path in sorted(EDITOR.glob("*.data")):
        module = load_modules().get(path.stem)
        if module:
            # e.g. spells.data holds a Spells message, model_data.data a ModelDatas message
            names = (path.stem.replace("_", ""), path.stem.replace("_", "") + "s")
            container = next(name for name in module.DESCRIPTOR.message_types_by_name if name.lower() in names)
            yield path.stem, read(module, container, path.name)
