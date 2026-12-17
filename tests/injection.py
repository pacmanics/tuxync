"""Route X11 and portal input into an isolated RemoteDesktop EIS receiver."""
from pathlib import Path
import os
import subprocess
import sys
import tempfile
import time

import dbus.service
from dbus.mainloop.glib import DBusGMainLoop
from gi.repository import GLib
from Xlib import X
from capture import BasePortal, Portal, ROOT
from session import Node, wait

REMOTE = "org.freedesktop.portal.RemoteDesktop"


class Remote(BasePortal):
    @dbus.service.method(REMOTE, "a{sv}", "o", sender_keyword="sender")
    def CreateSession(self, options, sender=None):
        self.sender = sender[1:].replace(".", "_")
        self.session = ROOT + "/session/" + self.sender + "/" + options["session_handle_token"]
        return self.request(options, dict(session_handle=str(self.session)))

    @dbus.service.method(REMOTE, "oa{sv}", "o")
    def SelectDevices(self, handle, options):
        assert handle == self.session and options["types"] == 3
        return self.request(options, {})

    @dbus.service.method(REMOTE, "osa{sv}", "o")
    def Start(self, handle, parent, options):
        assert handle == self.session
        return self.request(options, dict(devices=dbus.UInt32(1 if self.deny else 3)))

    @dbus.service.method(REMOTE, "oa{sv}", "h")
    def ConnectToEIS(self, handle, options):
        assert handle == self.session
        return Portal.ConnectToEIS(self, handle, options)


def exercise(host, peer, remote, sink, portal, source):
    events = bytearray()
    os.set_blocking(sink.stdout.fileno(), False)

    def poll(check):
        context = GLib.MainContext.default()
        while context.pending():
            context.iteration(False)
        events.extend(sink.stdout.read() or b"")
        return check()

    def until(check):
        try:
            wait(lambda: poll(check))
        except RuntimeError:
            print(host.read()["backend"], peer.read()["backend"], events)
            raise

    peer.send("capture")
    until(lambda: "Connect an allowed" in peer.read()["backend"])
    host.send("prefs", values=dict(margin=10))
    host.send("add", address="127.0.0.1", port=peer.port)
    wait(lambda: peer.id in host.read()["pending"])
    host.send("approve", id=peer.id)
    peer.send("approve", id=host.id)
    until(lambda: peer.read()["peers"].get(host.id, {}).get("online"))
    for node, other in [(host, peer), (peer, host)]:
        node.send("device", id=other.id, values=dict(files=True))
        node.send("prefs", values=dict(files=True))
    until(lambda: host.read()["peers"][peer.id].get("dataConnected"))
    peer.send("capture")
    until(lambda: "access required" in peer.read()["backend"])
    assert host.read()["peers"][peer.id].get("ready") is False
    remote.deny = False
    peer.send("capture")
    until(lambda: host.read()["peers"][peer.id].get("eligible"))
    if portal:
        portal.deny = False
        host.send("capture")
        until(lambda: host.read()["peers"][peer.id]["ready"])
        assert source.stdout.readline() == b"ready\n"
        portal.Activated(portal.session, dict(activation_id=dbus.UInt32(1),
                         barrier_id=dbus.UInt32(1), cursor_position=dbus.Struct((810., 245.))))
    else:
        host.fake(X.MotionNotify, x=799, y=245)
    until(lambda: b"move 0 245" in events)
    if portal:
        source.stdin.write(b"1mkb")
        source.stdin.flush()
    else:
        host.fake(X.KeyPress, 37)
        host.fake(X.ButtonPress, 1)
        host.fake(X.ButtonPress, 4)
        host.fake(X.ButtonRelease, 4)
        until(lambda: b"wheel 0 -120" in events)
    until(lambda: b"key 29 1" in events and b"button 272 1" in events)
    if portal:
        assert b"move 60 255" in events
        source.stdin.write(b"f")
        source.stdin.flush()
    else:
        host.fake(X.KeyPress, 96)
    until(lambda: b"key 29 0" in events and b"button 272 0" in events)
    if not portal:
        host.fake(X.KeyRelease, 96)
        host.fake(X.KeyRelease, 37)
        host.fake(X.ButtonRelease, 1)
        host.fake(X.MotionNotify, x=799, y=250)
        until(lambda: b"move 0 250" in events)
        host.fake(X.KeyPress, 38)
        until(lambda: b"key 30 1" in events)
    peer.send("device", id=host.id, values=dict(input=False))
    until(lambda: not peer.read()["capturing"] and host.read()["peers"][peer.id].get("ready") is False)
    if not portal:
        until(lambda: b"key 30 0" in events)
    time.sleep(0.15)
    assert host.read()["peers"][peer.id].get("online")
    assert host.read()["peers"][peer.id].get("dataConnected")
    sample = host.home / "sample"
    sample.write_bytes(b"transfer after input revocation")
    host.send("send", id=peer.id, paths=[str(sample)])
    received = peer.home / "in" / sample.name
    until(received.exists)
    assert received.read_bytes() == sample.read_bytes()
    print("RemoteDesktop consent, input, F12 and device revocation passed")


if __name__ == "__main__":
    DBusGMainLoop(set_as_default=True)
    with tempfile.TemporaryDirectory() as tmp:
        base = Path(tmp)
        processes, nodes, portals = [], [], []
        try:
            for index in range(2):
                node = Node(base, index)
                nodes.append(node)
                if not index and "--both" not in sys.argv:
                    portals.append((None, None))
                    continue
                node.send("stop")
                node.proc.wait()
                bus = subprocess.Popen(["dbus-daemon", "--session", "--nofork", "--print-address"],
                                       stdout=subprocess.PIPE, text=True)
                processes.append(bus)
                address = bus.stdout.readline().strip()
                stream = node.home / "stream"
                args = [sys.argv[2], str(stream)] + (["--sink"] if index else [])
                helper = subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE)
                processes.append(helper)
                portals.append(((Remote if index else Portal)(address, stream), helper))
                node.env.update(GIO_USE_VFS="local", XDG_SESSION_TYPE="wayland",
                                DBUS_SESSION_BUS_ADDRESS=address)
                if len(sys.argv) > 3:
                    processes.append(subprocess.Popen([sys.argv[3]], env=dict(node.env, QT_QPA_PLATFORM="offscreen")))
                    wait((node.home / "wayland-test").exists)
                    node.env.pop("DISPLAY")
                    node.env.update(QT_QPA_PLATFORM="wayland", WAYLAND_DISPLAY="wayland-test")
                node.start()
            exercise(*nodes, *portals[1], *portals[0])
        finally:
            for node in nodes:
                node.close()
            for proc in processes:
                proc.terminate()
                proc.wait()
