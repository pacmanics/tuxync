"""Opt-in loopback stress test. Allow at least 5 GiB of temporary storage."""
from contextlib import ExitStack
from pathlib import Path
import shutil
import statistics
import tempfile
import time

from Xlib import X
from session import Node, wait
from upgrade import digest


def measure(host, peer):
    for kind in ("key", "pointer"):
        samples = []
        for i in range(40):
            start = time.perf_counter_ns()
            if kind == "key":
                down = i % 2 == 0
                host.fake(X.KeyPress if down else X.KeyRelease, 38)
                while peer.pressed(38) != down:
                    assert time.perf_counter_ns() - start < 1_000_000_000
            else:
                x = peer.root.query_pointer().root_x
                host.fake(X.MotionNotify, x=400, y=299)
                while peer.root.query_pointer().root_x == x:
                    assert time.perf_counter_ns() - start < 1_000_000_000
            samples.append((time.perf_counter_ns() - start) / 1000)
        print(kind, "median us", statistics.median(samples), "p95 us", sorted(samples)[37], flush=True)


with tempfile.TemporaryDirectory() as temp, ExitStack() as stack:
    root = Path(temp)
    assert shutil.disk_usage(root).free > 5 * 1024**3
    host = Node(root, 0)
    stack.callback(host.close)
    peer = Node(root, 1)
    stack.callback(peer.close)
    host.send("add", address="127.0.0.1", port=peer.port)
    wait(lambda: host.id in peer.read()["pending"])
    host.send("approve", id=peer.id)
    peer.send("approve", id=host.id)
    wait(lambda: host.read()["peers"].get(peer.id, {}).get("ready"))
    for source, target in [(host, peer), (peer, host)]:
        source.send("device", id=target.id, values=dict(files=True))
        source.send("prefs", values=dict(files=True))
    wait(lambda: host.read()["peers"][peer.id].get("dataConnected"))
    folder = root / "Batch"
    small = folder / "Small"
    small.mkdir(parents=True)
    (folder / "Empty").mkdir()
    for i in range(10001):
        (small / str(i)).write_text(str(i))
    large = folder / "Large"
    with large.open("wb") as stream:
        for i in range(4097):
            stream.seek(i * 1024**2)
            stream.write(i.to_bytes(4, "big"))
    host.fake(X.MotionNotify, x=799, y=250)
    wait(lambda: peer.root.query_pointer().root_x == 0 and host.root.query_pointer().root_x == 399)
    print("Idle", flush=True)
    measure(host, peer)
    start = time.monotonic()
    host.send("send", id=peer.id, paths=[str(folder)])
    wait(lambda: host.read()["job"].get("done", 0) > 1024**2, 120)
    print("Under load", flush=True)
    measure(host, peer)
    assert host.read()["job"]
    received = peer.home / "in" / folder.name
    def completed():
        if received.exists():
            return True
        state = host.read()
        if not state.get("controlling"):
            raise RuntimeError("Input control was interrupted during the transfer")
        if not state["job"] and not received.exists():
            raise RuntimeError("Transfer stopped: " + state["transfer"].split(" · ")[0])
        return received.exists()

    wait(completed, 360)
    print("Transfer seconds", round(time.monotonic() - start, 2), flush=True)
    assert (received / "Empty").is_dir()
    assert digest(large) == digest(received / "Large")
    assert all((received / "Small" / str(i)).read_text() == str(i) for i in range(10001))
    print("Verified", large.stat().st_size, "bytes, 10,001 small files and an empty directory")
