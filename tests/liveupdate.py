"""Upgrade paired AppImages in place on two private X servers."""
from pathlib import Path
import os
import shutil
import subprocess
import sys
import tempfile
import time

from Xlib import X
from session import Node, wait
from upgrade import digest


def read(node):
    try:
        return node.read()
    except (OSError, ValueError):
        return {}


def ready(node, other):
    return read(node).get("peers", {}).get(other.id, {}).get("ready")


def update(node, other, installed, image, version, cancel=False):
    def prompt():
        for window in node.root.query_tree().children:
            if window.get_wm_name() == "Update Tuxync" and window.get_attributes().map_state == X.IsViewable:
                return window

    old = node.read()
    gui = subprocess.Popen([str(image)], env=node.env)
    try:
        dialog = wait(prompt)
        start = time.monotonic()
        subprocess.run(["xdotool", "windowfocus", str(dialog.id), "key",
                        "Escape" if cancel else "Return"], env=node.env, check=True)
        if cancel:
            wait(lambda: not prompt())
            assert ready(node, other) and node.proc.poll() is None
            subprocess.run([str(image)], env=node.env, check=True, timeout=4)
            wait(prompt)
            assert gui.poll() is None
            return
        wait(lambda: read(node).get("serviceVersion") == version, 12)
        if old["client"]:
            wait(lambda: ready(node, other) and ready(other, node), 10)
        else:
            wait(lambda: read(node).get("peers", {}).get(other.id, {}).get("versionMismatch"), 10)
            assert not ready(node, other)
            node.fake(X.MotionNotify, x=799, y=250)
            time.sleep(.2)
            assert node.root.query_pointer().root_x == 799
            node.fake(X.MotionNotify, x=400, y=250)
        print("Reconnected", "subsystem" if old["client"] else "main",
              round(time.monotonic() - start, 3), "seconds")
        new = node.read()
        assert new["id"] == old["id"] and new["prefs"] == old["prefs"]
        assert new["launcher"] == str(installed)
        wait(lambda: read(other).get("peers", {}).get(node.id, {}).get("serviceVersion") == version)
        assert digest(installed) == digest(image)
        assert node.proc.wait(timeout=4) == 0
        wait(lambda: not list(installed.parent.glob(".tuxync-update-*")))
        assert gui.poll() is None
    finally:
        gui.terminate()
        gui.wait(timeout=4)


def exercise(root, old, image, version):
    nodes, files, frontends = [], [], []
    try:
        for index in range(2):
            installed = root / f"Desktop {index}.AppImage"
            shutil.copy2(old, installed)
            sys.argv[1] = str(installed)
            files.append(installed)
            nodes.append(Node(root, index))
        host, peer = nodes
        login = peer.home / "autostart/tuxync.desktop"
        login.parent.mkdir()
        login.write_text(f'[Desktop Entry]\nType=Application\nName=Tuxync\nExec="{files[1]}" --service\n')
        host.send("add", address="127.0.0.1", port=peer.port)
        wait(lambda: peer.id in host.read()["pending"])
        host.send("approve", id=peer.id)
        peer.send("approve", id=host.id)
        wait(lambda: ready(host, peer))
        for node, installed in zip(nodes, files):
            frontends.append(subprocess.Popen([str(installed)], env=node.env))
            wait(lambda: any(w.get_wm_name() == "Tuxync" for w in node.root.query_tree().children))
        update(host, peer, files[0], image, version, cancel=True)
        assert all(proc.poll() is None for proc in frontends)
        assert digest(files[0]) == digest(old)
        update(host, peer, files[0], image, version)
        frontends[0].wait(timeout=4)
        assert frontends[1].poll() is None
        if "--installed" in sys.argv:
            replacement = root / "replacement"
            shutil.copy2(image, replacement)
            os.replace(replacement, files[1])
            update(peer, host, files[1], files[1], version)
        else:
            for sender, receiver in ((host, peer), (peer, host)):
                sender.send("device", id=receiver.id, values=dict(files=True))
                sender.send("prefs", values=dict(files=True))
            wait(lambda: host.read()["peers"][peer.id].get("remoteFiles") and
                 host.read()["peers"][peer.id].get("dataConnected"))
            info = host.read()["peers"][peer.id]
            assert info["canSendUpdate"] and not info["filePaste"] and not info["directDrop"]
            other_file = root / "notes.txt"
            other_file.write_text("test")
            host.send("send", id=peer.id, paths=[str(other_file)])
            wait(lambda: "Versions differ" in host.read()["transfer"])
            assert not (peer.home / "in" / other_file.name).exists()
            host.send("send", id=peer.id, paths=[str(files[0])])
            received = peer.home / "in" / f"Tuxync-{version}-x86_64.AppImage"
            wait(received.exists, 30)
            wait(lambda: "verified" in host.read()["transfer"])
            assert not received.stat().st_mode & 0o111
            assert digest(received) == digest(image)
            # Simulate the local user allowing execution of the verified test artifact.
            received.chmod(0o700)
            update(peer, host, files[1], received, version)
        frontends[1].wait(timeout=4)
        assert not (host.home / "autostart/tuxync.desktop").exists()
        assert f'Exec="{files[1]}"\n' in login.read_text()
        host.fake(X.MotionNotify, x=799, y=250)
        wait(lambda: peer.root.query_pointer().root_x == 0)
        host.fake(X.KeyPress, 38)
        wait(lambda: peer.pressed(38))
        host.fake(X.KeyRelease, 38)
        wait(lambda: not peer.pressed(38))
        print("Live AppImage update, cancellation, pairing and X11 handoff passed")
    finally:
        for proc in frontends:
            if proc.poll() is None:
                proc.terminate()
                proc.wait(timeout=4)
        for node in nodes:
            if read(node):
                node.send("stop")
                wait(lambda: not (node.home / "tuxync.sock").exists())
            node.close()


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as temp:
        exercise(Path(temp), Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve(),
                 (Path(__file__).resolve().parents[1] / "VERSION").read_text().strip())
