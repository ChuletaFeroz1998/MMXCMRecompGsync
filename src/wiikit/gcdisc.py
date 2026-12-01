"""Read and extract GameCube images without any console keys."""
from contextlib import closing
import os
import ntpath
import struct

from . import gcz, rvz

GC_MAGIC = 0xC2339F3D
WII_MAGIC = 0x5D1C9EA3


def open_disc(path):
    with open(path, "rb") as source:
        magic = source.read(4)
    if magic in (b"RVZ\x01", b"WIA\x01"):
        return rvz.Rvz(path)
    if magic == gcz.MAGIC:
        return gcz.Reader(path)
    return open(path, "rb")


def be32(b, o):
    return struct.unpack_from(">I", b, o)[0]


def header(disc):
    disc.seek(0)
    h = disc.read(0x100)
    return {
        "game_id": h[:6].decode("ascii", "replace"),
        "disc_no": h[6], "version": h[7],
        "wii": be32(h, 0x18) == WII_MAGIC,
        "gc": be32(h, 0x1C) == GC_MAGIC,
        "title": h[0x20:0x60].split(b"\0")[0].decode("latin1"),
    }


class Volume:
    """A disc's file system: boot.bin, the DOL, the FST. Offsets in the header
    and the FST are shifted right by `shift` (2 on Wii, 0 on GameCube)."""
    shift = 2

    def boot(self):
        b = self.read(0, 0x440)
        s = self.shift
        return {"dol": be32(b, 0x420) << s, "fst": be32(b, 0x424) << s,
                "fst_size": be32(b, 0x428) << s, "raw": b}

    def dol_size(self, dol_off):
        """Size of the DOL from its own section table."""
        h = self.read(dol_off, 0x100)
        offs = struct.unpack_from(">18I", h, 0)
        sizes = struct.unpack_from(">18I", h, 0x90)
        return max(o + s for o, s in zip(offs, sizes) if s)

    def files(self):
        """Yield (path, offset, size) for every file in the FST."""
        b = self.boot()
        yield from walk_fst(self.read(b["fst"], b["fst_size"]), self.shift)


class GcVolume(Volume):
    """A GameCube disc: the whole image is the file system, unencrypted."""
    shift = 0
    ticket = tmd = None

    def __init__(self, disc):
        self.disc = disc

    def read(self, off, size):
        self.disc.seek(off)
        return self.disc.read(size)


def walk_fst(fst, shift=2):
    total = be32(fst, 8)
    names = total * 12

    def name(off):
        return fst[names + off:fst.index(b"\0", names + off)].decode("latin1")

    stack = [(total, "")]
    for i in range(1, total):
        e = i * 12
        while i >= stack[-1][0]:
            stack.pop()
        nm = name(be32(fst, e) & 0xFFFFFF)
        if (nm in ("", ".", "..") or "/" in nm or "\\" in nm or ntpath.splitdrive(nm)[0]
                or (os.name == "nt" and os.path.isreserved(nm))):
            raise ValueError(f"invalid disc filename at FST entry {i}")
        a, b = be32(fst, e + 4), be32(fst, e + 8)
        if fst[e]:
            stack.append((b, stack[-1][1] + nm + "/"))
        else:
            yield stack[-1][1] + nm, a << shift, b


def _extract_volume(disc, p, out, log):
    b = p.boot()
    os.makedirs(os.path.join(out, "sys"), exist_ok=True)
    os.makedirs(os.path.join(out, "disc"), exist_ok=True)
    disc.seek(0)
    parts = {"disc/header.bin": disc.read(0x100)}
    if p.ticket is not None:                        # Wii only
        parts.update({"disc/region.bin": (disc.seek(0x4E000), disc.read(0x20))[1],
                      "ticket.bin": p.ticket, "tmd.bin": p.tmd})
    parts.update({"sys/boot.bin": b["raw"],
             "sys/bi2.bin": p.read(0x440, 0x2000),
             "sys/fst.bin": p.read(b["fst"], b["fst_size"]),
             "sys/main.dol": p.read(b["dol"], p.dol_size(b["dol"]))})
    app = p.read(0x2440, 0x20)
    parts["sys/apploader.img"] = p.read(0x2440, 0x20 + be32(app, 0x14) + be32(app, 0x18))
    for rel, data in parts.items():
        with open(os.path.join(out, *rel.split("/")), "wb") as f:
            f.write(data)
    n = total = 0
    for rel, off, size in p.files():
        dst = os.path.join(out, "files", *rel.split("/"))
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        with open(dst, "wb") as f:
            while size > 0:
                blk = min(size, 0x3E0000)
                data = p.read(off, blk)
                if len(data) != blk:
                    raise ValueError(f"short read extracting {rel} at {off:#x}")
                f.write(data)
                off += blk
                size -= blk
                total += blk
        n += 1
        log(f"  {rel}")
    log(f"{n} files, {total / 1e6:.1f} MB -> {out}")


def extract(path, out, log=print):
    with closing(open_disc(path)) as source:
        if not header(source)["gc"]:
            raise ValueError("Select a GameCube disc image")
        _extract_volume(source, GcVolume(source), out, log)
