"""Run with the current AppImage and a lower-version build of the same sources."""
from contextlib import ExitStack
from pathlib import Path
import shutil
import sys
import tempfile

from session import Node, wait
from upgrade import digest


def exercise(root, main, subsystem, newer_main):
    with ExitStack() as stack:
        if newer_main:
            main = Path(shutil.copy2(main, root / "Installed main.AppImage"))
        sys.argv[1] = str(main)
        host = Node(root, 0)
        stack.callback(host.close)
        sys.argv[1] = str(subsystem)
        peer = Node(root, 1)
        stack.callback(peer.close)
        host.send("add", address="127.0.0.1", port=peer.port)
        wait(lambda: host.id in peer.read()["pending"])
        host.send("approve", id=peer.id)
        peer.send("approve", id=host.id)
        for node, other in [(host, peer), (peer, host)]:
            wait(lambda: node.read()["peers"].get(other.id, {}).get("versionMismatch"))
            node.send("device", id=other.id, values=dict(files=True, clipboard=True, autoCopy=True))
            node.send("prefs", values=dict(files=True, clipboard=True))
        for node, other in [(host, peer), (peer, host)]:
            info = node.read()["peers"][other.id]
            assert not any(info[k] for k in ("ready", "eligible", "directDrop", "filePaste", "sharedFormats"))
            assert info["canSendUpdate"] == (newer_main and node is host)
        if not newer_main:
            host.send("send", id=peer.id, paths=[str(main)])
            wait(lambda: "No authorized" in host.read()["transfer"])
            return
        wait(lambda: host.read()["peers"][peer.id]["dataConnected"])
        peer.send("send", id=host.id, paths=[str(subsystem)])
        wait(lambda: "Versions differ" in peer.read()["transfer"])
        host.send("send", id=peer.id, paths=[str(main)])
        version = host.read()["serviceVersion"]
        target = peer.home / "in" / f"Tuxync-{version}-x86_64.AppImage"
        wait(target.exists, 30)
        assert not target.stat().st_mode & 0o111 and digest(target) == digest(main)
        wait(lambda: "Sent and verified" in host.read()["transfer"])
        wait(lambda: not host.read()["updateBusy"])
        replacement = Path(shutil.copy2(subsystem, root / "replacement"))
        replacement.replace(main)
        host.send("send", id=peer.id, paths=[str(main)])
        wait(lambda: "AppImage changed" in host.read()["transfer"])
        assert list(target.parent.iterdir()) == [target]


if __name__ == "__main__":
    current, previous = (Path(arg).resolve() for arg in sys.argv[1:])
    for newer in (True, False):
        with tempfile.TemporaryDirectory() as work:
            a, b = (current, previous) if newer else (previous, current)
            exercise(Path(work), a, b, newer)
    print("Both version orders, update direction and non-executable delivery passed")
