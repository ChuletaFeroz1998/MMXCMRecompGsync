"""Exercise Windows packaging and setup using synthetic fixtures."""
import hashlib
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest
import zipfile
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / "release"), str(ROOT / "scripts")]
import build_windows
import disc_build
import package


class WindowsPreview(unittest.TestCase):
    @unittest.skipUnless(os.name == "nt", "Windows installer and Start menu shortcut")
    def test_standard_and_portable_installation_folders(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()   # a temporary folder can arrive in its 8.3 short form; setup returns full names
            archive = root / "player.zip"
            with zipfile.ZipFile(archive, "w") as bundle:
                bundle.writestr("Command Mission Recomp/Command Mission Recomp.exe", "player fixture")
                bundle.writestr("Command Mission Recomp/Source/scripts/build_windows.py", "# fixture")
            powershell = Path(os.environ["SystemRoot"]) / "System32/WindowsPowerShell/v1.0/powershell.exe"
            subprocess.run([powershell, "-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass",
                            "-File", ROOT / "tests/windows_install.ps1", ROOT / "release/install_windows.ps1",
                            archive, hashlib.sha256(archive.read_bytes()).hexdigest(), root], check=True)

    @unittest.skipUnless(os.name == "nt", "Windows PowerShell setup worker")
    def test_private_python_rejects_a_bad_offline_archive(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            name = "python-3.14.8-embed-amd64.zip"
            (root / name).write_bytes(b"synthetic invalid download")
            worker = ROOT / "scripts/prepare_windows.ps1"
            powershell = Path(os.environ["SystemRoot"]) / "System32/WindowsPowerShell/v1.0/powershell.exe"
            proc = subprocess.run([powershell, "-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass",
                                   "-File", worker, "--help"], capture_output=True,
                                  env={**os.environ, "LOCALAPPDATA": str(root), "MMXCM_TOOL_ARCHIVES": str(root)})
            self.assertNotEqual(proc.returncode, 0)
            self.assertIn(b"SHA-256 mismatch", proc.stderr)
            cache = root / "Command Mission Recomp/Tools"
            self.assertFalse((cache / name).exists())
            self.assertEqual(list(cache.glob("python-*")), [])

    def test_pinned_tool_retries_after_bad_archive(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            offline, cache = root / "offline", root / "cache"
            offline.mkdir()
            cache.mkdir()
            archive = offline / "tool.zip"
            with zipfile.ZipFile(archive, "w") as z:
                z.writestr("bin/tool.exe", "synthetic tool")
            good = archive.read_bytes()
            hashcode = hashlib.sha256(good).hexdigest()
            url = "https://example.invalid/tool.zip"
            archive.write_bytes(b"corrupted")
            with self.assertRaisesRegex(ValueError, "SHA-256"):
                build_windows.acquire(cache, url, hashcode, "bin/tool.exe", offline)
            self.assertEqual(list(cache.iterdir()), [])
            archive.write_bytes(good)
            tool = build_windows.acquire(cache, url, hashcode, "bin/tool.exe", offline)
            self.assertEqual((tool / "bin/tool.exe").read_text(), "synthetic tool")
            archive.unlink()
            self.assertEqual(build_windows.acquire(cache, url, hashcode, "bin/tool.exe", offline), tool)

    @unittest.skipUnless(os.name == "nt", "Win32 extended-length tool paths")
    def test_tool_archive_in_a_nested_portable_library(self):
        temp = Path(tempfile.gettempdir()).resolve()
        with tempfile.TemporaryDirectory(dir=build_windows.filesystem_path(temp)) as tmp:
            # Use the same ordinary drive path that the launcher passes to the worker.
            root = temp / Path(tmp).name
            cache = root / "Recomp Library" / "Command Mission" / "Data" / "Tools"
            cache.mkdir(parents=True)
            member = "/".join(["tool", "nested-" + "x" * 68, "support-" + "y" * 68,
                               "module-" + "z" * 68, "contrôles.dll"])
            archive = root / "tool.zip"
            with zipfile.ZipFile(archive, "w") as bundle:
                bundle.writestr(member, b"synthetic compiler module")
            digest = hashlib.sha256(archive.read_bytes()).hexdigest()
            home = cache / digest[:16]
            self.assertGreater(len(str(home / member)), 280)
            url = "https://example.invalid/tool.zip"
            self.assertEqual(build_windows.acquire(cache, url, digest, member, root), home)
            self.assertEqual((build_windows.filesystem_path(home) / member).read_bytes(),
                             b"synthetic compiler module")
            archive.unlink()
            self.assertEqual(build_windows.acquire(cache, url, digest, member, root), home)
            self.assertEqual(list(cache.iterdir()), [home])

    def test_extracted_tree_digest_uses_case_sensitive_path_components(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            ordered = ["B/z", "B.txt", "a/x"]
            digest = hashlib.sha256()
            for name in ordered:
                path = root / name
                path.parent.mkdir(exist_ok=True)
                path.write_bytes(b"fixture")
                digest.update(name.encode("utf-8") + b"\0" + hashlib.sha256(b"fixture").digest())
            with patch.object(disc_build, "PAL_FILES_SHA256", digest.hexdigest()):
                disc_build.verify_files(root)
                (root / "a/x").write_bytes(b"changed")
                with self.assertRaisesRegex(ValueError, "differ"):
                    disc_build.verify_files(root)

    def test_windows_archive_requires_x64_gui_and_its_own_sources(self):
        data = bytearray(256)
        data[:2] = b"MZ"
        struct.pack_into("<I", data, 60, 100)
        data[100:104] = b"PE\0\0"
        for offset, value in ((104, 0x8664), (124, 0x20b), (192, 2)):
            struct.pack_into("<H", data, offset, value)
        package.check_windows_launcher(data)
        struct.pack_into("<H", data, 192, 3)
        with self.assertRaisesRegex(ValueError, "GUI"):
            package.check_windows_launcher(data)
        self.assertTrue(package.runtime_input("scripts/disc_build.py"))
        self.assertTrue(package.runtime_input("scripts/build_windows.py"))
        self.assertTrue(package.runtime_input("scripts/prepare_windows.ps1"))


if __name__ == "__main__":
    unittest.main()
