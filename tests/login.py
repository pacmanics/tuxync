"""Start a paired subsystem from its XDG login entry after the AppImage moves."""
from contextlib import ExitStack
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

from Xlib import X
from session import Node, wait


def exercise(root, stack):
    installed = root / "Applications" / "Tuxync Desktop.AppImage"
    installed.parent.mkdir()
    shutil.copy2(sys.argv[1], installed)
    sys.argv[1] = str(installed)
    host = Node(root, 0)
    stack.callback(host.close)
    peer = Node(root, 1)
    stack.callback(peer.close)
    host.send("add", address="127.0.0.1", port=peer.port)
    wait(lambda: host.id in peer.read()["pending"])
    host.send("approve", id=peer.id)
    peer.send("approve", id=host.id)

    def connected():
        return host.read()["peers"].get(peer.id, {}).get("ready")

    wait(connected)
    entry = peer.home / "autostart/tuxync.desktop"
    entry.parent.mkdir()
    entry.write_text('[Desktop Entry]\nType=Application\nName=Tuxync\n'
                     'Exec="/missing/Downloads/Tuxync.AppImage" --service\n')
    # A user may open a downloaded copy while the installed service is already running.
    download = root / "Download.AppImage"
    shutil.copy2(installed, download)
    gui = subprocess.Popen([download], env=peer.env)
    try:
        wait(lambda: f'Exec="{installed}"\n' in entry.read_text())
        subprocess.run(["desktop-file-validate", entry], check=True)
    finally:
        gui.terminate()
        gui.wait(timeout=5)
    download.unlink()
    peer.send("stop")
    peer.proc.wait(timeout=5)
    wait(lambda: not connected())
    try:
        subprocess.run(["gio", "launch", entry], env=peer.env, check=True)
        wait(lambda: any(w.get_wm_name() == "Tuxync" and
                         w.get_attributes().map_state == X.IsViewable
                         for w in peer.root.query_tree().children))
        wait(connected, 20)
        current = peer.read()
        assert current["client"] and current["id"] == peer.id and current["listening"]
        assert current["launcher"] == str(installed)
        host.fake(X.MotionNotify, x=799, y=250)
        wait(lambda: peer.root.query_pointer().root_x == 0)
        host.fake(X.KeyPress, 38)
        wait(lambda: peer.pressed(38))
        host.fake(X.KeyRelease, 38)
        wait(lambda: not peer.pressed(38))
        print("Subsystem login, visible window, pairing, input and launcher migration passed")
    finally:
        if (peer.home / "tuxync.sock").exists():
            peer.send("stop")
            wait(lambda: not (peer.home / "tuxync.sock").exists())


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as work, ExitStack() as stack:
        exercise(Path(work), stack)
