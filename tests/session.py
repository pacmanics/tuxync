"""Run four isolated user services against independent X servers."""
import json
import os
from pathlib import Path
import socket
import statistics
import subprocess
import sys
import tempfile
import time

from Xlib import X, display
from Xlib.ext import xtest


# Keep the fixture independent of an installed service using the normal UDP port.
with socket.socket(type=socket.SOCK_DGRAM) as probe:
    probe.bind(("0.0.0.0", 0))
    loopback_port = str(probe.getsockname()[1])


def wait(check, timeout=6):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if result := check():
            return result
        time.sleep(0.03)
    raise RuntimeError(f"Timed out at {check.__code__.co_firstlineno}")


class Node:
    def __init__(self, base, index, resolution="800x600"):
        self.home = base / str(index)
        self.home.mkdir(mode=0o700)
        read, write = os.pipe()
        self.xvfb = subprocess.Popen(
            ["Xvfb", "-displayfd", str(write), "-screen", "0", resolution + "x24",
             "-nolisten", "tcp"], pass_fds=(write,))
        os.close(write)
        with os.fdopen(read, "rb") as ready:
            number = ready.readline(32)
        if not number.endswith(b"\n") or not number[:-1].isdigit():
            self.xvfb.terminate()
            self.xvfb.wait()
            raise RuntimeError("Xvfb did not report a display number")
        name = ":" + number[:-1].decode("ascii")
        self.x = display.Display(name)
        self.root = self.x.screen().root
        env = dict(os.environ, HOME=str(self.home), DISPLAY=name,
                   XDG_RUNTIME_DIR=str(self.home), XDG_CONFIG_HOME=str(self.home),
                   XDG_SESSION_TYPE="x11", QT_QPA_PLATFORM="xcb", TUXYNC_LOOPBACK=loopback_port)
        env.pop("WAYLAND_DISPLAY", None)
        env.pop("XDG_CURRENT_DESKTOP", None)
        env["DBUS_SESSION_BUS_ADDRESS"] = "disabled:"
        self.env = env
        self.start()
        self.id = self.read()["id"]
        self.port = 35480 + index
        self.send("prefs", values=dict(client=index > 0, port=self.port, input=True,
                                      resistance=1, destination=str(self.home / "in")))
        wait(lambda: self.read().get("port") == self.port)

    def start(self):
        self.proc = subprocess.Popen([sys.argv[1], "--service"], env=self.env)
        wait(lambda: (self.home / "tuxync.sock").exists())

    def send(self, op, **args):
        with self.connect() as s:
            s.recv(65536)
            s.sendall(json.dumps(dict(op=op, **args)).encode() + b"\n")
            s.shutdown(socket.SHUT_WR)
            while s.recv(65536):
                pass

    def connect(self):
        s = socket.socket(socket.AF_UNIX)
        s.settimeout(3)
        s.connect(str(self.home / "tuxync.sock"))
        return s

    def read(self):
        with self.connect() as s:
            return json.loads(s.makefile("rb").readline())

    def fake(self, kind, code=0, **kwargs):
        xtest.fake_input(self.x, kind, code, **kwargs)
        self.x.sync()

    def pressed(self, code):
        return bool(self.x.query_keymap()[code // 8] & (1 << (code % 8)))

    def close(self):
        self.proc.terminate()
        self.proc.wait()
        self.x.close()
        self.xvfb.terminate()
        self.xvfb.wait()


def check_ports(host, client):
    with socket.socket() as tcp, socket.socket(type=socket.SOCK_DGRAM) as udp:
        tcp.bind(("127.0.0.1", 0))
        tcp.listen()
        udp.bind(("0.0.0.0", 0))
        taken = tcp.getsockname()[1]
        blocked = udp.getsockname()[1]
        client.send("prefs", values=dict(port=taken, discoveryPort=blocked))
        wait(lambda: not client.read()["tcpPort"] and not client.read()["udpPort"])
        assert "unavailable" in client.read()["error"]
        assert "unavailable" in client.read()["discoveryError"]
        # Simulate the last automatically chosen TCP port being taken after restart.
        client.send("prefs", values=dict(port=0, discoveryPort=0, lastTcp=taken))
        wait(lambda: client.read()["tcpPort"] and client.read()["udpPort"])
        assert client.read()["udpPort"] != host.read()["udpPort"]
        assert client.read()["udpPort"] != blocked
        assert client.read()["tcpPort"] != taken
        client.send("prefs", values=dict(port=client.port, discoveryPort=0))
        wait(lambda: client.read()["tcpPort"] == client.port)
        assert not client.read()["error"]
        assert not client.read()["discoveryError"]
    print("Occupied manual ports, automatic fallback and manual recovery")


def file_clipboard(host, first, second, helper, folder, path):
    def urls(node):
        data = subprocess.check_output([helper, "--urls"], env=node.env).decode()
        return [Path(name) for name in data.splitlines()]

    host.send("prefs", values=dict(clipboard=False))
    wait(lambda: not host.read()["peers"][first.id]["filePaste"])
    host.send("send", id=first.id, paths=[str(path)], paste=True)
    wait(lambda: "Enable clipboard and file sharing" in host.read()["transfer"])
    assert not urls(first)
    host.send("prefs", values=dict(clipboard=True))
    wait(lambda: host.read()["peers"][first.id]["filePaste"])
    for source, target in [(host, first), (first, host)]:
        source.send("device", id=target.id, values=dict(autoCopy=True))
    wait(lambda: host.read()["peers"][first.id]["remoteAutoCopy"])
    writer = subprocess.Popen([helper, "--file", str(path)], env=host.env)
    try:
        wait(lambda: urls(host) == [path])
        time.sleep(.15)
        assert subprocess.check_output([helper], env=first.env) != b"private-file-selection"
        # A local helper advertising the same MIME type is not Nemo.
        host.fake(X.MotionNotify, x=799, y=250)
        wait(lambda: first.root.query_pointer().root_x == 0 and host.root.query_pointer().root_x == 399)
        time.sleep(.2)
        host.fake(X.MotionNotify, x=300, y=299)
        wait(lambda: host.root.query_pointer().root_x == 799)
        host.fake(X.MotionNotify, x=399, y=299)
        assert not list((first.home / "in").glob("Copy-*"))
        host.send("send", id=first.id, paths=[str(folder), str(path)], paste=True)
        wait(lambda: "Ready to paste" in first.read()["transfer"])
        directory, received = urls(first)
        assert (directory / "nested/Empty folder").is_dir()
        assert not (directory / ".hidden").exists()
        assert directory.parent == received.parent
        assert directory.parent.parent == first.home / "in"
        assert (directory / "nested/data").read_bytes() == (folder / "nested/data").read_bytes()
        assert received.read_bytes() == path.read_bytes()
        assert not urls(second)
        assert urls(host) == [path]
    finally:
        writer.terminate()
        writer.wait()

    first.send("send", id=host.id, paths=[str(received)], paste=True)
    wait(lambda: "Ready to paste" in host.read()["transfer"])
    assert urls(host)[0].read_bytes() == path.read_bytes()
    large = host.home / "cancelled"
    with large.open("wb") as stream:
        stream.truncate(32 * 1024 * 1024)
    previous = urls(first)
    host.send("send", id=first.id, paths=[str(large)], paste=True)
    wait(lambda: first.read()["job"].get("name") == large.name)
    host.send("cancel")
    wait(lambda: not first.read()["job"])
    assert urls(first) == previous
    assert not list((first.home / "in").glob(".tuxync-copy-*"))
    first.send("device", id=host.id, values=dict(clipboard=False))
    wait(lambda: not host.read()["peers"][first.id]["filePaste"])
    host.send("send", id=first.id, paths=[str(path)], paste=True)
    wait(lambda: "Enable clipboard and file sharing" in host.read()["transfer"])
    assert len(list((first.home / "in").glob("Copy-*"))) == 1
    print("Explicit file clipboard, isolated batches, reverse transfer and revocation")


def exercise(host, *clients):
    host.send("scan")
    wait(lambda: len(host.read()["found"]) == 3)
    print("Discovered all three subsystems")
    for node in clients:
        host.send("add", address="127.0.0.1", port=node.port)
        wait(lambda: node.id in host.read()["pending"])
        host.send("approve", id=node.id)
        assert not host.read()["peers"].get(node.id)
        node.send("approve", id=host.id)
        wait(lambda: host.read()["peers"].get(node.id, {}).get("ready"))
    clients = sorted(clients, key=lambda n: n.id)
    first, second, third = clients
    for source, target in ((host, first), (first, host)):
        device = source.read()["peers"][target.id]
        assert not any(device.get(key) for key in ("files", "clipboard", "autoCopy", "dataConnected"))
        assert device["hostname"] == socket.gethostname()
        assert device["ip"] == "127.0.0.1"
    host.send("device", id=first.id, values=dict(name="Office"))
    wait(lambda: host.read()["peers"][first.id]["name"] == "Office")
    assert host.read()["peers"][first.id]["hostname"] == socket.gethostname()
    print("Three authenticated clients")
    host.fake(X.MotionNotify, x=799, y=250)
    wait(lambda: first.root.query_pointer().root_x == 0 and host.root.query_pointer().root_x == 399)
    host.fake(X.KeyPress, 38)
    wait(lambda: first.pressed(38))
    assert not second.pressed(38) and not third.pressed(38)
    host.fake(X.KeyRelease, 38)
    wait(lambda: not first.pressed(38))
    for event in ("key", "pointer"):
        samples = []
        for i in range(40):
            start = time.perf_counter_ns()
            if event == "key":
                host.fake(X.KeyPress if i % 2 == 0 else X.KeyRelease, 38)
                while first.pressed(38) != (i % 2 == 0):
                    assert time.perf_counter_ns() - start < 1_000_000_000
            else:
                host.fake(X.MotionNotify, x=400, y=299)
                while first.root.query_pointer().root_x != i + 1:
                    assert time.perf_counter_ns() - start < 1_000_000_000
            samples.append((time.perf_counter_ns() - start) / 1000)
        print(event, "median us", statistics.median(samples), "p95 us", sorted(samples)[37])
    for _ in range(25):
        xtest.fake_input(host.x, X.MotionNotify, 1, x=1, y=0)
    host.x.sync()
    wait(lambda: first.root.query_pointer().root_x == 65)
    assert first.root.query_pointer().root_y == 250
    print("Batched relative motion preserved the entry height and distance")
    host.fake(X.KeyPress, 50)
    wait(lambda: first.pressed(50))
    for i in range(3):
        host.fake(X.MotionNotify, x=700, y=299)
        time.sleep(.04)
    wait(lambda: second.root.query_pointer().root_x == 0)
    wait(lambda: not first.pressed(50))
    wait(lambda: second.pressed(50))
    third.send("stop")
    third.proc.wait(timeout=3)
    wait(lambda: not host.read()["peers"][third.id].get("online"))
    assert second.pressed(50)
    third.start()
    wait(lambda: host.read()["peers"][third.id].get("ready"))
    host.fake(X.KeyPress, 38)
    wait(lambda: second.pressed(38))
    assert second.pressed(50) and not third.pressed(38)
    host.fake(X.KeyRelease, 38)
    wait(lambda: not second.pressed(38))
    print("Kept keyboard focus across an unrelated peer restart")
    host.fake(X.KeyPress, 96)  # F12 on the default Xvfb keymap
    wait(lambda: not second.pressed(50))
    host.fake(X.KeyRelease, 96)
    host.fake(X.KeyRelease, 50)
    assert host.root.query_pointer().root_x == 399
    print("Exclusive input and release")
    for a,b in [(host, first),(first, host)]:
        a.send("device", id=b.id, values=dict(files=True, clipboard=True))
        a.send("prefs", values=dict(files=True, clipboard=True))
    wait(lambda: host.read()["peers"][first.id]["latency"] >= 0)
    time.sleep(3.2)
    helper = Path(os.environ.get("TUXYNC_TEST_CLIPBOARD",
                                 Path(sys.argv[1]).with_name("test-clipboard"))).resolve()
    writer = subprocess.Popen([helper, "clipboard-test"], env=host.env)
    try:
        def read_clipboard(n):
            return subprocess.check_output([helper], env=n.env)
        wait(lambda: read_clipboard(first) == b"clipboard-test")
        assert read_clipboard(second) == b""
    finally:
        writer.terminate()
        writer.wait()
    print("Clipboard isolation")
    path = host.home / "payload"
    path.write_bytes(os.urandom(131073))
    host.send("send", id=first.id, paths=[str(path)])
    received = first.home / "in" / "payload"
    wait(received.exists)
    assert path.read_bytes() == received.read_bytes()
    original = path.read_bytes()
    path.write_bytes(b"changed")
    host.send("send", id=first.id, paths=[str(path)])
    wait(lambda: "declined" in host.read()["transfer"])
    assert received.read_bytes() == original
    folder = host.home / "batch"
    folder.mkdir()
    (folder / "nested").mkdir()
    (folder / "nested" / "data").write_bytes(original)
    (folder / "empty").touch()
    (folder / "nested/Empty folder").mkdir()
    (folder / ".hidden").mkdir()
    (folder / ".hidden/inside").write_bytes(original)
    (folder / ".private").write_bytes(b"excluded")
    (folder / "link").symlink_to(path)
    host.send("send", id=first.id, paths=[str(folder)])
    copy = first.home / "in" / "batch"
    wait(lambda: (copy / "empty").exists() and (copy / "nested" / "data").exists())
    assert (copy / "nested" / "data").read_bytes() == original
    assert not (copy / ".private").exists() and not (copy / "link").exists()
    assert (copy / "nested/Empty folder").is_dir() and not (copy / ".hidden").exists()
    host.send("send", id=first.id, paths=[str(folder)], includeHidden=True)
    wait(lambda: "declined" in host.read()["transfer"])
    assert not (copy / ".private").exists()
    private = host.home / "Project"
    (private / ".config").mkdir(parents=True)
    (private / ".config/settings").write_bytes(original)
    (private / ".link").symlink_to(path)
    empty = host.home / "Empty"
    empty.mkdir()
    host.send("send", id=first.id, paths=[str(private), str(empty)], includeHidden=True)
    wait(lambda: (copy.parent / "Empty").is_dir())
    assert (copy.parent / "Project/.config/settings").read_bytes() == original
    assert not (copy.parent / "Project/.link").is_symlink()
    interrupted = host.home / "Interrupted"
    interrupted.mkdir()
    with (interrupted / "partial").open("wb") as stream:
        stream.truncate(64 * 1024 * 1024)
    host.send("send", id=first.id, paths=[str(interrupted)])
    wait(lambda: first.read()["job"].get("name") == "partial")
    assert not (copy.parent / "Interrupted").exists()
    host.send("cancel")
    wait(lambda: not first.read()["job"] and not list(copy.parent.glob(".tuxync-copy-*")))
    assert not (copy.parent / "Interrupted").exists()
    print("Atomic folders, cancellation, hidden opt-in, empty directories and no overwrite")
    file_clipboard(host, first, second, helper, folder, path)
    def usage():
        proc = Path("/proc") / str(host.proc.pid)
        ticks = sum(map(int, (proc / "stat").read_text().split()[13:15]))
        rss = int((proc / "statm").read_text().split()[1]) * os.sysconf("SC_PAGE_SIZE")
        return ticks, rss
    before, rss = usage()
    stats = host.read()
    time.sleep(2)
    after = host.read()
    print("Application bytes in 2s", after["tx"] - stats["tx"], after["rx"] - stats["rx"])
    print("Host RSS MiB", rss / 1048576, "idle CPU seconds over 2s",
          (usage()[0] - before)/os.sysconf("SC_CLK_TCK"))
    host.fake(X.MotionNotify, x=799, y=250)
    wait(lambda: first.root.query_pointer().root_x == 0 and host.root.query_pointer().root_x == 399)
    host.fake(X.KeyPress, 38)
    wait(lambda: first.pressed(38))
    first.send("stop")
    first.proc.wait(timeout=3)
    wait(lambda: not host.read()["peers"][first.id].get("online"))
    wait(lambda: host.root.query_pointer().root_x == 399)
    host.fake(X.KeyRelease, 38)
    first.start()
    wait(lambda: host.read()["peers"][first.id].get("ready"))
    first.send("remove", id=host.id)
    wait(lambda: not host.read()["peers"][first.id].get("online"))
    print("Recovered and revoked")
    check_ports(host, first)


def check_speed(host, peer):
    host.send("add", address="127.0.0.1", port=peer.port)
    wait(lambda: peer.id in host.read()["pending"])
    host.send("approve", id=peer.id)
    peer.send("approve", id=host.id)
    wait(lambda: host.read()["peers"].get(peer.id, {}).get("ready"))
    # Simulate the exclusive grabs held by an open desktop menu.
    assert host.root.grab_keyboard(False, X.GrabModeAsync, X.GrabModeAsync,
                                   X.CurrentTime) == X.GrabSuccess
    host.fake(X.MotionNotify, x=1919, y=300)
    time.sleep(.15)
    assert peer.root.query_pointer().root_x != 0
    host.fake(X.MotionNotify, x=1600, y=300)
    host.x.ungrab_keyboard(X.CurrentTime)
    host.x.sync()
    time.sleep(.15)
    assert host.root.query_pointer().root_x == 1600
    assert host.root.grab_pointer(False, X.PointerMotionMask, X.GrabModeAsync,
                                  X.GrabModeAsync, X.NONE, X.NONE,
                                  X.CurrentTime) == X.GrabSuccess
    host.fake(X.MotionNotify, x=1919, y=325)
    time.sleep(.15)
    assert peer.root.query_pointer().root_x != 0
    host.x.ungrab_pointer(X.CurrentTime)
    host.x.sync()
    wait(lambda: peer.root.query_pointer().root_x == 0)
    assert peer.root.query_pointer().root_y == 325
    host.fake(X.MotionNotify, x=1109, y=539)
    wait(lambda: peer.root.query_pointer().root_x == 320)
    assert peer.root.query_pointer().root_y == 325
    host.fake(X.MotionNotify, x=799, y=539)
    wait(lambda: host.root.query_pointer().root_x == 1919)
    assert host.root.query_pointer().root_y == 325
    print("Matched 1920x1080 to 4096x2304 travel and preserved crossing height")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as temp:
        nodes = []
        try:
            for index, resolution in enumerate(("1920x1080", "4096x2304")):
                nodes.append(Node(Path(temp), index, resolution))
            check_speed(*nodes)
        finally:
            for node in nodes:
                node.close()

    with tempfile.TemporaryDirectory() as temp:
        nodes = []
        try:
            for index in range(4):
                nodes.append(Node(Path(temp), index))
            exercise(*nodes)
        except Exception:
            for n in nodes:
                if n.proc.poll() is None:
                    print(n.read())
            raise
        finally:
            for node in nodes:
                node.close()
