"""Release-boundary regressions, using entirely synthetic files."""
import hashlib
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "release"))
import package
from check_history import check_history


class ReleaseBoundary(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name).resolve()
        (self.root / "release").mkdir()
        self.code = b"print('fixture')\n"
        (self.root / "main.py").write_bytes(self.code)
        self.listing = self.root / package.MANIFEST
        self.pin("main.py", self.code)

    def pin(self, name, data):
        line = f"{hashlib.sha256(data).hexdigest()}  {name}\n"
        self.listing.write_bytes(line.encode("ascii"))

    def git(self, *args):
        subprocess.run(["git", "-C", self.root, *args], check=True, capture_output=True)

    def test_private_files_never_enter_archive(self):
        for name in ("own-disc.rvz", "wiiboot", "secret.cpp", "private.raw"):
            (self.root / name).write_text("synthetic private data")
        source = package.approved_source(self.root)
        archive = self.root / "candidate.zip"
        package.write_archive(archive, "Source", source)
        with zipfile.ZipFile(archive) as result:
            self.assertEqual(set(result.namelist()), {"Source/main.py", "Source/" + package.MANIFEST})
            self.assertEqual(result.read("Source/main.py"), self.code)

    def test_changed_data_disguised_binary_and_links_fail(self):
        path = self.root / "main.py"
        path.write_text("changed")
        with self.assertRaisesRegex(ValueError, "digest"):
            package.approved_source(self.root)
        data = b"fake\0payload"
        path.write_bytes(data)
        self.pin("main.py", data)
        with self.assertRaisesRegex(ValueError, "Binary"):
            package.approved_source(self.root)
        path.rename(self.root / "original")
        try:
            path.symlink_to("original")
        except OSError as exc:
            if getattr(exc, "winerror", None) == 1314:
                return  # Windows can reserve symbolic links for Developer Mode.
            raise
        with self.assertRaisesRegex(ValueError, "regular"):
            package.approved_source(self.root)

    def test_private_names_and_traversal_fail(self):
        for name in ("secret.iso", "assets.dat", "../main.py", "build/a.cpp", ".git/config.py",
                     "src/wiikit/disc.py", "release//main.py"):
            self.pin(name, b"fixture")
            with self.subTest(name=name), self.assertRaisesRegex(ValueError, "Disallowed"):
                package.approved_source(self.root)

    def test_git_reads_only_named_blobs_at_one_commit(self):
        self.git("init", "-q")
        self.git("add", "main.py", package.MANIFEST)
        self.git("-c", "user.name=Fixture", "-c", "user.email=fixture@localhost",
                 "commit", "-qm", "fixture")
        (self.root / "main.py").write_text("uncommitted changes")
        (self.root / "secret.rvz").write_text("synthetic private file")
        self.git("add", "main.py", "secret.rvz")
        source = package.approved_source(self.root)
        self.assertEqual(source, {"main.py": self.code, package.MANIFEST: self.listing.read_bytes()})

    def test_history_finds_a_deleted_file_on_another_branch(self):
        self.git("init", "-qb", "main")
        self.git("config", "user.name", "Fixture")
        self.git("config", "user.email", "fixture@localhost")
        self.git("add", "main.py", package.MANIFEST)
        self.git("commit", "-qm", "reviewed source")
        self.assertEqual(check_history(self.root), 1)
        self.git("checkout", "-qb", "other")
        extra = self.root / "fake-disc.iso"
        extra.write_text("synthetic fixture")
        self.git("add", extra.name)
        self.git("commit", "-qm", "fixture extra")
        self.git("rm", extra.name)
        self.git("commit", "-qm", "remove extra")
        self.git("checkout", "-q", "main")
        with self.assertRaisesRegex(ValueError, "fake-disc.iso"):
            check_history(self.root)


if __name__ == "__main__":
    unittest.main()
