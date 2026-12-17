#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
version=$(sed -n 's/^pkgver=//p' packaging/PKGBUILD.in)
out="$PWD/build-arch"
mkdir -p "$out"
export SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-$(git log -1 --format=%ct)}"
archive="tuxync-$version.tar.gz"
git archive --format=tar --prefix="tuxync-$version/" HEAD | gzip -n > "$out/$archive"
digest=$(sha256sum "$out/$archive" | cut -d' ' -f1)
sed "s/@SHA256@/$digest/" packaging/PKGBUILD.in > "$out/PKGBUILD"
work=$(mktemp -d /tmp/tuxync-build.XXXXXXXX)
trap 'rm -rf -- "$work"' EXIT
cp "$out/PKGBUILD" "$out/$archive" "$work/"
(
    cd "$work"
    PKGDEST="$out" PACKAGER="Tuxync local build" makepkg --cleanbuild --clean --force
)
cd "$out"
sha256sum "tuxync-$version-1-x86_64.pkg.tar.zst" "$archive" > SHA256SUMS
