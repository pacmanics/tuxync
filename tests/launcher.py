"""Validate the AppImage menu entry in an isolated user data directory."""
import hashlib
import os
from pathlib import Path
import subprocess
import tempfile

with tempfile.TemporaryDirectory() as work:
    home = Path(work) / "Desktop User"
    data = home / "Custom Data 100%"
    env = dict(os.environ, HOME=str(home), XDG_DATA_HOME=str(data))
    subprocess.run(["packaging/install-appimage.sh"], env=env, check=True)
    entry = (data / "applications/tuxync.desktop").read_text().splitlines()
    artwork = Path("packaging/tuxync.svg").read_bytes()
    revision = hashlib.sha256(artwork).hexdigest()[:16]
    icon = data / f"icons/hicolor/scalable/apps/tuxync-{revision}.svg"
    assert f"Icon={icon}" in entry
    assert icon.read_bytes() == artwork
    image = home / "Applications/Tuxync-x86_64.AppImage"
    assert f'Exec="{image}"' in entry
    assert os.access(image, os.X_OK)
