"""Copy a mixed selection between two independent X11 file manager sessions."""
from contextlib import ExitStack
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time
from urllib.parse import unquote, urlsplit

from Xlib import X

from menu import private_bus
from session import Node, wait


manager = os.environ.get("TUXYNC_TEST_MANAGER", "nemo")
desktop = manager == "nemo-desktop"


def show_desktop(stack, node):
    for key in ("DESKTOP_SESSION", "XDG_SESSION_DESKTOP", "GDMSESSION", "CINNAMON_VERSION"):
        node.env.pop(key, None)
    (node.home / "user-dirs.dirs").write_text('XDG_DESKTOP_DIR="$HOME/Desktop"\n')
    launch(stack, node, [manager])
    focus(node, "^Desktop$")
    time.sleep(.6)


def open_folder(stack, node, path):
    options = {"nemo": ["--no-desktop"], "caja": ["--no-desktop"],
               "nautilus": ["--new-window"]}
    launch(stack, node, [manager, *options.get(manager, []), str(path)])


def command(node, *args):
    return subprocess.run(["xdotool", *args], env=node.env,
                          stdout=subprocess.DEVNULL).returncode


def focus(node, title):
    if desktop and title.endswith("Folder"):
        title = "^Desktop$"
    wait(lambda: not command(node, "search", "--onlyvisible", "--name", title, "windowfocus"))
    time.sleep(.25)
    if (manager in ("nautilus", "thunar", "pcmanfm") and "--automatic" in sys.argv
            and title.endswith("Folder")):
        # Focus the file pane after the directory view has opened.
        assert not command(node, "mousemove", "440", "330", "click", "1")
        time.sleep(.25)


def key(node, sequence):
    assert not command(node, "key", sequence)
    time.sleep(.25)


def launch(stack, node, args):
    process = subprocess.Popen(args, env=node.env)
    stack.callback(process.wait, 3)
    stack.callback(process.terminate)


def return_folder(stack, host, source):
    if desktop:
        for item in source.iterdir():
            item.rename(host.home / item.name)
        result = source
    else:
        result = host.home / "ReturnFolder"
        result.mkdir()
        open_folder(stack, host, result)
    focus(host, "ReturnFolder")
    return result


def check_thunar_selection(node, folder):
    # The filesystem can be up to date before Thunar finishes updating its selection.
    window = node.root.create_window(0, 0, 1, 1, 0, X.CopyFromParent)
    try:
        mime = node.x.intern_atom("text/uri-list")
        window.convert_selection(node.x.intern_atom("CLIPBOARD"), mime, mime, X.CurrentTime)
        data = wait(lambda: window.get_full_property(mime, X.AnyPropertyType))
        paths = {Path(unquote(urlsplit(line).path)) for line in data.value.decode().splitlines()
                 if line and not line.startswith("#")}
        assert paths == {folder / "Café.txt", folder / "Some files"}, "Incomplete Thunar selection"
    finally:
        window.destroy()


def auto_copy(stack, host, peer, source, dest):
    # A one-sided opt-in must never send a file.
    host.send("device", id=peer.id, values=dict(autoCopy=True))
    wait(lambda: peer.read()["peers"][host.id]["remoteAutoCopy"])
    focus(peer, "DestFolder")
    focus(host, "SourceFolder")
    key(host, "ctrl+a")
    key(host, "ctrl+c")
    host.fake(X.MotionNotify, x=1119, y=255)
    wait(lambda: peer.root.query_pointer().root_x == 0)
    time.sleep(.2)
    assert not list((peer.home / "in").glob("Copy-*"))
    host.fake(X.MotionNotify, x=480, y=384)
    wait(lambda: host.root.query_pointer().root_x == 1119)

    peer.send("device", id=host.id, values=dict(autoCopy=True))
    wait(lambda: host.read()["peers"][peer.id]["remoteAutoCopy"])
    host.fake(X.MotionNotify, x=560, y=255)
    key(host, "ctrl+c")
    if manager == "thunar":
        check_thunar_selection(host, source)
    assert not list((peer.home / "in").glob("Copy-*"))
    host.fake(X.MotionNotify, x=1119, y=255)
    wait(lambda: peer.read()["pasteSerial"] == 1)
    key(host, "ctrl+v")
    for name in ["Café.txt", "Some files/Nested"]:
        wait(lambda: (dest / name).exists() and
             (source / name).read_bytes() == (dest / name).read_bytes())

    key(host, "ctrl+a")
    key(host, "ctrl+c")
    key(host, "F12")
    wait(lambda: host.root.query_pointer().root_x == 559)
    time.sleep(.2)
    assert not list((host.home / "in").glob("Copy-*"))

    host.fake(X.MotionNotify, x=1119, y=255)
    wait(lambda: peer.root.query_pointer().root_x == 0)
    key(host, "ctrl+a")
    key(host, "ctrl+c")
    if manager == "thunar":
        check_thunar_selection(peer, dest)
    host.fake(X.MotionNotify, x=480, y=384)
    wait(lambda: host.read()["pasteSerial"] == 1)
    result = return_folder(stack, host, source)
    key(host, "ctrl+v")
    for name in ["Café.txt", "Some files/Nested"]:
        wait(lambda: (result / name).exists() and
             (dest / name).read_bytes() == (result / name).read_bytes())
    assert len(list((peer.home / "in").glob("Copy-*"))) == 1
    assert (dest / "Some files/Empty").is_dir() and (result / "Some files/Empty").is_dir()
    print(manager, "automatic copy in both directions, one-sided denial and emergency return passed")


def drag_files(stack, host, peer, source, dest):
    for a, b in [(host, peer), (peer, host)]:
        a.send("prefs", values=dict(clipboard=False))
        a.send("device", id=b.id, values=dict(autoCopy=True, clipboard=False))
    wait(lambda: all(a.read()["peers"][b.id]["directDrop"] for a, b in
                     [(host, peer), (peer, host)]))
    focus(peer, "DestFolder")
    focus(host, "SourceFolder")

    def move(x, y):
        host.fake(X.MotionNotify, x=x, y=y)
        time.sleep(.095)

    def click():
        host.fake(X.ButtonPress, 1)
        time.sleep(.12)
        host.fake(X.ButtonRelease, 1)

    folder = "--drag-folder" in sys.argv
    name = "Some files/Nested" if folder else "Café.txt"
    # Icon positions in the default Xvfb views, in folder, file, row order.
    positions = {"nemo-desktop": (105, 105, 64), "nautilus": (450, 282, 125), "thunar": (217, 300, 112),
                 "caja": (235, 395, 142), "pcmanfm": (205, 295, 98)}
    folder_x, file_x, row = positions.get(manager, (235, 360, 120))
    move(folder_x if folder else file_x, row)
    host.fake(X.ButtonPress, 1)
    for x in [370, 395, 415, 450, 505, 610, 720, 860, 975, 1030, 1100, 1119]:
        move(x, 140)
    time.sleep(.35)
    for _ in range(10):
        move(600, 400)
    host.fake(X.ButtonRelease, 1)
    wait(lambda: "Received and verified" in peer.read()["transfer"])
    time.sleep(.5)
    assert not list(dest.iterdir())
    move(615, 401)
    click()
    wait(lambda: (dest / name).exists() and (dest / name).read_bytes() == (source / name).read_bytes())
    if folder:
        wait(lambda: (dest / "Some files/Empty").is_dir())
    print("Forward drag passed", flush=True)

    result = return_folder(stack, host, source)
    focus(peer, "DestFolder")
    pos = peer.root.query_pointer()
    move(559 + min(folder_x, file_x) - pos.root_x, 384 + row - pos.root_y)
    host.fake(X.ButtonPress, 1)
    for dx in [15, 20, 30, 45, 50, 50, 50, 50, 50]:
        move(559 - dx, 392)
        if host.root.query_pointer().root_x == 1119:
            break
    wait(lambda: host.root.query_pointer().root_x == 1119)
    move(410, 300)
    host.fake(X.ButtonRelease, 1)
    wait(lambda: "Received and verified" in host.read()["transfer"])
    time.sleep(.5)
    assert not list(result.iterdir())
    move(465, 317)
    click()
    wait(lambda: (result / name).exists() and (result / name).read_bytes() == (dest / name).read_bytes())
    if folder:
        wait(lambda: (result / "Some files/Empty").is_dir())
    assert not host.read()["pasteSerial"] and not peer.read()["pasteSerial"]
    print("Reverse drag, clipboard isolation and byte verification passed")


def exercise(stack, host, peer):
    host.send("add", address="127.0.0.1", port=peer.port)
    wait(lambda: peer.id in host.read()["pending"])
    host.send("approve", id=peer.id)
    peer.send("approve", id=host.id)
    wait(lambda: host.read()["peers"].get(peer.id, {}).get("ready"))
    for source, target in [(host, peer), (peer, host)]:
        source.send("device", id=target.id, values=dict(files=True, clipboard=True))
        source.send("prefs", values=dict(files=True, clipboard=True))
        source.env.update(DBUS_SESSION_BUS_ADDRESS=stack.enter_context(private_bus(source.home)),
                          GSETTINGS_BACKEND="memory", GIO_USE_VFS="local",
                          XDG_DATA_HOME=str(source.home / "data"),
                          XDG_CACHE_HOME=str(source.home / "cache"),
                          QT_QPA_PLATFORMTHEME="generic", GDK_BACKEND="x11", GSK_RENDERER="cairo",
                          GTK_A11Y="none", NO_AT_BRIDGE="1", LC_ALL="C.UTF-8")
        source.env.pop("SESSION_MANAGER", None)

    source = host.home / ("Desktop" if desktop else "SourceFolder")
    dest = peer.home / ("Desktop" if desktop else "DestFolder")
    source.mkdir()
    dest.mkdir()
    (source / "Some files").mkdir()
    (source / "Some files/Empty").mkdir()
    (source / "Some files/Nested").write_bytes(os.urandom(310000))
    (source / "Café.txt").write_text("Tuxync")
    if desktop:
        if "--drag" in sys.argv:
            (source / "Some files").rename(host.home / "unused")
        elif "--drag-folder" in sys.argv:
            (source / "Café.txt").rename(host.home / "unused")
        show_desktop(stack, host)
        show_desktop(stack, peer)
    else:
        open_folder(stack, host, source)
        open_folder(stack, peer, dest)
    focus(host, "SourceFolder")
    wait(lambda: host.read()["peers"][peer.id]["filePaste"]
         and host.read()["peers"][peer.id]["dataConnected"])
    if "--drag" in sys.argv or "--drag-folder" in sys.argv:
        drag_files(stack, host, peer, source, dest)
        return
    if "--automatic" in sys.argv:
        auto_copy(stack, host, peer, source, dest)
        return
    key(host, "ctrl+a")
    key(host, "ctrl+c")
    launch(stack, host, [sys.argv[1]])
    focus(host, "^Tuxync$")
    time.sleep(.5)
    key(host, "ctrl+v")
    focus(host, "^Send files$")
    assert not list((peer.home / "in").glob("Copy-*"))
    # Move past the hidden contents option and Send to Send and copy.
    key(host, "Tab")
    key(host, "Tab")
    key(host, "Tab")
    key(host, "space")
    wait(lambda: "Ready to paste" in peer.read()["transfer"])
    focus(peer, "DestFolder")
    key(peer, "ctrl+v")
    wait(lambda: (dest / "Some files/Nested").exists() and (dest / "Café.txt").exists())
    for name in ["Café.txt", "Some files/Nested"]:
        wait(lambda: (source / name).read_bytes() == (dest / name).read_bytes())
    assert (dest / "Some files/Empty").is_dir()
    print(manager, "copy, Tuxync confirmation, remote paste and byte comparison passed")


if __name__ == "__main__":
    with ExitStack() as stack:
        root = Path(stack.enter_context(tempfile.TemporaryDirectory()))
        nodes = []
        for index in range(2):
            node = Node(root, index, "1120x770")
            stack.callback(node.close)
            nodes.append(node)
        exercise(stack, *nodes)
