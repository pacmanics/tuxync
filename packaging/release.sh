#!/usr/bin/env bash
# Prepare local artifacts only. Publication and signing are separate steps.
set -euo pipefail
cd "$(dirname "$0")/.."
if [[ -n $(git status --porcelain --untracked-files=normal) ]]; then
    echo "Commit or set aside local edits so the source archive matches the binary." >&2
    exit 1
fi
version=$(cat VERSION)
out="$PWD/build-appimage"
export SOURCE_DATE_EPOCH=$(git log -1 --format=%ct)
packaging/appimage.sh --portable
python3 -B tests/launcher.py
image="$out/Tuxync-x86_64.AppImage"
xvfb-run -a python3 -B tests/appimage.py "$image"
python3 -B tests/login.py "$image"
TUXYNC_TEST_CLIPBOARD="$out/build/test-clipboard" python3 -B tests/session.py "$image"
"$out/build/layout-test"
"$out/build/transfer-plan-test"
"$out/build/help-test" -platform offscreen
"$out/build/files-test" -platform offscreen
"$out/build/preferences-test"
"$out/build/update-test"
if [[ -n ${TUXYNC_PREVIOUS_APPIMAGE:-} ]]; then
    python3 -B tests/liveupdate.py "$TUXYNC_PREVIOUS_APPIMAGE" "$image"
fi
python3 -B tests/reconnect.py "$image"
python3 -B tests/outage.py "$image"
python3 -B tests/switchkey.py "$image"
python3 -B tests/capture.py "$image" "$out/build/test-eis" "$out/build/test-compositor"
python3 -B tests/injection.py "$image" "$out/build/test-eis" "$out/build/test-compositor"
python3 -B tests/injection.py "$image" "$out/build/test-eis" "$out/build/test-compositor" --both
TUXYNC_TEST_CLIPBOARD="$out/build/test-clipboard" python3 -B tests/richclipboard.py "$image"
"$out/build/file-clipboard-test" -platform offscreen
"$out/build/firewall-test"
target="$out/release/$version"
mkdir -p "$target"
install -m755 "$image" "$target/Tuxync-$version-x86_64.AppImage"
git archive --prefix="Tuxync-$version/" HEAD | gzip -n > "$target/Tuxync-$version.tar.gz"
cd "$target"
sha256sum "Tuxync-$version-x86_64.AppImage" "Tuxync-$version.tar.gz" > SHA256SUMS
sha256sum --check SHA256SUMS
