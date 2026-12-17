"""Interrupt an isolated, encrypted control link without delivering TCP shutdown."""
from contextlib import ExitStack
from pathlib import Path
import select
import socket
import tempfile
import threading
import time

from Xlib import X
from session import Node, wait


class Pipe:
    def __init__(self, listener, peer):
        self.down = set()
        self.done = threading.Event()
        self.peer = peer
        self.listener = listener
        self.thread = threading.Thread(target=self.forward)
        self.thread.start()

    def forward(self):
        while not self.done.is_set():
            if not select.select([self.listener], [], [], 0.1)[0]:
                continue
            with self.listener.accept()[0] as host, socket.create_connection(
                    ("127.0.0.1", self.peer.port), timeout=2) as peer:
                sockets = (host, peer)
                for sock in sockets:
                    sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
                while not self.done.is_set():
                    for sock in select.select(sockets, [], [], 0.05)[0]:
                        direction = sockets.index(sock)
                        try:
                            data = sock.recv(65536)
                            if not data:
                                self.done.wait()
                                return
                            if direction not in self.down:
                                sockets[1 - direction].sendall(data)
                        except OSError:
                            self.done.wait()
                            return

    def close(self):
        self.done.set()
        self.thread.join(timeout=3)
        assert not self.thread.is_alive()


def check_buttons(host, peer):
    peer.root.change_attributes(event_mask=X.ButtonPressMask | X.ButtonReleaseMask)
    peer.x.sync()
    for code in (4, 5, 6, 7, 8, 9):
        for kind in (X.ButtonPress, X.ButtonRelease):
            host.fake(kind, code)
            wait(peer.x.pending_events)
            event = peer.x.next_event()
            assert (event.type, event.detail) == (kind, code)
    peer.root.change_attributes(event_mask=0)
    peer.x.sync()


def exercise(host, peer, listener):
    port = listener.getsockname()[1]
    for index, blocked in enumerate(({0, 1}, {0}, {1})):
        pipe = Pipe(listener, peer)
        try:
            if not index:
                host.send("add", address="127.0.0.1", port=port)
                wait(lambda: host.id in peer.read()["pending"])
                host.send("approve", id=peer.id)
                peer.send("approve", id=host.id)
            wait(lambda: host.read()["peers"].get(peer.id, {}).get("ready"), 10)
            assert host.read()["peers"][peer.id]["port"] == port
            host.fake(X.MotionNotify, x=799, y=250)
            wait(lambda: host.root.query_pointer().root_x == 399)
            if not index:
                check_buttons(host, peer)
            host.fake(X.KeyPress, 50)
            host.fake(X.ButtonPress, 1)
            wait(lambda: peer.pressed(50) and peer.root.query_pointer().mask & X.Button1Mask)
            peer.send("prefs", values=dict(clipboard=False))
            time.sleep(0.25)
            assert peer.pressed(50) and peer.root.query_pointer().mask & X.Button1Mask
            pipe.down = blocked
            start = time.monotonic()
            wait(lambda: not peer.pressed(50) and not peer.root.query_pointer().mask & X.Button1Mask, 1.5)
            wait(lambda: not host.read()["peers"][peer.id].get("online"), 1.5)
            elapsed = time.monotonic() - start
            assert elapsed < 1.5
            host.fake(X.ButtonRelease, 1)
            host.fake(X.KeyRelease, 50)
            host.fake(X.MotionNotify, x=250, y=150)
            wait(lambda: host.root.query_pointer().root_x == 250)
            assert host.root.grab_keyboard(False, X.GrabModeAsync, X.GrabModeAsync, X.CurrentTime) == X.GrabSuccess
            host.x.ungrab_keyboard(X.CurrentTime)
            host.x.sync()
            print("Dropped directions", sorted(blocked), "released both desktops in", round(elapsed, 3), "s")
        finally:
            pipe.close()


if __name__ == "__main__":
    with ExitStack() as stack:
        root = Path(stack.enter_context(tempfile.TemporaryDirectory()))
        host = Node(root, 0)
        stack.callback(host.close)
        peer = Node(root, 1)
        stack.callback(peer.close)
        listener = stack.enter_context(socket.socket())
        listener.bind(("127.0.0.1", 0))
        listener.listen()
        exercise(host, peer, listener)
