"""Send a release image between isolated peers. Use an earlier executable for compatibility."""
import hashlib
from pathlib import Path
import sys
import tempfile
import time

from session import Node, wait


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def exercise(host, peer, image):
    host.send("add", address="127.0.0.1", port=peer.port)
    wait(lambda: peer.id in host.read()["pending"])
    host.send("approve", id=peer.id)
    peer.send("approve", id=host.id)
    wait(lambda: host.read()["peers"].get(peer.id, {}).get("ready"))
    for source, target in [(host, peer), (peer, host)]:
        source.send("device", id=target.id, values=dict(files=True))
        source.send("prefs", values=dict(files=True))
    time.sleep(3.2)
    host.send("send", id=peer.id, paths=[str(image)])
    received = peer.home / "in" / image.name
    wait(received.exists, 30)
    assert digest(received) == digest(image)
    assert received.stat().st_mode & 0o111 == 0
    wait(lambda: "verified" in host.read()["transfer"])
    print("Verified", image.name, received.stat().st_size, digest(received))


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as temp:
        nodes = []
        try:
            for index in range(2):
                nodes.append(Node(Path(temp), index))
            exercise(*nodes, Path(sys.argv[2]).resolve())
        finally:
            for node in nodes:
                node.close()
