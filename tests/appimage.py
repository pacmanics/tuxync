"""Exercise first launch and the independent service on a private Xvfb display."""
import json
import os
from pathlib import Path
import socket
import subprocess
import sys
import tempfile

from Xlib import X, XK, display, protocol
from Xlib.ext import xtest

from session import wait


def status(path, stop=False):
    with socket.socket(socket.AF_UNIX) as control:
        control.settimeout(3)
        control.connect(str(path))
        data = json.loads(control.makefile("rb").readline())
        if stop:
            control.sendall(b'{"op":"stop"}\n')
        return data


def exercise(home):
    env = dict(os.environ, HOME=str(home), XDG_CONFIG_HOME=str(home),
               XDG_RUNTIME_DIR=str(home), QT_QPA_PLATFORM="xcb",
               XDG_SESSION_TYPE="x11", TUXYNC_LOOPBACK="1",
               DBUS_SESSION_BUS_ADDRESS="disabled:")
    for key in ("SESSION_MANAGER", "WAYLAND_DISPLAY"):
        env.pop(key, None)
    path = home / "tuxync.sock"
    desktop = display.Display()

    def find(title):
        for window in desktop.screen().root.query_tree().children:
            if window.get_wm_name() == title and window.get_attributes().map_state == X.IsViewable:
                return window

    try:
        for index in range(2):
            if index:
                # The application must keep its dark palette regardless of stored theme values.
                theme = home / "Tuxync" / "Appearance.conf"
                theme.parent.mkdir(exist_ok=True)
                theme.write_text("[General]\ndark=false\n")
            process = subprocess.Popen([sys.argv[1]], env=env)
            try:
                window = wait(lambda: find("Tuxync"))
                wait(path.exists)
                if not index:
                    dialog = wait(lambda: find("Set up Tuxync"))
                    subprocess.run(["xdotool", "windowfocus", str(dialog.id), "key", "Return"],
                                   env=env, check=True)
                    wait(lambda: status(path).get("client") is False)
                    settings = status(path)
                    identity = settings["id"]
                    assert all(settings[key] for key in ("input", "files", "clipboard"))
                    assert not settings["peers"]
                    with socket.socket(socket.AF_UNIX) as control:
                        control.connect(str(path))
                        control.sendall(b'{"op":"prefs","values":{"files":false,"clipboard":false}}\n')
                        control.shutdown(socket.SHUT_WR)
                        while control.recv(65536):
                            pass
                if index:
                    status(path, stop=True)
                    wait(lambda: not path.exists())
                duplicate = subprocess.run([sys.argv[1]], env=env, timeout=5)
                assert duplicate.returncode == 0
                wait(path.exists)
                saved = status(path)
                assert saved["id"] == identity and saved["input"]
                assert not saved["files"] and not saved["clipboard"]
                assert find("Tuxync").id == window.id
                # Sample the window margin on the private 24-bit Xvfb display.
                def background():
                    return window.get_image(5, 5, 1, 1, X.ZPixmap, 0xffffff).data[:3]

                wait(lambda: background() == bytes.fromhex("261e19"))
                # Exercise the physical F1 key without xdotool adding layout modifiers.
                window.set_input_focus(X.RevertToParent, X.CurrentTime)
                desktop.sync()
                f1 = desktop.keysym_to_keycode(XK.XK_F1)
                assert f1
                xtest.fake_input(desktop, X.KeyPress, f1)
                xtest.fake_input(desktop, X.KeyRelease, f1)
                desktop.sync()
                guide = wait(lambda: find("Tuxync Help"))
                subprocess.run(["xdotool", "windowfocus", str(guide.id), "key", "Escape"],
                               env=env, check=True)
                wait(lambda: not find("Tuxync Help"))
                subprocess.run(["xdotool", "windowfocus", str(window.id), "key", "alt+a"],
                               env=env, check=True)
                about = wait(lambda: find("About Tuxync"))
                subprocess.run(["xdotool", "windowfocus", str(about.id), "key", "alt+l"],
                               env=env, check=True)
                license_window = wait(lambda: find("Tuxync License"))
                subprocess.run(["xdotool", "windowfocus", str(license_window.id), "key", "Escape"],
                               env=env, check=True)
                wait(lambda: not find("Tuxync License"))
                subprocess.run(["xdotool", "windowfocus", str(about.id), "key", "Escape"],
                               env=env, check=True)
                wait(lambda: not find("About Tuxync"))
                window.send_event(protocol.event.ClientMessage(
                    window=window, client_type=desktop.intern_atom("WM_PROTOCOLS"),
                    data=(32, [desktop.intern_atom("WM_DELETE_WINDOW"), X.CurrentTime, 0, 0, 0])))
                desktop.sync()
                assert process.wait(timeout=5) == 0
                assert status(path)["id"] == identity
            finally:
                if process.poll() is None:
                    process.terminate()
                    process.wait()
    finally:
        if path.exists():
            status(path, stop=True)
            wait(lambda: not path.exists())
        desktop.close()


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as directory:
        exercise(Path(directory))
