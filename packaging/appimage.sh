#!/usr/bin/env bash
# Use --portable for the release baseline or build against the current Arch desktop.
set -euo pipefail
cd "$(dirname "$0")/.."
out="$PWD/build-appimage"
mkdir -p "$out"
fetch() {
    local project=$1 name=$2 digest=$3
    if [[ ! -f "$out/$name" ]]; then
        curl --fail --location --retry 2 -o "$out/$name" \
            "https://github.com/AppImage/$project/releases/download/continuous/$name"
    fi
    echo "$digest  $out/$name" | sha256sum --check
}
fetch appimagetool appimagetool-x86_64.AppImage e8c1169c4af66c3184d7ee110713d4be04befe671fa358e2c1591ee840553b03
fetch type2-runtime runtime-x86_64 617aa77314d57c8b8e4fae9c3f0b35af7b30d5529cb69e98f64f92510ed98a46
work=$(mktemp -d "$out/staging.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
(
    cd "$work"
    chmod +x "$out/appimagetool-x86_64.AppImage"
    "$out/appimagetool-x86_64.AppImage" --appimage-extract >/dev/null
)
cmake -S . -B "$out/build" -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build "$out/build" --parallel 4
app="$work/Tuxync.AppDir"
mkdir -p "$app/usr/"{bin,lib,plugins,share/licenses}
install -m755 packaging/AppRun "$app/"
cp packaging/tuxync.{desktop,svg} "$app/"
rsvg-convert -w 256 -h 256 packaging/tuxync.svg -o "$app/tuxync.png"
ln -s tuxync.png "$app/.DirIcon"
if [[ ${1:-} == --portable ]]; then
    podman build --layers -t localhost/tuxync-build:bookworm packaging/portable
    mkdir "$work/source"
    cp -r CMakeLists.txt VERSION LICENSE COPYING src tests packaging docs "$work/source/"
    podman run --rm --network=none -v "$work/source:/source:ro" -v "$app:/app:rw" \
        localhost/tuxync-build:bookworm bash /source/packaging/portable/stage.sh /app
else
    install -s "$out/build/tuxync" "$app/usr/bin/"
    install /usr/bin/openssl "$app/usr/bin/"
    plugins=$(qmake6 -query QT_INSTALL_PLUGINS)
    for plugin in platforms/{xcb,wayland} tls/opensslbackend imageformats/svg iconengines/svgicon platformthemes/xdgdesktopportal; do
        install -Dm755 "$plugins/${plugin%/*}/libq${plugin#*/}.so" "$app/usr/plugins/${plugin%/*}/libq${plugin#*/}.so"
    done
    for plugin in wayland-shell-integration/libxdg-shell.so wayland-decoration-client/libbradient.so; do
        install -Dm755 "$plugins/$plugin" "$app/usr/plugins/$plugin"
    done
    # Use the desktop's graphics drivers, glibc, font stack and system bus.
    ldd "$app/usr/bin/tuxync" "$app/usr/bin/openssl" "$app"/usr/plugins/*/*.so |
        awk '$2=="=>" && $3 ~ /^\// {print $3}' | sort -u > "$work/libraries"
    sources=(/usr/bin/openssl "$plugins/platforms/libqxcb.so")
    while read -r lib; do
        case "${lib##*/}" in
            libei.so*|libQt6*|libicu*|libssl.*|libcrypto.*|libXi.*|libX11-xcb.*|libXRes.*|libXtst.*|libxcb-*|libxkbcommon*|libdouble-conversion*|libmd4c*|libb2.*|liburing.*|libproxy.*|libpxbackend*|libduktape*|libpcre2-16*)
                cp -L "$lib" "$app/usr/lib/"
                sources+=("$lib") ;;
        esac
    done < "$work/libraries"
    pacman -Qqo "${sources[@]}" | sort -u > "$work/packages"
    while read -r package; do
        pacman -Q "$package" >> "$app/usr/share/components.txt"
        if [[ -d "/usr/share/licenses/$package" ]]; then
            cp -rL "/usr/share/licenses/$package" "$app/usr/share/licenses/"
        fi
    done < "$work/packages"
fi
printf '[Paths]\nPrefix=..\nPlugins=plugins\n' > "$app/usr/bin/qt.conf"
cp VERSION "$app/usr/share/"
install -Dm644 LICENSE "$app/usr/share/licenses/tuxync/LICENSE"
install -Dm644 COPYING "$app/usr/share/licenses/tuxync/COPYING"
ARCH=x86_64 "$work/squashfs-root/AppRun" --no-appstream --runtime-file "$out/runtime-x86_64" \
    "$app" "$work/Tuxync-x86_64.AppImage"
mv "$work/Tuxync-x86_64.AppImage" "$out/"
cd "$out"
sha256sum Tuxync-x86_64.AppImage > Tuxync-x86_64.AppImage.sha256
