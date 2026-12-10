"""The client's ClientDB tables are byte copies of the editor's data tables of the same name.

A table changed in the editor but not mirrored leaves the client without the new entries; an
unknown faction template, for example, trips GameUnitC's m_factionTemplate assert as soon as a
unit using it comes into view. maps.data is the exception: the client stores it in its own,
smaller schema, so it is compared per map entry instead.
"""

import importlib
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
EDITOR_DATA = ROOT / "data" / "editor" / "data"
CLIENT_DB = ROOT / "data" / "client" / "ClientDB"

# Tables the client keeps in a schema of its own.
CLIENT_SCHEMA_TABLES = {"maps.data"}


@unittest.skipUnless(EDITOR_DATA.is_dir() and CLIENT_DB.is_dir(), "data submodules not checked out")
class ClientDbMirrorTests(unittest.TestCase):
    def test_mirrored_tables_match_the_editor(self):
        stale = []
        for client_file in sorted(CLIENT_DB.glob("*.data")):
            editor_file = EDITOR_DATA / client_file.name
            if client_file.name in CLIENT_SCHEMA_TABLES or not editor_file.is_file():
                continue
            if client_file.read_bytes() != editor_file.read_bytes():
                stale.append(client_file.name)
        self.assertEqual([], stale, "ClientDB tables differ from data/editor/data; copy the editor files over")

    def test_client_maps_match_the_editor_maps(self):
        sys.path.insert(0, str(ROOT / ".agents" / "skills" / "mmo-item-designer" / "scripts"))
        try:
            import proto_runtime
        finally:
            sys.path.pop(0)
        protoc = proto_runtime.find_protoc(ROOT)
        proto_dir = ROOT / "src" / "shared" / "client_data"
        with tempfile.TemporaryDirectory() as out:
            subprocess.check_call([str(protoc), f"-I{proto_dir}", f"--python_out={out}", str(proto_dir / "maps.proto")])
            sys.path.insert(0, out)
            try:
                sys.modules.pop("maps_pb2", None)
                maps_pb2 = importlib.import_module("maps_pb2")
            finally:
                sys.path.pop(0)

            def entries(path):
                maps = maps_pb2.Maps()
                maps.ParseFromString(path.read_bytes())
                result = {}
                for entry in maps.entry:
                    entry.DiscardUnknownFields()
                    result[entry.id] = entry.SerializeToString()
                return result

            editor = entries(EDITOR_DATA / "maps.data")
            client = entries(CLIENT_DB / "maps.data")
            sys.modules.pop("maps_pb2", None)

        self.assertEqual(sorted(editor), sorted(client), "map ids differ between editor and client")
        self.assertEqual([], [i for i in editor if editor[i] != client[i]], "client map entries differ from the editor")


if __name__ == "__main__":
    unittest.main()
