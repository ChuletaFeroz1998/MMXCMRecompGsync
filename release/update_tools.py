"""Verify the Windows updater SDK and configure the release channel."""
import argparse
import base64
import hashlib
import os
from pathlib import Path
import shutil
import tempfile
from urllib.parse import urlsplit
import urllib.request
import zipfile

WIN_SDK = ("https://github.com/vslavik/winsparkle/releases/download/v0.9.4/WinSparkle-0.9.4.zip",
           "6037df37fc263bd1650a1c4949681a9d40ffe991d01f35892a406cb5d103c976")
WIN_ROOT = "WinSparkle-0.9.4/"
REPOSITORY = "https://github.com/desmou/MMXCMRecomp"
OFFICIAL_FEED = REPOSITORY + "/releases/latest/download/appcast.xml"

def cache_dir():
    return Path(os.environ.get("MMXCM_UPDATE_TOOLS", Path.home() / ".cache/command-mission-recomp/update-tools"))

def sdk(cache, spec, download=False):
    url, digest = spec
    path = cache / url.rsplit("/", 1)[1]
    if download and not path.exists():
        cache.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=cache) as tmp:
            pending = Path(tmp) / path.name
            with urllib.request.urlopen(url, timeout=90) as response, pending.open("wb") as out:
                shutil.copyfileobj(response, out)
            with pending.open("rb") as stream:
                if hashlib.file_digest(stream, "sha256").hexdigest() != digest:
                    raise ValueError(f"Unexpected publisher digest for {path.name}")
            pending.replace(path)
    if not path.is_file():
        raise ValueError(f"Missing {path.name}. Run release/update_tools.py to fetch the pinned updater SDK.")
    with path.open("rb") as stream:
        if hashlib.file_digest(stream, "sha256").hexdigest() != digest:
            raise ValueError(f"Unexpected publisher digest for {path.name}")
    return path

def validate_url(value):
    url = urlsplit(value)
    # Accessing port also checks its syntax and range.
    _ = url.port
    if (not value.isascii() or not url.hostname or url.username is not None or url.password is not None
            or url.query or url.fragment or any(ord(ch) < 33 or ch in '\\"<>\\\\' for ch in value)
            or not (url.scheme == "https" or url.scheme == "http" and url.hostname in ("127.0.0.1", "localhost", "::1"))):
        raise ValueError("Use an HTTPS update URL. HTTP is allowed only for loopback testing.")
    return value

def validate_channel(url, key):
    if not url and not key:
        return
    validate_url(url)
    if len(base64.b64decode(key, validate=True)) != 32:
        raise ValueError("Provide the base64 Ed25519 public key for this update feed.")

def channel(feed, public_key):
    url = (OFFICIAL_FEED if public_key else "") if feed is None else feed
    validate_channel(url, public_key)
    return url

def windows_files(cache, development=None):
    sources = {"WinSparkle.dll": "x64/Release/WinSparkle.dll", "Notices/WinSparkle.txt": "COPYING",
               "Notices/WinSparkle-expat.txt": "COPYING.expat"}
    with zipfile.ZipFile(sdk(cache, WIN_SDK)) as archive:
        if development is not None:
            for file in ("include/winsparkle.h", "include/winsparkle-version.h", "x64/Release/WinSparkle.lib"):
                (development / Path(file).name).write_bytes(archive.read(WIN_ROOT + file))
        return {name: archive.read(WIN_ROOT + file) for name, file in sources.items()}

if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cache", type=Path, default=cache_dir())
    args = parser.parse_args()
    print(sdk(args.cache, WIN_SDK, download=True))
