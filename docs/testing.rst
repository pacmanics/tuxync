Testing Tuxync on Linux
=======================

Run the build and CTest commands in the README as an ordinary user.
Integration tests use isolated displays and temporary service profiles.
Run one suite at a time because they share loopback ports.

The session test pairs three subsystems with one main system. It checks
exclusive input delivery, reconnection, emergency return, authorization
revocation, clipboard isolation and file integrity. The outage fixture
interrupts traffic while a key and mouse button are held.

Distribution checks
-------------------

The Debian 12 based x86-64 AppImage passed startup, pairing, input
switching and emergency return checks on Debian 12 and 13, Ubuntu
22.04 and 24.04, and Fedora 44 in containers using Xvfb and AppImage
extraction. A separate Ubuntu 24.04 main system and Fedora 44 subsystem
shared a loopback network. The test switched input to Fedora, checked
key press and release, and verified folder contents in both directions.
These checks cover virtual X11 displays. Desktop integration and
physical hardware can vary.

X11 file managers
-----------------

Each result covers two separate Xvfb sessions using the same file manager.
A pass requires transfer in both directions and a byte comparison. A
folder check includes a nested file and an empty directory. A dash means
the combination has no verified result.

============  ==================================  ===========  =========  ===========
File manager  Environment                         Copy/paste   Drag file  Drag folder
============  ==================================  ===========  =========  ===========
Nemo          CachyOS                             Pass         Pass       Pass
Nemo Desktop  CachyOS                             Pass         Pass       Pass
Nautilus      Ubuntu 24.04, Fedora 44, Debian 13  Pass         Pass       Pass
Nautilus      Debian 12                           Pass         —          —
Dolphin       Debian 12                           Pass         —          —
Thunar        Debian 12                           Pass         Pass       Pass
Caja          Debian 12                           Pass         Pass       Pass
PCManFM       Debian 12                           Pass         Pass       Pass
============  ==================================  ===========  =========  ===========

Install the file manager, xdotool, Xvfb, python-xlib and dbus-daemon.
The drag tests use default icon positions in a 1120 × 770 window.
Different themes, icon sizes and initial dialogs can change the coordinates.

.. code-block:: sh

   TUXYNC_TEST_MANAGER=nautilus python3 -B tests/filemanagers.py build/tuxync --automatic
   TUXYNC_TEST_MANAGER=nautilus python3 -B tests/filemanagers.py build/tuxync --drag
   TUXYNC_TEST_MANAGER=nemo-desktop python3 -B tests/filemanagers.py build/tuxync --drag-folder
   python3 -B tests/spectacle.py build/tuxync

The Spectacle check copies a screenshot of a temporary Xvfb display
on the subsystem. It compares PNG digests on both displays with file
transfers disabled.

Large folders and input timing
------------------------------

Run ``python3 -B tests/largefolder.py build/tuxync`` with more than
5 GiB of free temporary storage. This opt-in test verifies a file of
4 GiB plus four bytes, 10,001 small files and an empty directory.
It samples 40 keyboard events and 40 pointer movements before and
during the transfer. Each interval includes synthetic event injection,
loopback transport and Python observing the event on the second X server.
Use a physical network to evaluate latency at a particular desk.

Wayland
-------

With Weston 10 and the Qt Wayland plugin installed, run the following
checks from the project root.

.. code-block:: sh

   python3 -B tests/capture.py build/tuxync build/test-eis tests/weston.sh
   python3 -B tests/injection.py build/tuxync build/test-eis tests/weston.sh
   python3 -B tests/injection.py build/tuxync build/test-eis tests/weston.sh --both

Weston provides the headless displays. Simulated portals exercise
approval, denial and revocation with libei. Verify real compositor
permissions, display mapping and recovery after suspend on the target
desktop before relying on Wayland input.

Version checks
--------------

Run ``python3 -B tests/versiongate.py CURRENT_APPIMAGE OLDER_BINARY``
with a lower-version build of the same source tree. The test pairs
both version orders, checks that input and clipboard remain unavailable
and verifies the update file and its permissions. For an in-place
upgrade, run ``python3 -B tests/liveupdate.py OLD_APPIMAGE CURRENT_APPIMAGE``.
It works on temporary copies, checks cancellation and waits for input
to resume after both services report the same version.
