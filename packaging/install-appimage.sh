#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
source_dir="$PWD/build-appimage"
destination="$HOME/Applications/Tuxync-x86_64.AppImage"
data="${XDG_DATA_HOME:-$HOME/.local/share}"
(cd "$source_dir" && sha256sum --check Tuxync-x86_64.AppImage.sha256)
mkdir -p "$HOME/Applications" "$data/applications"
temporary=$(mktemp "$HOME/Applications/.tuxync.XXXXXXXX")
trap 'rm -f -- "$temporary"' EXIT
install -m755 "$source_dir/Tuxync-x86_64.AppImage" "$temporary"
mv -T "$temporary" "$destination"
# Cinnamon may retain a texture when only the contents of the icon change.
digest=$(sha256sum packaging/tuxync.svg)
icon="$data/icons/hicolor/scalable/apps/tuxync-${digest:0:16}.svg"
install -Dm644 packaging/tuxync.svg "$icon"
python3 - "$destination" "$data/applications/tuxync.desktop" "$icon" <<'PY'
from pathlib import Path
import sys

path = sys.argv[1]
icon = str(Path(sys.argv[3]).absolute())
if any(c in value for value in (path, icon) for c in "\n\r"):
    raise ValueError("Invalid launcher path")
path = path.replace("%", "%%").replace("\\", "\\\\\\\\")
for char in '"$`':
    path = path.replace(char, "\\\\" + char)
entry = Path("packaging/tuxync.desktop").read_text()
# Pin the AppImage launcher to the bundled artwork even with a custom icon theme.
entry = entry.replace("Icon=tuxync", "Icon=" + icon.replace("\\", "\\\\"))
Path(sys.argv[2]).write_text(entry.replace("Exec=tuxync", f'Exec="{path}"'))
PY
desktop-file-validate "$data/applications/tuxync.desktop"
