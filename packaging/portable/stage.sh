#!/usr/bin/env bash
# Run in the Debian builder with a read-only source tree and a private staging directory.
set -euo pipefail
app=$1
cmake -S /source -B /build/tuxync -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build /build/tuxync --target tuxync --parallel 5
install -s /build/tuxync/tuxync "$app/usr/bin/"
install /usr/bin/openssl "$app/usr/bin/"
plugins=$(qmake6 -query QT_INSTALL_PLUGINS)
for plugin in platforms/libq{xcb,wayland-generic}.so tls/libqopensslbackend.so \
    imageformats/libqsvg.so iconengines/libqsvgicon.so wayland-shell-integration/libxdg-shell.so \
    wayland-decoration-client/libbradient.so platforminputcontexts/lib{compose,ibus}platforminputcontextplugin.so; do
    install -Dm755 "$plugins/$plugin" "$app/usr/plugins/$plugin"
done

# Leave glibc, graphics drivers, font configuration and the session bus on the desktop.
ldd "$app/usr/bin/tuxync" /usr/bin/openssl "$app"/usr/plugins/*/*.so |
    awk '$2=="=>" && $3 ~ /^\// {print $3}' | sort -u > /build/libraries
sources=(/usr/bin/openssl)
for f in "$app"/usr/plugins/*/*.so; do
    sources+=("$plugins/${f#*usr/plugins/}")
done
while read -r lib; do
    case "${lib##*/}" in
        libei.so*) ;;
        libkeyutils.*|libcom_err.*) sources+=("/lib/x86_64-linux-gnu/${lib##*/}") ;;
        libQt6*|libicu*|libssl.*|libcrypto.*|libXi.*|libX11-xcb.*|libXRes.*|libXtst.*|libxcb-*|libxkbcommon*|libdouble-conversion*|libmd4c*|libb2.*|libproxy.*|libpcre2-16*|libOpenGL.*|libgomp.*|libgssapi_krb5.*|libkrb5.*|libk5crypto.*|libkrb5support.*|libharfbuzz.*|libgraphite2.*|libpng16.*)
            sources+=("$(realpath "$lib")") ;;
        *) continue ;;
    esac
    cp -L "$lib" "$app/usr/lib/"
done < /build/libraries
share="$app/usr/share"
install -Dm644 /etc/ssl/openssl.cnf "$share/tuxync/openssl.cnf"
dpkg-query -S "${sources[@]}" | sed 's/: .*//' | sort -u > /build/packages
while read -r pkg; do
    dpkg-query -W -f='${Package} ${Version} (source: ${source:Package} ${source:Version})\n' "$pkg" >> "$share/components.txt"
    install -Dm644 "/usr/share/doc/${pkg%%:*}/copyright" "$share/licenses/${pkg%%:*}/copyright"
done < /build/packages
echo 'libei 1.3.901' >> "$share/components.txt"
install -Dm644 /build/libei-1.3.901/COPYING "$share/licenses/libei/COPYING"
cp -rL /usr/share/common-licenses "$share/licenses/"
