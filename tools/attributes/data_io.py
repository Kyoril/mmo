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
        for name in ("attributes", "classes", "unit_classes", "items", "units"):
            _MODULES[name] = importlib.import_module(f"{name}_pb2")
    return _MODULES


def read(module, container, file_name):
    message = getattr(module, container)()
    message.ParseFromString((EDITOR / file_name).read_bytes())
    return message
