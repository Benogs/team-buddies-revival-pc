"""Make a private one-file build: the launcher with the game, SDL3.dll and your own disc image inside (runtime/bundle.h).

The file holds your disc: keep it for yourself, never share or publish it. Started, it unpacks the game and SDL3.dll
into %LOCALAPPDATA%\\Team Buddies Benogs Edition (settings, saves and screenshots live there too) and plays the disc
from inside itself. It does not update itself: make it again for a new version.

usage: python tools/make_bundle.py <disc .cue or .bin> <out.exe>   (after build.bat; one data track only)
"""
import os
import struct
import sys

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
BUILD = os.path.join(ROOT, "build")


def track_file(path):
    if not path.lower().endswith(".cue"):
        return path
    files = []
    for line in open(path, encoding="latin-1"):
        if line.strip().upper().startswith("FILE"):
            files.append(line.split('"')[1])
    if len(files) != 1:
        sys.exit("%s: one track file expected, it names %d" % (path, len(files)))
    return os.path.join(os.path.dirname(path), files[0])


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    disc, out = track_file(sys.argv[1]), sys.argv[2]
    if os.path.getsize(disc) % 2352:
        sys.exit("%s is not an image of 2352-byte sectors" % disc)
    parts = [("TeamBuddies.exe", os.path.join(BUILD, "TeamBuddies.exe")),
             ("SDL3.dll", os.path.join(BUILD, "SDL3.dll")),
             ("disc", disc)]
    table = []
    tmp = out + ".part"
    with open(tmp, "wb") as o:
        with open(os.path.join(BUILD, "TeamBuddiesLauncher.exe"), "rb") as f:
            o.write(f.read())
        for name, path in parts:
            while o.tell() % 2048:  # each part on a sector boundary of the file
                o.write(b"\0")
            at = o.tell()
            with open(path, "rb") as f:
                while True:
                    chunk = f.read(1 << 24)
                    if not chunk:
                        break
                    o.write(chunk)
            table.append((name, at, o.tell() - at))
        at = o.tell()
        o.write(struct.pack("<I", len(table)))
        for name, off, size in table:
            b = name.encode()
            o.write(struct.pack("<I", len(b)) + b + struct.pack("<QQ", off, size))
        o.write(struct.pack("<Q", at) + b"TBBUNDL1")
    os.replace(tmp, out)
    for name, off, size in table:
        print("  %-16s %12d bytes at %d" % (name, size, off))
    print("%s: %.1f MB" % (out, os.path.getsize(out) / 1048576))


if __name__ == "__main__":
    main()
