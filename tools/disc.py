#!/usr/bin/env python3
"""Sega Saturn disc reader (CUE/BIN, MODE1/2352) with ISO9660 listing and extraction.

Usage:
  disc.py info    <game.cue>
  disc.py ls      <game.cue>
  disc.py extract <game.cue> <outdir>
"""
import os
import struct
import sys

RAW = 2352
USER = 2048


class Disc:
    def __init__(self, cue_path):
        self.cue_path = cue_path
        base = os.path.dirname(os.path.abspath(cue_path))
        self.tracks = []
        cur_file = None
        with open(cue_path, "r", encoding="utf-8", errors="replace") as f:
            for line in f:
                p = line.strip().split()
                if not p:
                    continue
                if p[0] == "FILE":
                    name = line.strip()[5:].rsplit(" ", 1)[0].strip('"')
                    cur_file = os.path.join(base, name)
                elif p[0] == "TRACK":
                    self.tracks.append({"num": int(p[1]), "mode": p[2], "file": cur_file})
        data = self.tracks[0]
        assert data["mode"] == "MODE1/2352", data["mode"]
        self.f = open(data["file"], "rb")
        self.data_sectors = os.path.getsize(data["file"]) // RAW

    def sector(self, lba):
        self.f.seek(lba * RAW + 16)
        return self.f.read(USER)

    def is_data(self, lba, size):
        """ISO entries can point into CD-DA tracks (the game uses them to locate music)."""
        return lba + (size + USER - 1) // USER <= self.data_sectors

    def read(self, lba, size):
        if not self.is_data(lba, size):
            raise ValueError("LBA %d+%d lies outside the data track" % (lba, size))
        n = (size + USER - 1) // USER
        self.f.seek(lba * RAW)
        raw = self.f.read(n * RAW)
        out = b"".join(raw[i * RAW + 16:i * RAW + 16 + USER] for i in range(n))
        return out[:size]

    def ip_bin(self):
        return self.read(0, 0x100)

    def walk(self, lba=None, size=None, path=""):
        if lba is None:
            pvd = self.sector(16)
            assert pvd[1:6] == b"CD001"
            root = pvd[156:156 + 34]
            lba = struct.unpack_from("<I", root, 2)[0]
            size = struct.unpack_from("<I", root, 10)[0]
        data = self.read(lba, size)
        off = 0
        while off < len(data):
            ln = data[off]
            if ln == 0:
                off = (off // USER + 1) * USER
                continue
            rec = data[off:off + ln]
            elba = struct.unpack_from("<I", rec, 2)[0]
            esz = struct.unpack_from("<I", rec, 10)[0]
            flags = rec[25]
            nlen = rec[32]
            name = rec[33:33 + nlen]
            off += ln
            if name in (b"\x00", b"\x01"):
                continue
            name = name.decode("ascii", "replace").split(";")[0]
            full = path + "/" + name
            if flags & 2:
                yield from self.walk(elba, esz, full)
            else:
                yield full, elba, esz


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 1
    cmd, cue = sys.argv[1], sys.argv[2]
    d = Disc(cue)
    if cmd == "info":
        ip = d.ip_bin()
        print("hw     :", ip[0x00:0x10].decode())
        print("maker  :", ip[0x10:0x20].decode())
        print("product:", ip[0x20:0x2A].decode())
        print("version:", ip[0x2A:0x30].decode())
        print("date   :", ip[0x30:0x38].decode())
        print("area   :", ip[0x40:0x50].decode())
        print("title  :", ip[0x60:0xD0].decode().strip())
        ipsize, = struct.unpack_from(">I", ip, 0xE0)
        stack_m, stack_s, load = struct.unpack_from(">III", ip, 0xE8)
        print("ip size: %#x  master stack %#x  slave stack %#x  1st read addr %#x" % (ipsize, stack_m, stack_s, load))
        print("tracks :", len(d.tracks), "(1 data +", len(d.tracks) - 1, "audio)")
    elif cmd == "ls":
        for name, lba, size in d.walk():
            kind = "data" if d.is_data(lba, size) else "cdda"
            print("%8d %10d %s %s" % (lba, size, kind, name))
    elif cmd == "extract":
        out = sys.argv[3]
        for name, lba, size in d.walk():
            if not d.is_data(lba, size):
                continue
            dst = os.path.join(out, name.lstrip("/"))
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            with open(dst, "wb") as o:
                o.write(d.read(lba, size))
        with open(os.path.join(out, "IP.BIN"), "wb") as o:
            o.write(d.read(0, 16 * USER))
    return 0


if __name__ == "__main__":
    sys.exit(main())
