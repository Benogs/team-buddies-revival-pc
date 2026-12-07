"""Minimal reader for a raw (2352-byte sector) PS1 disc image: list files, dump files."""
import struct
import sys
import os


class Disc:
    def __init__(self, path):
        self.f = open(path, "rb")
        self.size = os.path.getsize(path)
        self.nsect = self.size // 2352

    def raw(self, lba):
        self.f.seek(lba * 2352)
        return self.f.read(2352)

    def sector(self, lba):
        r = self.raw(lba)
        # mode 2 form 1: 12 sync + 4 header + 8 subheader
        mode = r[15]
        if mode == 1:
            return r[16:16 + 2048]
        return r[24:24 + 2048]

    def pvd(self):
        return self.sector(16)

    def walk(self, lba=None, size=None, prefix=""):
        if lba is None:
            p = self.pvd()
            lba = struct.unpack_from("<I", p, 156 + 2)[0]
            size = struct.unpack_from("<I", p, 156 + 10)[0]
        data = b"".join(self.sector(lba + i) for i in range((size + 2047) // 2048))
        pos = 0
        out = []
        while pos < size:
            ln = data[pos]
            if ln == 0:
                pos = (pos // 2048 + 1) * 2048
                continue
            elba = struct.unpack_from("<I", data, pos + 2)[0]
            esize = struct.unpack_from("<I", data, pos + 10)[0]
            flags = data[pos + 25]
            nl = data[pos + 32]
            name = data[pos + 33:pos + 33 + nl]
            pos += ln
            if name in (b"\x00", b"\x01"):
                continue
            name = name.decode("ascii", "replace").split(";")[0]
            full = prefix + "/" + name
            if flags & 2:
                out += self.walk(elba, esize, full)
            else:
                out.append((full, elba, esize))
        return out

    def read_file(self, lba, size):
        return b"".join(self.sector(lba + i) for i in range((size + 2047) // 2048))[:size]


def main():
    disc = Disc(sys.argv[1])
    cmd = sys.argv[2]
    if cmd == "info":
        p = disc.pvd()
        vol_space = struct.unpack_from("<I", p, 80)[0]
        print("sectors in image:", disc.nsect, "(remainder", disc.size % 2352, ")")
        print("ISO volume space size:", vol_space)
        print("volume id:", p[40:72].decode("ascii", "replace").strip())
        print("system id:", p[8:40].decode("ascii", "replace").strip())
        # look for audio after the data track: a data sector starts with the sync pattern
        sync = bytes([0] + [0xFF] * 10 + [0])
        tail = []
        for lba in range(vol_space, disc.nsect, max(1, (disc.nsect - vol_space) // 20 or 1)):
            tail.append((lba, disc.raw(lba)[:12] == sync))
        print("sectors after the ISO volume with a data sync:", tail[:25])
    elif cmd == "ls":
        for name, lba, size in disc.walk():
            print(f"{name:40s} lba={lba:7d} size={size:10d}")
    elif cmd == "cat":
        for name, lba, size in disc.walk():
            if name.strip("/").upper() == sys.argv[3].strip("/").upper():
                sys.stdout.buffer.write(disc.read_file(lba, size))
                return
        sys.exit("not found")
    elif cmd == "dump":
        want = sys.argv[3].strip("/").upper()
        outdir = sys.argv[4]
        for name, lba, size in disc.walk():
            if name.strip("/").upper() == want:
                os.makedirs(outdir, exist_ok=True)
                with open(os.path.join(outdir, name.strip("/").replace("/", "_")), "wb") as o:
                    o.write(disc.read_file(lba, size))
                return
        sys.exit("not found")


if __name__ == "__main__":
    main()
