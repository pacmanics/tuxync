.. image:: artwork/tuxync.png
   :alt: Tuxync
   :width: 580
   :align: center

Tuxync — Software KVM for Linux
===============================

Use one keyboard and mouse across multiple Linux computers. Move the
pointer to another screen and type there immediately. Copy a screenshot
into a chat, drag a folder to another computer or keep everything local
except keyboard and mouse input.

Tuxync works as a wired or wireless KVM over Ethernet or Wi-Fi. Each
computer runs its own applications and drives its own displays. No video
stream, cloud service or online account is required.

Display layout
--------------

.. image:: artwork/display-layout.png
   :alt: Three main displays with subsystem A to the right of DP-3 and subsystem B below it
   :width: 719
   :align: center

**Example layout.** From DP-3, move right to enter subsystem A or down
to enter subsystem B. The keyboard follows the pointer. The lower edges
of DP-1 and DP-2 stay local because there is no display below them.

In **Displays**, drag each monitor into position. Nearby edges snap
together. Offset a screen to narrow the crossing area. A gap prevents
switching at that edge. Save a layout before changing desks and restore
it when you return.

Pointer speed and keyboard focus
--------------------------------

Tuxync uses the main display you left as the reference for pointer speed.
On a 1920 × 1080 display, 108 pixels cover a tenth of the shorter edge.
On a 2560 × 1440 subsystem, the same movement covers 144 pixels. Tuxync
keeps fractional movement between events so slow movements still register.
The physical distance depends on panel size and desktop scaling.

Only the active computer receives normal keystrokes. Each desktop keeps
its own application focus. Use matching keyboard layouts when you want
the same physical key to produce the same character on every computer.
If a menu holds the pointer on X11, close it with **Esc** before crossing.

Getting started
---------------

1. Download the **x86-64 AppImage** from the
   `latest stable release <https://github.com/pacmanics/tuxync/releases/latest>`_
   on each computer.
   Check its SHA-256 digest against **SHA256SUMS**. Allow execution in the file
   properties and run it as your desktop user. Keep the file in a stable location.
2. Select **Main system** on the computer with the keyboard and mouse.
   Choose **Subsystem** on the others.
3. On the main system, open **Devices → Add device**. Select a computer or
   enter its address. Compare both groups of characters in person and approve
   on both screens only if they match and you initiated the connection.
4. In **Displays**, drag the screens together and select **Apply layout**.
   Move across a shared edge to switch. Press **F12** to return immediately.
   On an X11 main system you can also assign a key in **Advanced switching**
   to cycle through computers whose displays do not touch.

Press **F1** for the offline guide. **About** includes the version and license.
Closing the window leaves the service running. Use **Quit Tuxync** in the tray
or **Settings → Preferences → Stop service** to stop sharing.

Sharing and privacy
-------------------

New installations enable all three switches under **Settings → Sharing**.
Pairing grants keyboard and mouse access only. To share files or clipboard
contents, select the other computer in **Devices** and grant each
permission on both ends.

* **Input only** keeps the clipboard and files local. Press **F12** for
  emergency return. If a connection drops, Tuxync releases held input.
* **Clipboard** is one switch for text, rich text and images. Copy an
  image in Spectacle and paste into a chat on another computer. A single
  selection can contain up to 8 MiB of text and image data.
* **File transfers** send regular files of any type or entire folders.
  Choose a destination, track progress or cancel the transfer. Tuxync
  verifies each file with SHA-256 and preserves existing destinations.
  Folder size depends on available memory, storage and filesystem limits.
* **Direct file sharing** lets you drag files across a shared X11 edge.
  Release over a compatible folder or desktop and choose **Copy here**
  after verification. The original remains on the source computer.
  With clipboard sync also enabled, press **Ctrl+C** on a file, cross
  within 30 seconds and wait for **Ready to paste** before **Ctrl+V**.

Direct sharing can send data before you confirm placement or paste.
Verified copies remain in the receiving folder. Use a private folder
and review its contents regularly. See the `offline guide <docs/guide.txt>`_
for the complete permission checklist and troubleshooting steps.

Managing computers
------------------

Discover subsystems on your LAN or add an address manually. Rename a
computer, check its connection latency, pause it temporarily or revoke
its authorization in **Devices**. Paired computers reconnect automatically.
Use **Settings → Preferences** to configure login startup, inspect the
running service and back up switching and network preferences. Desktop
environments with a system tray also offer quick sharing controls.

Network security
----------------

Connections use TLS with paired certificate fingerprints. Discovery advertises
the subsystem hostname and port over IPv4. The default ports are UDP 24831
for discovery and TCP 24830 for the subsystem. Check **Settings → Network**
for actual ports. If discovery is blocked, try the address directly. Restrict
firewall access to the intended peers. Never forward these ports to the Internet.

A trusted controller can type into the focused application. Protect both
accounts and revoke lost devices. Tuxync has not undergone an independent
security audit. Keep credentials, clipboard contents and private files out of
bug reports. Read the `security policy <SECURITY.rst>`_ before reporting a vulnerability.

Desktop support
---------------

* **X11** is the primary target. Two CachyOS systems have been used for
  hands-on testing. The automated suite also runs three concurrent subsystems
  on separate virtual displays.
* **Wayland** input is experimental. It requires compositor support and
  explicit portal permission. Tests cover Wayland in both roles and mixed
  X11 and Wayland sessions using headless Weston and simulated portals.
  Real GNOME and KDE permission flows still require desktop testing.
* **Direct file sharing** requires X11 at both ends. The automated checks
  cover file and folder drags in both directions with Nemo, Nemo Desktop
  and Nautilus. Desktop drops require an icon manager that accepts files.
  Use **Choose files** or **Choose folder** when a target refuses a drop.
  See the `test matrix <docs/testing.rst>`_ for other file managers.
* The image needs compatible x86-64 hardware, glibc, desktop libraries
  and a working AppImage runtime. If FUSE is unavailable, try running
  the file with the option ``--appimage-extract-and-run``. Other CPU
  architectures and musl systems require separate builds.

Updating
--------

Select **About → Check for updates** to check GitHub and automatically
install a newer stable x86-64 AppImage. The service restarts briefly.
Pairings and settings stay in place. Offline installation is also supported.

Run the same Tuxync version on all computers. Before upgrading, send the
new AppImage to each subsystem using **Choose files**. If the main system
has already been updated, select the older subsystem in **Devices** and
choose **Send update**. One click sends the running AppImage directly
to the selected computer’s transfer folder. File permission is required at both ends.
Only the newer main system's AppImage can be sent while versions differ.
Keyboard, mouse, clipboard and normal file sharing resume once versions
match. On the subsystem, select the main computer in **Devices** and enable
**Automatically install updates** to restart without prompting after verification
against the latest stable GitHub release. Otherwise install manually.

Open a trusted newer AppImage while the existing service is running.
Confirm the installed path and choose **Update and reconnect**. Input
returns to the main system during the brief restart. Pairings and settings
are retained. Check **Service version** under **Settings → Preferences**.
Update one computer at a time. If your file manager opens an installer,
run the executable directly from its folder instead.

Building from source
--------------------

Use a C++20 compiler, CMake 3.21 or newer, Ninja, Qt 6.4 or newer with
Widgets, Network, Concurrent and D-Bus, OpenSSL, pkg-config, libei and the
X11, X11-XCB, XCB, Xi, XRes and XTest development libraries. The integration
tests also use Python 3, python-xlib, Xvfb, D-Bus, PyGObject, libeis and Qt
Wayland. The CI workflow lists the Ubuntu build packages.

.. code-block:: sh

   cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
   cmake --build build --parallel
   ctest --test-dir build --output-on-failure
   ./build/tuxync

For a portable AppImage build on CachyOS, install Podman, qt6-svg,
qt6-wayland, librsvg, curl and desktop-file-utils alongside the build
dependencies. Run ``packaging/appimage.sh --portable`` and then
``packaging/install-appimage.sh``. The portable build compiles in a
Debian container. Omitting ``--portable`` builds for the local Arch system.
The build script verifies the downloaded AppImage tooling against pinned
SHA-256 digests. The installer writes to your Applications and user data
directories. To uninstall, disable login startup, stop Tuxync and remove
the installed image, its launcher and the icon referenced by that launcher.
Your settings and pairing identity remain in your user configuration directory.

Project documentation
---------------------

* `Architecture and input routing <docs/architecture.rst>`_
* `Contributing <CONTRIBUTING.rst>`_
* `Release notes <CHANGELOG.rst>`_

License
-------

Copyright © 2026 PacmanicS. Tuxync is free software under the GNU General
Public License, version 3 or later. See LICENSE for the full terms.
The AppImage includes a component list and distribution license files
under usr/share. Qt, OpenSSL, libei, X.Org libraries and the AppImage
runtime retain their respective licenses.

`PacmanicS.com <https://pacmanics.com/>`_
