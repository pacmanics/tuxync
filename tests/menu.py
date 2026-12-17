"""Test the Cinnamon extension with a simulated menu on a private session bus."""
from contextlib import contextmanager
from pathlib import Path
import subprocess
import tempfile

from Xlib import X

from session import Node, wait


def exercise(host, peer, bus, temp):
    host.send("stop")
    host.proc.wait(timeout=3)
    host.env.update(XDG_CURRENT_DESKTOP="X-Cinnamon", DBUS_SESSION_BUS_ADDRESS=bus)
    host.start()
    host.send("add", address="127.0.0.1", port=peer.port)
    wait(lambda: peer.id in host.read()["pending"])
    host.send("approve", id=peer.id)
    peer.send("approve", id=host.id)
    wait(lambda: host.read()["peers"].get(peer.id, {}).get("ready"))

    extension = Path(__file__).resolve().parents[1] / "packaging/cinnamon/menu@tuxync/extension.js"
    script = extension.read_text().replace("imports.ui.appletManager", """{
        getRunningInstancesForUuid(uuid) {
            if (uuid !== 'menu@cinnamon.org') throw Error('Wrong menu');
            return [{menu: {isOpen: true, close() { GLib.file_set_contents('closed', '1'); }}}];
        }
    }""")
    script += """
const GLib = imports.gi.GLib;
enable();
Gio.bus_own_name_on_connection(Gio.DBus.session, 'org.Cinnamon', Gio.BusNameOwnerFlags.NONE,
    () => GLib.file_set_contents('ready', '1'), () => { throw Error('Private bus required'); });
new GLib.MainLoop(null, false).run();
"""
    with subprocess.Popen(["cjs", "-c", script], cwd=temp, env=host.env) as menu:
        try:
            wait((temp / "ready").exists)
            assert host.root.grab_keyboard(False, X.GrabModeAsync, X.GrabModeAsync,
                                           X.CurrentTime) == X.GrabSuccess
            assert host.root.grab_pointer(False, X.PointerMotionMask, X.GrabModeAsync,
                                          X.GrabModeAsync, X.NONE, X.NONE,
                                          X.CurrentTime) == X.GrabSuccess
            host.fake(X.MotionNotify, x=799, y=252)
            wait((temp / "closed").exists)
            assert peer.root.query_pointer().root_x != 0
            host.x.ungrab_keyboard(X.CurrentTime)
            host.x.ungrab_pointer(X.CurrentTime)
            host.x.sync()
            wait(lambda: peer.root.query_pointer().root_x == 0)
            assert peer.root.query_pointer().root_y == 252
            print("Cinnamon menu close request and exclusive handoff passed")
        finally:
            menu.terminate()


@contextmanager
def private_bus(temp):
    config = temp / "bus.conf"
    config.write_text("""<busconfig>
        <type>session</type><listen>unix:tmpdir=/tmp</listen>
        <policy context="default">
            <allow send_destination="*"/><allow receive_sender="*"/><allow own="*"/>
        </policy>
    </busconfig>""")
    with subprocess.Popen(["dbus-daemon", "--config-file", str(config), "--nofork",
                           "--print-address"], stdout=subprocess.PIPE, text=True) as daemon:
        try:
            address = daemon.stdout.readline().strip()
            if not address:
                raise RuntimeError("Private session bus failed to start")
            yield address
        finally:
            daemon.terminate()


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as directory, private_bus(Path(directory)) as bus:
        nodes = []
        try:
            for index in range(2):
                nodes.append(Node(Path(directory), index))
            exercise(*nodes, bus, Path(directory))
        finally:
            for node in nodes:
                node.close()
