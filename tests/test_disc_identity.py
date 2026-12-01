"""Exercise regional selection without including any retail program or assets."""
import hashlib
from pathlib import Path
import struct
import sys
import tempfile
import unittest
import zlib
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
from disc_build import inspect_disc
from tools.regions import Release
from wiikit.gcdisc import GC_MAGIC, walk_fst


def synthetic_disc(game_id, version, code):
    image = bytearray(0x440)
    image[:6] = game_id.encode("ascii")
    image[7] = version
    struct.pack_into(">I", image, 0x1c, GC_MAGIC)
    struct.pack_into(">I", image, 0x420, len(image))
    dol = bytearray(0x100)
    struct.pack_into(">I", dol, 0, len(dol))
    struct.pack_into(">I", dol, 0x90, len(code))
    dol.extend(code)
    return bytes(image + dol), hashlib.sha256(dol).hexdigest()


class TestDiscIdentity(unittest.TestCase):
    def test_id_revision_and_executable_must_agree(self):
        europe, eu_hash = synthetic_disc("GXRP08", 0, b"test EU")
        eu = Release("GXRP08", eu_hash, "eu")
        with tempfile.TemporaryDirectory() as tmp, patch("tools.regions.EUROPEAN", eu):
            path = Path(tmp) / "arbitrary-name.iso"
            path.write_bytes(europe)
            self.assertEqual(inspect_disc(path), eu)
            for game_id, version, code in (("GXRE08", 0, b"test EU"), ("GXRP08", 0, b"corrupt"),
                                           ("GXRP08", 1, b"test EU"), ("WRONG0", 0, b"test EU")):
                with self.subTest(game_id=game_id, version=version, code=code):
                    path.write_bytes(synthetic_disc(game_id, version, code)[0])
                    with self.assertRaises(ValueError):
                        inspect_disc(path)

    def test_gcz_reads_mixed_blocks_and_checks_their_integrity(self):
        from contextlib import closing
        from wiikit.gcdisc import open_disc
        raw = bytes(range(64))
        compressed = zlib.compress(bytes(64))
        header = struct.pack("<IIQQII", 0xb10bc001, 0, len(raw + compressed), 103, 64, 2)
        tables = struct.pack("<QQII", 1 << 63, len(raw), zlib.adler32(raw), zlib.adler32(compressed))
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "test.gcz"
            path.write_bytes(header + tables + raw + compressed)
            with closing(open_disc(path)) as disc:
                disc.seek(60)
                self.assertEqual(disc.read(60), raw[60:] + bytes(39))
                disc.seek(0)
                self.assertEqual(disc.read(64), raw)
            path.write_bytes(path.read_bytes()[:-1] + b"!")
            with closing(open_disc(path)) as disc, self.assertRaisesRegex(ValueError, "checksum"):
                disc.read()

    def test_disc_filenames_stay_in_the_extraction_directory(self):
        entries = struct.pack(">6I", 0x01000000, 0, 2, 0, 0, 4)
        self.assertEqual(list(walk_fst(entries + b"file\0", 0)), [("file", 0, 4)])
        for name in (b"", b"..", b".", b"/outside", b"a/b", b"a\\b"):
            with self.subTest(name=name), self.assertRaises(ValueError):
                list(walk_fst(entries + name + b"\0", 0))


if __name__ == "__main__":
    unittest.main()
