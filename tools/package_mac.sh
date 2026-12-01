#!/bin/sh
# package_mac.sh - the portable macOS (Apple silicon) archive, as package_linux.sh makes the Linux one: an explicit list of
# files (the game, its launcher and their two libraries from the build folder, the docs, the licences), so settings,
# logs, saves and anything from the disc never end up in it; dist/SHA256SUMS.txt gets its line.
#   tools/package_mac.sh <version> <source url>     (OUT = the build folder, default build-macos; DIST = dist/)
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
OUT=${OUT:-$ROOT/build-macos}
VERSION=${1:?usage: package_mac.sh <version> <source url>}
SOURCE=${2:?usage: package_mac.sh <version> <source url>}
echo "$VERSION" | grep -Eq '^[0-9]+\.[0-9]+\.[0-9]+([-+][0-9A-Za-z.]+)?$' || { echo "bad version: $VERSION"; exit 1; }
echo "$SOURCE" | grep -Eq '^https://[^[:space:]|&]+$' || { echo "bad source url (GPL: where the source is): $SOURCE"; exit 1; }
NAME=TeamBuddies-$VERSION-macos-arm64
DIST=${DIST:-$ROOT/dist}

LIBS="libSDL3.0.dylib libMoltenVK.dylib"
for f in TeamBuddies TeamBuddiesLauncher $LIBS; do [ -f "$OUT/$f" ] || { echo "missing $OUT/$f - run build_mac.sh first"; exit 1; }; done
newer=$(find "$ROOT/runtime" -type f -newer "$OUT/TeamBuddies" | head -n 1)
[ -z "$newer" ] || { echo "$newer is newer than the game - run build_mac.sh runtime first"; exit 1; }
newer=$(find "$ROOT/launcher" "$ROOT/CHANGELOG.md" -type f -newer "$OUT/TeamBuddiesLauncher" | head -n 1)
[ -z "$newer" ] || { echo "$newer is newer than the launcher - run build_mac.sh launcher first"; exit 1; }
# the programs must be arm64, linked to the bundled libraries only (nothing from /opt/homebrew) and signed
for f in TeamBuddies TeamBuddiesLauncher; do
    lipo -archs "$OUT/$f" | grep -qx arm64 || { echo "$f is not arm64"; exit 1; }
done
for f in TeamBuddies TeamBuddiesLauncher $LIBS; do
    if otool -L "$OUT/$f" | tail -n +2 | awk '{print $1}' | grep -Ev '^(/usr/lib/|/System/Library/|@rpath/)' | grep -q .; then
        echo "$f links a library from outside the system and the package:"; otool -L "$OUT/$f"; exit 1; fi
    codesign --verify --strict "$OUT/$f" || { echo "$f is not signed: run build_mac.sh"; exit 1; }
done
# and run on the macOS the README names (MACOSX_DEPLOYMENT_TARGET, default 26.0): the minimum each one asks
# for (LC_BUILD_VERSION minos, or LC_VERSION_MIN_MACOSX in older libraries) must not be newer
MIN=${MACOSX_DEPLOYMENT_TARGET:-26.0}
num() { echo "$1" | awk -F. '{printf "%d\n", $1 * 10000 + $2 * 100 + $3}'; }
for f in TeamBuddies TeamBuddiesLauncher $LIBS; do
    minos=$(otool -l "$OUT/$f" | awk '$2 == "LC_BUILD_VERSION" {b = 1} $2 == "LC_VERSION_MIN_MACOSX" {v = 1}
        b && $1 == "minos" {print $2; exit} v && $1 == "version" {print $2; exit}')
    [ -n "$minos" ] || { echo "$f names no minimum macOS"; exit 1; }
    [ "$(num "$minos")" -le "$(num "$MIN")" ] || {
        echo "$f needs macOS $minos, newer than $MIN: rebuild it for $MIN"; exit 1; }
done
grep -Eq "^## $VERSION( |\$)" "$ROOT/CHANGELOG.md" || echo "warning: CHANGELOG.md has no '## $VERSION' section"

# stage
STAGE=$(mktemp -d)
trap 'rm -rf "$STAGE"' EXIT
D=$STAGE/$NAME
mkdir -p "$D/licenses"
cp "$OUT/TeamBuddies" "$OUT/TeamBuddiesLauncher" "$OUT/libSDL3.0.dylib" "$OUT/libMoltenVK.dylib" "$ROOT/CHANGELOG.md" "$ROOT/LICENSE" "$ROOT/docs/PLAYING.md" "$D/"
cp "$ROOT/licenses/"* "$D/licenses/"
sed -e "s|{VERSION}|$VERSION|g" -e "s|{SOURCE}|$SOURCE|g" "$ROOT/tools/release/README-mac.txt" | tr -d '\r' > "$D/README.txt"
find "$D" -type f -exec chmod 644 {} +
chmod 755 "$D/TeamBuddies" "$D/TeamBuddiesLauncher"

# exactly these files, nothing else
{ printf '%s\n' TeamBuddies TeamBuddiesLauncher libSDL3.0.dylib libMoltenVK.dylib CHANGELOG.md LICENSE PLAYING.md README.txt; ls "$ROOT/licenses" | sed 's|^|licenses/|'; } | sort > "$STAGE/expected"
(cd "$D" && find . -type f | sed 's|^\./||' | sort) > "$STAGE/actual"
cmp -s "$STAGE/expected" "$STAGE/actual" || { echo "unexpected package contents:"; diff "$STAGE/expected" "$STAGE/actual"; exit 1; }
# the copies must still carry their signatures (a copy keeps the bytes, so this also catches a stale build)
for f in TeamBuddies TeamBuddiesLauncher $LIBS; do codesign --verify --strict "$D/$f"; done

# archive into a temp file, then swap it in (a failed run never leaves a half-written archive)
mkdir -p "$DIST"
# no extended attributes, ACLs or Mac metadata (com.apple.provenance and the like would land in pax headers, which
# GNU tar warns about on every file); COPYFILE_DISABLE alone only stops the ._ files
COPYFILE_DISABLE=1 tar -C "$STAGE" --uid 0 --gid 0 --numeric-owner --no-xattrs --no-acls --no-mac-metadata \
    -czf "$DIST/$NAME.tar.gz.partial" "$NAME"
if gzip -dc "$DIST/$NAME.tar.gz.partial" | LC_ALL=C grep -aq 'LIBARCHIVE\.xattr\|SCHILY\.xattr\|SCHILY\.acl'; then
    echo "the archive still carries extended attributes"; rm -f "$DIST/$NAME.tar.gz.partial"; exit 1; fi
mv "$DIST/$NAME.tar.gz.partial" "$DIST/$NAME.tar.gz"

# SHA256SUMS.txt: this archive's line replaced, the other packages' kept
hash=$(shasum -a 256 "$DIST/$NAME.tar.gz" | cut -d' ' -f1)
{ if [ -f "$DIST/SHA256SUMS.txt" ]; then grep -v "  $NAME.tar.gz\$" "$DIST/SHA256SUMS.txt" || true; fi
  echo "$hash  $NAME.tar.gz"; } > "$DIST/SHA256SUMS.txt.tmp"
mv "$DIST/SHA256SUMS.txt.tmp" "$DIST/SHA256SUMS.txt"
# a signature of the old SHA256SUMS.txt would make the launchers refuse the release: sign it again
rm -f "$DIST/SHA256SUMS.txt.sig"
echo "$DIST/$NAME.tar.gz  $(du -h "$DIST/$NAME.tar.gz" | cut -f1)"
echo "$DIST/SHA256SUMS.txt  $hash"
echo "SHA256SUMS.txt changed: sign it on Windows (tools\\sign_release.ps1) before uploading"
