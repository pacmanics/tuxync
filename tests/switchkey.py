"""Cycle across disconnected displays without leaking shortcuts to a peer."""
from contextlib import ExitStack
from pathlib import Path
import tempfile
import time

from Xlib import X
from session import Node, wait


def tap(key):
    host.fake(X.KeyPress, key)
    host.fake(X.KeyRelease, key)


def check_route(target):
    host.fake(X.KeyPress, 38)
    if target:
        wait(lambda: target.pressed(38))
    time.sleep(.08)
    assert [node for node in peers if node.pressed(38)] == ([target] if target else [])
    host.fake(X.KeyRelease, 38)
    wait(lambda: not any(node.pressed(38) for node in peers))


with tempfile.TemporaryDirectory() as directory, ExitStack() as stack:
    nodes = []
    for index, size in enumerate(["800x600", "1024x768", "900x700"]):
        node = Node(Path(directory), index, size)
        stack.callback(node.close)
        nodes.append(node)
    host, first, second = nodes
    peers = [first, second]
    layout = {}
    for index, peer in enumerate(peers):
        host.send("add", address="127.0.0.1", port=peer.port)
        wait(lambda: peer.id in host.read()["pending"] and host.id in peer.read()["pending"])
        host.send("approve", id=peer.id)
        peer.send("approve", id=host.id)
        wait(lambda: host.read()["peers"].get(peer.id, {}).get("ready"))
        screen = host.read()["peers"][peer.id]["screens"][0]
        layout[f"{peer.id}/{screen['name']}/0"] = [1000 + index * 1500, 0, 800, 600]
        peer.fake(X.MotionNotify, x=42, y=42)
    host.root.grab_key(95, 0, False, X.GrabModeAsync, X.GrabModeAsync)
    host.x.sync()
    host.send("prefs", values=dict(switchKey=11, layout=layout))
    wait(lambda: host.read()["switchConflict"])
    host.root.ungrab_key(95, 0)
    host.x.sync()
    host.send("prefs", values=dict(switchKey=11))
    wait(lambda: not host.read()["switchConflict"])
    tap(95)
    wait(lambda: first.root.query_pointer().root_x > 400)
    check_route(first)
    host.fake(X.KeyPress, 50)
    wait(lambda: first.pressed(50))
    host.fake(X.KeyPress, 95)
    wait(lambda: first.pressed(95))
    host.fake(X.KeyRelease, 95)
    host.fake(X.KeyRelease, 50)
    wait(lambda: not first.pressed(50) and not first.pressed(95))
    first.root.change_attributes(event_mask=X.KeyPressMask | X.KeyReleaseMask)
    first.x.sync()
    host.fake(X.KeyPress, 38)
    wait(lambda: first.x.pending_events() >= 3)
    assert first.pressed(38)
    host.fake(X.KeyRelease, 38)
    wait(lambda: not first.pressed(38))
    tap(95)
    wait(lambda: second.root.query_pointer().root_x > 400)
    check_route(second)
    tap(95)
    time.sleep(.1)
    check_route(None)
    host.send("device", id=first.id, values=dict(paused=True))
    wait(lambda: not host.read()["peers"][first.id].get("ready"))
    tap(95)
    time.sleep(.1)
    check_route(second)
    tap(96)
    time.sleep(.1)
    check_route(None)
    host.send("prefs", values=dict(escape=11))
    wait(lambda: host.read()["prefs"]["switchKey"] == 0)
    tap(95)
    time.sleep(.1)
    check_route(None)
    print("Shortcut conflict, routing, repeat, pause and emergency return passed")
