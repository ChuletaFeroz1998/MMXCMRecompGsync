"""Exercise disc-free rebuilds and release channel selection with synthetic inputs."""
import base64
import hashlib
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / "scripts"), str(ROOT / "release")]
import disc_build
from tools.regions import Release
from test_disc_identity import synthetic_disc
import update_tools


class LauncherUpdates(unittest.TestCase):
    def test_production_and_offline_channels(self):
        key = base64.b64encode(bytes(range(32))).decode()
        self.assertEqual(update_tools.channel(None, ""), "")
        self.assertEqual(update_tools.channel(None, key),
                         "https://github.com/desmou/MMXCMRecomp/releases/latest/download/appcast.xml")
        loopback = "http://127.0.0.1:8011/appcast.xml"
        self.assertEqual(update_tools.channel(loopback, key), loopback)
        for url, signing_key in [(loopback, ""), (None, "badkey"), ("", key),
                                 ("http://example.com/appcast.xml", key),
                                 ("https://user:pass@example.com/channel", key),
                                 ("https://example.com:invalid/channel", key)]:
            with self.subTest(url=url), self.assertRaises(ValueError):
                update_tools.channel(url, signing_key)

    def test_rebuild_stages_verified_files_and_preserves_previous_install(self):
        with tempfile.TemporaryDirectory() as tmp:
            previous = Path(tmp) / "previous"
            target = Path(tmp) / "target"
            tree = previous / "extract"
            (tree / "sys").mkdir(parents=True)
            target.mkdir()
            image, dol_hash = synthetic_disc("GXRP08", 0, b"fixture code")
            release = Release("GXRP08", dol_hash, "eu")
            (tree / "sys/boot.bin").write_bytes(image[:0x440])
            (tree / "sys/main.dol").write_bytes(image[0x440:])
            data = b"synthetic local game resource"
            (tree / "resource").write_bytes(data)
            (previous / "ready").write_text("GXRP08\n")
            digest = hashlib.sha256()
            for file in sorted(p for p in tree.rglob("*") if p.is_file()):
                digest.update(file.relative_to(tree).as_posix().encode() + b"\0")
                digest.update(hashlib.sha256(file.read_bytes()).digest())
            with patch("tools.regions.EUROPEAN", release), patch.object(disc_build, "PAL_FILES_SHA256", digest.hexdigest()):
                self.assertEqual(disc_build.installed_disc(previous, target), release)
                with self.assertRaisesRegex(ValueError, "separate"):
                    disc_build.installed_disc(previous, previous)
                (target / "extract").mkdir()
                (target / "extract/old").write_bytes(b"keep until replacement succeeds")
                (tree / "resource").write_bytes(b"damaged")
                with self.assertRaisesRegex(ValueError, "differ"):
                    disc_build.extract(None, target, release, True, previous)
                self.assertTrue((target / "extract/old").is_file())
                (tree / "resource").write_bytes(data)
                with patch.object(disc_build.os, "link", side_effect=OSError("another volume")):
                    result = disc_build.extract(None, target, release, True, previous)
                self.assertEqual((result / "resource").read_bytes(), data)
                self.assertFalse((result / "old").exists())
                self.assertEqual((previous / "ready").read_text(), "GXRP08\n")
                self.assertEqual((tree / "resource").read_bytes(), data)

    def test_support_acquisition_repair_and_offline_reuse(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            prior, target, cache = root / "prior", root / "target", root / "cache"
            (prior / "fonts").mkdir(parents=True)
            target.mkdir()
            publisher = root / "publisher"
            (publisher / "GC").mkdir(parents=True)
            files = {}
            for relative in disc_build.SUPPORT_FILES:
                data = ("fixture " + relative).encode()
                files[relative] = len(data), hashlib.sha256(data).hexdigest()
                (publisher / relative).write_bytes(data)
                if relative != "totaldb.dsy":  # An older install has only runtime data.
                    (prior / "fonts" / Path(relative).name).write_bytes(data)
            url = publisher.as_uri() + "/"
            with patch.object(disc_build, "SUPPORT_FILES", files), patch.object(disc_build, "SUPPORT_URL", url):
                database = publisher / "totaldb.dsy"
                original = database.read_bytes()
                database.write_bytes(b"x" * len(original))
                with self.assertRaisesRegex(ValueError, "SHA-256"):
                    disc_build.install_support(target, prior, cache)
                self.assertFalse((target / "fonts/totaldb.dsy").exists())
                database.write_bytes(original)
                with patch.object(disc_build.urllib.request, "urlopen", wraps=disc_build.urllib.request.urlopen) as fetch:
                    installed = disc_build.install_support(target, prior, cache, root / "removed Dolphin installation")
                fetch.assert_called_once_with(url + "totaldb.dsy", timeout=90)
                self.assertFalse((prior / "fonts/totaldb.dsy").exists())
                self.assertEqual((installed / database.name).read_bytes(), original)
                fresh = root / "fresh"
                fresh.mkdir()
                with patch.object(disc_build.urllib.request, "urlopen", side_effect=AssertionError("unexpected download")):
                    cached = disc_build.install_support(fresh, None, cache, offline=True)
                    for relative in files:
                        self.assertEqual((cached / Path(relative).name).read_bytes(), (publisher / relative).read_bytes())
                (cache / disc_build.SUPPORT_REVISION / database.name).write_bytes(b"x" * len(original))
                (cached / database.name).unlink()
                with self.assertRaisesRegex(ValueError, "offline"):
                    disc_build.install_support(fresh, None, cache, offline=True)
                disc_build.install_support(fresh, None, cache, publisher)
                self.assertEqual((cached / database.name).read_bytes(), original)
