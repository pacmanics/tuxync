"""Copy an actual Spectacle capture between isolated X11 displays."""
from contextlib import ExitStack
from pathlib import Path
import subprocess
import tempfile

from menu import private_bus
from richclipboard import digest
from session import Node, wait


def exercise(stack, host, peer):
    host.send("add", address="127.0.0.1", port=peer.port)
    wait(lambda: host.id in peer.read()["pending"])
    host.send("approve", id=peer.id)
    peer.send("approve", id=host.id)
    wait(lambda: host.read()["peers"].get(peer.id, {}).get("ready"))
    for source, target in [(host, peer), (peer, host)]:
        source.send("device", id=target.id, values=dict(clipboard=True))
        source.send("prefs", values=dict(clipboard=True, files=False))
    wait(lambda: peer.read()["peers"][host.id]["dataConnected"] and
         "image/png" in peer.read()["peers"][host.id]["sharedFormats"])
    env = dict(peer.env, DBUS_SESSION_BUS_ADDRESS=stack.enter_context(private_bus(peer.home)),
               XDG_CACHE_HOME=str(peer.home / "cache"), XDG_DATA_HOME=str(peer.home / "data"),
               QT_QPA_PLATFORMTHEME="generic")
    env.pop("SESSION_MANAGER", None)
    assert not digest(host, "image/png")
    source = subprocess.Popen(["spectacle", "-g", "-f"], env=env)
    try:
        wait(lambda: subprocess.call(["xdotool", "search", "--onlyvisible", "--class",
                                      "spectacle", "windowfocus"], env=env,
                                     stdout=subprocess.DEVNULL) == 0)
        subprocess.run(["xdotool", "key", "ctrl+c"], env=env, check=True)
        png = wait(lambda: digest(peer, "image/png"))
        wait(lambda: digest(host, "image/png") == png)
        assert not digest(host, "text/uri-list")
        print("Spectacle image pasted from subsystem with matching PNG digest")
    finally:
        source.terminate()
        source.wait(timeout=5)


if __name__ == "__main__":
    with ExitStack() as stack:
        root = Path(stack.enter_context(tempfile.TemporaryDirectory()))
        host = Node(root, 0)
        stack.callback(host.close)
        peer = Node(root, 1)
        stack.callback(peer.close)
        exercise(stack, host, peer)
