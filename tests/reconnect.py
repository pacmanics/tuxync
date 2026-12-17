"""Verify endpoint changes against isolated TLS peers with identical hostnames."""
from contextlib import ExitStack
import json
from pathlib import Path
import tempfile
import time

from session import Node, wait


def exercise(host, peer, other):
    host.send("add", address="127.0.0.1", port=peer.port)
    wait(lambda: host.id in peer.read()["pending"])
    host.send("approve", id=peer.id)
    peer.send("approve", id=host.id)
    wait(lambda: host.read()["peers"].get(peer.id, {}).get("ready"))
    assert host.read()["serviceVersion"] == host.read()["peers"][peer.id]["serviceVersion"]
    host.send("stop")
    host.proc.wait(timeout=3)
    path = host.home / "tuxync/state.json"
    saved = json.loads(path.read_text())
    # Model a DHCP change while the host was away.
    saved["peers"][peer.id]["address"] = "127.0.0.2"
    path.write_text(json.dumps(saved))
    peer.send("prefs", values=dict(port=35490))
    wait(lambda: peer.read()["tcpPort"] == 35490)
    host.start()
    host.send("scan")
    wait(lambda: "127.0.0.1:35490" in host.read()["found"], 12)
    wait(lambda: host.read()["peers"].get(peer.id, {}).get("ready"), 22)
    record = host.read()["peers"][peer.id]
    assert record["address"] == "127.0.0.1" and record["port"] == 35490
    assert list(host.read()["peers"]) == [peer.id]
    assert not other.read()["pending"] and not other.read()["peers"]
    host.send("device", id=peer.id, values=dict(paused=True))
    wait(lambda: not host.read()["peers"][peer.id].get("online"))
    time.sleep(3.2)
    assert not host.read()["peers"][peer.id].get("online")
    host.send("device", id=peer.id, values=dict(paused=False))
    wait(lambda: host.read()["peers"].get(peer.id, {}).get("ready"))
    print("Pinned reconnect after address and port changes, hostname collision and pause passed")


if __name__ == "__main__":
    with ExitStack() as stack:
        root = Path(stack.enter_context(tempfile.TemporaryDirectory()))
        nodes = []
        for i in range(3):
            node = Node(root, i)
            stack.callback(node.close)
            nodes.append(node)
        exercise(*nodes)
