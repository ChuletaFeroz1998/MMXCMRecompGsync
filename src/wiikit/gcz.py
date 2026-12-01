"""Seekable GameCube GCZ reader. Block offsets and Adler-32 values are little-endian."""
import os
import struct
import zlib

MAGIC = b"\x01\xc0\x0b\xb1"
RAW = 1 << 63


class Reader:
    def __init__(self, path):
        self.file = open(path, "rb")
        try:
            magic, _, stored, self.size, self.block_size, count = struct.unpack("<4sIQQII", self.file.read(32))
            self.base = 32 + 12 * count
            length = os.fstat(self.file.fileno()).st_size
            if (magic != MAGIC or not 0 < self.block_size <= 32 * 1024 * 1024 or not self.size
                    or count != (self.size + self.block_size - 1) // self.block_size
                    or self.base + stored != length):
                raise ValueError("Invalid GCZ header or truncated block table")
            self.table = self.file.read(8 * count)
            self.hashes = self.file.read(4 * count)
            self.stored = stored
            self.pos = 0
            self.index = -1
        except BaseException:
            self.file.close()
            raise

    def close(self):
        self.file.close()

    def seek(self, offset, whence=0):
        pos = (0, self.pos, self.size)[whence] + offset
        if pos < 0:
            raise ValueError("Negative GCZ offset")
        self.pos = pos
        return pos

    def _block(self, i):
        entry = struct.unpack_from("<Q", self.table, i * 8)[0]
        start = entry & (RAW - 1)
        end = (struct.unpack_from("<Q", self.table, (i + 1) * 8)[0] & (RAW - 1)
               if (i + 1) * 8 < len(self.table) else self.stored)
        if not start < end <= self.stored or end - start > self.block_size:
            raise ValueError("Invalid GCZ block offset")
        self.file.seek(self.base + start)
        block = self.file.read(end - start)
        if zlib.adler32(block) != struct.unpack_from("<I", self.hashes, 4 * i)[0]:
            raise ValueError("GCZ block checksum mismatch")
        if not entry & RAW:
            stream = zlib.decompressobj()
            try:
                block = stream.decompress(block, self.block_size + 1)
            except zlib.error as error:
                raise ValueError("Invalid compressed GCZ block") from error
            if not stream.eof:
                raise ValueError("Incomplete GCZ block")
        if len(block) != self.block_size:
            raise ValueError("Incorrect GCZ block length")
        return block

    def read(self, size=-1):
        remaining = max(0, self.size - self.pos)
        if size >= 0:
            remaining = min(size, remaining)
        result = bytearray()
        while remaining:
            i, offset = divmod(self.pos, self.block_size)
            if i != self.index:
                self.block = self._block(i)
                self.index = i
            n = min(remaining, self.block_size - offset)
            result.extend(self.block[offset:offset + n])
            self.pos += n
            remaining -= n
        return bytes(result)
