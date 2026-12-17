"""Private portal simulator, libeis input stream and XTest receiver on Xvfb."""
from pathlib import Path
import select
import socket
import subprocess
import sys
import tempfile
import time

import dbus.service
from dbus.mainloop.glib import DBusGMainLoop
from gi.repository import GLib
from Xlib import X
from session import Node, wait

ROOT = "/org/freedesktop/portal/desktop"
IFACE = "org.freedesktop.portal.InputCapture"


class Request(dbus.service.Object):
    @dbus.service.signal("org.freedesktop.portal.Request", signature="ua{sv}")
    def Response(self, code, result):
        pass


class BasePortal(dbus.service.Object):
    def __init__(self, address, stream):
        self.bus = dbus.bus.BusConnection(address)
        self.name = dbus.service.BusName("org.freedesktop.portal.Desktop", self.bus)
        super().__init__(self.bus, ROOT)
        self.stream = stream
        self.releases = []
        self.enabled = False
        self.deny = True

    def request(self, options, result, code=0):
        path = ROOT + "/request/" + self.sender + "/" + options["handle_token"]
        request = Request(self.bus, path)
        GLib.idle_add(request.Response, code, result)
        return path


class Portal(BasePortal):
    @dbus.service.method(IFACE, "sa{sv}", "o", sender_keyword="sender")
    def CreateSession(self, parent, options, sender=None):
        self.sender = sender[1:].replace(".", "_")
        self.session = dbus.ObjectPath(ROOT + "/session/" + self.sender + "/" +
                                       options["session_handle_token"])
        assert options["capabilities"] == 3
        return self.request(options, dict(session_handle=self.session, capabilities=dbus.UInt32(3)),
                            int(self.deny))

    @dbus.service.method(IFACE, "oa{sv}", "o")
    def GetZones(self, handle, options):
        assert handle == self.session
        return self.request(options, dict(zone_set=dbus.UInt32(7),
                                         zones=dbus.Array([(800, 600, 0, 0)], signature="(uuii)")))

    @dbus.service.method(IFACE, "oa{sv}aa{sv}u", "o")
    def SetPointerBarriers(self, handle, options, barriers, zone_set):
        assert zone_set == 7 and len(barriers) == 1
        assert tuple(barriers[0]["position"]) == (800, 10, 800, 589)
        return self.request(options, dict(failed_barriers=dbus.Array([], signature="u")))

    @dbus.service.method(IFACE, "oa{sv}", "h")
    def ConnectToEIS(self, handle, options):
        with socket.socket(socket.AF_UNIX) as sock:
            sock.connect(str(self.stream))
            return dbus.types.UnixFd(sock.fileno())

    @dbus.service.method(IFACE, "oa{sv}", "")
    def Enable(self, handle, options):
        self.enabled = True

    @dbus.service.method(IFACE, "oa{sv}", "")
    def Release(self, handle, options):
        self.releases.append(options)

    @dbus.service.signal(IFACE, signature="oa{sv}")
    def Activated(self, handle, options):
        pass

    @dbus.service.signal(IFACE, signature="oa{sv}")
    def Disabled(self, handle, options):
        pass


def exercise(host, peer, portal, helper):
    def pump(check):
        context = GLib.MainContext.default()
        while context.pending():
            context.iteration(False)
        return check()

    def until(check):
        try:
            wait(lambda: pump(check))
        except RuntimeError:
            print(host.read()["backend"], helper.poll())
            raise

    def command(data):
        helper.stdin.write(data)
        helper.stdin.flush()

    def activate(number):
        portal.Activated(portal.session, dict(activation_id=dbus.UInt32(number),
                         barrier_id=dbus.UInt32(1), cursor_position=dbus.Struct((810., 245.))))
        until(lambda: peer.root.query_pointer().root_x == 0)
        command(str(number).encode())

    host.send("prefs", values=dict(margin=10))
    host.send("add", address="127.0.0.1", port=peer.port)
    wait(lambda: peer.id in host.read()["pending"])
    host.send("approve", id=peer.id)
    peer.send("approve", id=host.id)
    until(lambda: host.read()["peers"].get(peer.id, {}).get("eligible"))
    host.send("capture")
    until(lambda: "declined" in host.read()["backend"])
    assert not host.read()["peers"][peer.id]["ready"]
    portal.deny = False
    host.send("capture")
    until(lambda: portal.enabled and host.read()["peers"][peer.id]["ready"])
    assert select.select([helper.stdout], [], [], 3)[0]
    assert helper.stdout.readline() == b"ready\n"
    activate(1)
    assert peer.root.query_pointer().root_y == 245
    command(b"mk")
    until(lambda: peer.pressed(37) and peer.root.query_pointer().root_x == 60)
    command(b"r")
    until(lambda: portal.releases and not peer.pressed(37))
    assert tuple(portal.releases[0]["cursor_position"]) == (799.5, 255.5)
    command(b"s")
    peer.root.warp_pointer(200, 200)
    peer.x.sync()
    activate(2)
    command(b"bk")
    until(lambda: peer.pressed(37) and peer.root.query_pointer().mask & X.Button1Mask)
    command(b"f")
    until(lambda: len(portal.releases) == 2 and not peer.pressed(37))
    assert not peer.root.query_pointer().mask & X.Button1Mask
    command(b"s")
    peer.root.warp_pointer(200, 200)
    peer.x.sync()
    command(b"3k")
    time.sleep(0.1)
    assert not peer.pressed(37)
    portal.Activated(portal.session, dict(activation_id=dbus.UInt32(3),
                     barrier_id=dbus.UInt32(1), cursor_position=dbus.Struct((810., 245.))))
    until(lambda: peer.pressed(37))
    portal.Disabled(portal.session, {})
    until(lambda: not peer.pressed(37) and not host.read()["capturing"])
    print("Portal denial, edge return, F12 and capture revocation passed")


if __name__ == "__main__":
    DBusGMainLoop(set_as_default=True)
    with tempfile.TemporaryDirectory() as tmp:
        base = Path(tmp)
        bus = subprocess.Popen(["dbus-daemon", "--session", "--nofork", "--print-address"],
                               stdout=subprocess.PIPE, text=True)
        address = bus.stdout.readline().strip()
        helper = subprocess.Popen([sys.argv[2], str(base / "stream")], stdin=subprocess.PIPE,
                                  stdout=subprocess.PIPE)
        nodes = []
        processes = [helper, bus]
        try:
            portal = Portal(address, base / "stream")
            nodes.append(Node(base, 0))
            nodes.append(Node(base, 1))
            host, peer = nodes
            host.send("stop")
            host.proc.wait()
            host.env.update(GIO_USE_VFS="local", XDG_SESSION_TYPE="wayland", DBUS_SESSION_BUS_ADDRESS=address)
            if len(sys.argv) > 3:
                processes.append(subprocess.Popen([sys.argv[3]], env=dict(host.env, QT_QPA_PLATFORM="offscreen")))
                wait((host.home / "wayland-test").exists)
                host.env.pop("DISPLAY")
                host.env.update(QT_QPA_PLATFORM="wayland", WAYLAND_DISPLAY="wayland-test")
            host.start()
            exercise(host, peer, portal, helper)
        finally:
            for node in nodes:
                node.close()
            for proc in processes:
                proc.terminate()
                proc.wait()
