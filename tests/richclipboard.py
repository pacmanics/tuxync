"""Check large clipboard payloads and format permissions on private X servers."""
from contextlib import ExitStack
from pathlib import Path
import json
import os
import subprocess
import sys
import tempfile
import time

from session import Node, wait


helper = Path(os.environ.get("TUXYNC_TEST_CLIPBOARD",
                             Path(sys.argv[1]).with_name("test-clipboard"))).resolve()


def digest(node, mime):
    return subprocess.check_output([helper, "--digest", mime], env=node.env).strip()


def migrate(node, full_access):
    node.send("stop")
    node.proc.wait(timeout=4)
    path = node.home / "tuxync/state.json"
    previous = json.loads(path.read_text())
    previous["version"] = 1
    previous["prefs"].update(clipboard=True, text=True, html=True, images=full_access,
                             fileClipboard=True)
    path.write_text(json.dumps(previous))
    node.start()
    current = node.read()
    assert current["id"] == node.id and current["clipboard"] is full_access
    assert not set(current["prefs"]).intersection({"text", "html", "images", "fileClipboard"})
    assert json.loads(path.read_text())["version"] == 2


def exercise(host, peer):
    migrate(host, False)
    migrate(peer, True)
    host.send("add", address="127.0.0.1", port=peer.port)
    wait(lambda: host.id in peer.read()["pending"])
    host.send("approve", id=peer.id)
    peer.send("approve", id=host.id)
    wait(lambda: host.read()["peers"].get(peer.id, {}).get("ready"))
    for source, target in [(host, peer), (peer, host)]:
        source.send("device", id=target.id, values=dict(clipboard=True))
        source.send("prefs", values=dict(clipboard=True, files=False))
    wait(lambda: host.read()["peers"][peer.id]["dataConnected"])
    writer = subprocess.Popen([helper, "--rich"], env=host.env)
    try:
        png = wait(lambda: digest(host, "image/png"))
        text = wait(lambda: digest(host, "text/plain"))
        assert digest(host, "text/html")
        wait(lambda: digest(peer, "image/png") == png)
        assert digest(peer, "text/plain") == text
        assert digest(peer, "text/html") == digest(host, "text/html")
    finally:
        writer.terminate()
        writer.wait()
    writer = subprocess.Popen([helper, "--too-large"], env=host.env)
    try:
        wait(lambda: "Clipboard exceeds" in host.read()["transfer"])
        assert digest(peer, "image/png") == png
    finally:
        writer.terminate()
        writer.wait()
    host.send("prefs", values=dict(clipboard=False))
    wait(lambda: not peer.read()["peers"][host.id]["sharedFormats"])
    writer = subprocess.Popen([helper, "--screenshot"], env=peer.env)
    try:
        wait(lambda: digest(peer, "image/png") != png and digest(peer, "image/png"))
        time.sleep(.3)
        assert not digest(host, "image/png")
    finally:
        writer.terminate()
        writer.wait()
    host.send("prefs", values=dict(clipboard=True))
    wait(lambda: "image/png" in peer.read()["peers"][host.id]["sharedFormats"])
    writer = subprocess.Popen([helper, "--screenshot"], env=peer.env)
    try:
        screenshot = wait(lambda: digest(peer, "image/png"))
        wait(lambda: digest(host, "image/png") == screenshot)
        assert not digest(host, "text/plain")
    finally:
        writer.terminate()
        writer.wait()
    print("Large PNG, HTML and text, clipboard isolation, size limit and reverse paste passed")


if __name__ == "__main__":
    with ExitStack() as stack:
        root = Path(stack.enter_context(tempfile.TemporaryDirectory()))
        nodes = []
        for i in range(2):
            node = Node(root, i)
            stack.callback(node.close)
            nodes.append(node)
        exercise(*nodes)
