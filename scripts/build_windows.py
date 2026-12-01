#!/usr/bin/env python3
"""Build and boot the player's European disc on x64 Windows."""
import argparse
from contextlib import contextmanager
import hashlib
import os
import json
from pathlib import Path
import platform
import shutil
import struct
import subprocess
import sys
import tempfile
import urllib.request
import zipfile

from disc_build import PORT, add_game_input, cached_mgba, extract, generate, inspect_disc, installed_disc, install_support, run, smoke_test

# Official binary releases. All downloaded and offline archives use the same pins.
LLVM = "llvm-mingw-20261117-ucrt-x86_64"
CMAKE = "cmake-4.5.1-windows-x86_64"
SDL = "SDL3-3.4.20/x86_64-w64-mingw32"
PACKAGES = (
    (f"https://github.com/mstorsjo/llvm-mingw/releases/download/20261117/{LLVM}.zip",
     "4d002e330a0f703625aa5ccbc37e96f8f824413e163bfc7336774aabd2c3a412", f"{LLVM}/bin/clang++.exe"),
    (f"https://github.com/Kitware/CMake/releases/download/v4.5.1/{CMAKE}.zip",
     "bfe6eadb245dc8213e0d3feea316b520cb2aae92f5667ffd76059ba6b05c430c", f"{CMAKE}/bin/cmake.exe"),
    ("https://github.com/ninja-build/ninja/releases/download/v1.13.2/ninja-win.zip",
     "07fc8261b42b20e71d1720b39068c2e14ffcee6396b76fb7a795fb460b78dc65", "ninja.exe"),
    ("https://github.com/libsdl-org/SDL/releases/download/release-3.4.20/SDL3-devel-3.4.20-mingw.zip",
     "5d321d3d2d499cfabad3023921e4b56bbec03558060f4e195ce626d200126442", f"{SDL}/bin/SDL3.dll"),
)


@contextmanager
def exclusive(path):
    import msvcrt
    with path.open("a+b") as lock:
        if not lock.tell():
            lock.write(b"0")
            lock.flush()
        lock.seek(0)
        try:
            msvcrt.locking(lock.fileno(), msvcrt.LK_NBLCK, 1)
        except OSError as exc:
            raise ValueError("Another setup is using this installation. Wait for it to finish.") from exc
        try:
            yield
        finally:
            lock.seek(0)
            msvcrt.locking(lock.fileno(), msvcrt.LK_UNLCK, 1)


def filesystem_path(path):
    """Use Unicode extended-length paths for Windows filesystem I/O."""
    if os.name != "nt":
        return path
    absolute = os.path.abspath(path)
    if absolute.startswith("\\\\?\\"):
        return Path(absolute)
    if absolute.startswith("\\\\"):
        return Path("\\\\?\\UNC\\" + absolute[2:])
    return Path("\\\\?\\" + absolute)


def acquire(cache, url, checksum, member, offline):
    # Tool archives have deeply nested members even when the install root is short.
    # Keep ordinary paths for the external CMake, Ninja and compiler invocations.
    destination = cache / checksum[:16]
    work_cache = filesystem_path(cache)
    home = work_cache / checksum[:16]
    if (home / member).is_file():
        return destination
    name = url.rsplit("/", 1)[1]
    with tempfile.TemporaryDirectory(dir=work_cache, prefix="tool-") as tmp:
        stage = Path(tmp)
        archive = filesystem_path(offline) / name if offline else stage / name
        if not offline:
            print(f"Downloading {name} from the publisher", flush=True)
            with urllib.request.urlopen(url, timeout=90) as response, archive.open("wb") as out:
                shutil.copyfileobj(response, out)
        with archive.open("rb") as stream:
            if hashlib.file_digest(stream, "sha256").hexdigest() != checksum:
                raise ValueError(f"SHA-256 mismatch for {name}")
        tree = stage / "files"
        with zipfile.ZipFile(archive) as bundle:
            bundle.extractall(tree)
        if not (tree / member).is_file():
            raise ValueError(f"{name} is missing {member}")
        previous = stage / "previous"
        if home.exists():
            home.rename(previous)
        try:
            tree.rename(home)
        except OSError:
            if previous.exists():
                previous.rename(home)
            raise
    return destination


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    add_game_input(parser)
    parser.add_argument("--build-root", type=Path, required=True)
    parser.add_argument("--dolphin-sys", type=Path, default=os.environ.get("MMXCM_DOLPHIN_SYS"),
                        help="optional local source of the pinned support files for offline setup")
    parser.add_argument("--tool-cache", type=Path, default=os.environ.get("MMXCM_TOOL_CACHE"))
    parser.add_argument("--tool-archives", type=Path, default=os.environ.get("MMXCM_TOOL_ARCHIVES"),
                        help="directory of pinned ZIPs for offline tool acquisition")
    parser.add_argument("--mgba-archive", type=Path, default=os.environ.get("MMXCM_MGBA_ARCHIVE"))
    parser.add_argument("--jobs", type=int, default=min(os.cpu_count() or 1, 8))
    parser.add_argument("--managed", action="store_true", help=argparse.SUPPRESS)
    parser.add_argument("--built", action="store_true", help=argparse.SUPPRESS)
    args = parser.parse_args()
    def progress(fraction, label):
        if args.managed:
            print(f"progress {fraction} {label}", flush=True)
    try:
        if os.name != "nt" or platform.machine().lower() not in {"amd64", "x86_64"} or sys.maxsize <= 2**32:
            raise ValueError("Use 64-bit x64 Windows Python")
        if sys.version_info < (3, 14):
            raise ValueError("Install Python 3.14 or newer from python.org")
        if args.jobs < 1:
            raise ValueError("--jobs must be positive")
        os.environ["PYTHONDONTWRITEBYTECODE"] = "1"
        os.environ["PYTHONUTF8"] = "1"
        os.environ.setdefault("CMAKE_BUILD_PARALLEL_LEVEL", str(args.jobs))
        image = args.image.resolve() if args.image else None
        previous = args.reuse_install
        progress(0.05, "Checking European disc")
        target = args.build_root / "GXRP08"
        repair = args.managed and previous is not None and previous.resolve() == target.resolve()
        release = installed_disc(previous, target, repair=repair) if previous else inspect_disc(image)
        print(f"Identified {release.game_id}, DOL SHA-256 {release.dol_sha256}", flush=True)
        region = args.build_root.resolve() / release.game_id
        region.mkdir(parents=True, exist_ok=True)
        cache = (args.tool_cache or Path(os.environ["LOCALAPPDATA"]) / "Command Mission Recomp" / "Tools").resolve()
        with exclusive(region / "build.lock"):
            marker = region / "ready"
            stamp = region / "verified-input.json"
            identity = None
            if args.managed and image:
                stat = image.stat()
                identity = json.dumps([str(image), stat.st_size, stat.st_mtime_ns, stat.st_ino])
            same = identity is not None and stamp.is_file() and stamp.read_text(encoding="utf-8") == identity
            if args.managed and args.built and same and marker.is_file():
                progress(1, "Already built")
                return
            marker.unlink(missing_ok=True)
            progress(0.12, "Verifying and extracting game files")
            extracted = extract(image, region, release, verify_contents=True, previous=previous,
                                fresh_image=identity is not None and not same)
            progress(0.3, "Preparing the compiler and support files")
            cache.mkdir(parents=True, exist_ok=True)
            with exclusive(cache / "tools.lock"):
                resources = install_support(region, previous, cache / "support", args.dolphin_sys,
                                            offline=args.tool_archives is not None)
                compiler, cmake, ninja, sdl = [acquire(cache, *spec, args.tool_archives) for spec in PACKAGES]
            compiler = compiler / LLVM / "bin"
            cmake = cmake / CMAKE / "bin/cmake.exe"
            ninja = ninja / "ninja.exe"
            os.environ["PATH"] = str(compiler) + os.pathsep + os.environ.get("PATH", "")
            progress(0.48, "Recompiling game code")
            generated = generate(extracted, region, resources, release)
            native = region / "native"
            config = [cmake, "--fresh", "-S", generated, "-B", native, "-G", "Ninja",
                      f"-DCMAKE_MAKE_PROGRAM={ninja.as_posix()}",
                      f"-DCMAKE_CXX_COMPILER={(compiler / 'clang++.exe').as_posix()}",
                      f"-DCMAKE_C_COMPILER={(compiler / 'clang.exe').as_posix()}",
                      f"-DCMAKE_RC_COMPILER={(compiler / 'windres.exe').as_posix()}",
                      f"-DSDL3_DIR={(sdl / SDL / 'lib/cmake/SDL3').as_posix()}",
                      f"-DWIIKIT_EXTRA={(PORT / 'tools/mmxcm.cmake').as_posix()}",
                      "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_CXX_FLAGS_RELEASE=-O1 -DNDEBUG"]
            archive = args.mgba_archive or cached_mgba(previous)
            if archive:
                config.append(f"-DMMXCM_MGBA_ARCHIVE={archive.resolve().as_posix()}")
            progress(0.65, "Building the Windows game")
            run(config)
            run([cmake, "--build", native, "--target", "wiiboot", "--parallel", str(args.jobs)])
            progress(0.96, "Testing the native build")
            smoke_test(region, release, "wiiboot.exe")
            pending = region / "ready.tmp"
            pending.write_bytes(b"GXRP08\n")
            if identity is not None:
                stamp.write_text(identity, encoding="utf-8")
            pending.replace(marker)
            progress(1, "Ready to play")
            print(f"Ready to play: {native / 'wiiboot.exe'}", flush=True)
    except (OSError, ValueError, IndexError, struct.error, subprocess.SubprocessError, zipfile.BadZipFile) as error:
        parser.exit(1, f"Windows setup: {error}\n")


if __name__ == "__main__":
    main()
