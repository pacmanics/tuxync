"""Install or remove the optional Cinnamon menu integration for the current user."""
import argparse
import os
from pathlib import Path
import shutil

from gi.repository import Gio

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--remove", action="store_true")
args = parser.parse_args()
uuid = "menu@tuxync"
source = Path(__file__).parent / uuid
target = Path(os.environ.get("XDG_DATA_HOME") or Path.home() / ".local/share") / "cinnamon/extensions" / uuid
settings = Gio.Settings.new("org.cinnamon")
key = "enabled-extensions"
enabled = settings.get_strv(key)
if args.remove:
    if not settings.set_strv(key, [name for name in enabled if name != uuid]):
        raise SystemExit("Cannot disable extension")
    Gio.Settings.sync()
    for name in ("metadata.json", "extension.js"):
        (target / name).unlink(missing_ok=True)
    if target.exists():
        target.rmdir()
else:
    if target.is_symlink() or target.exists():
        raise SystemExit("Extension directory already exists. Remove the previous version first.")
    shutil.copytree(source, target)
    if uuid not in enabled and not settings.set_strv(key, enabled + [uuid]):
        raise SystemExit("Cannot enable extension")
    Gio.Settings.sync()
