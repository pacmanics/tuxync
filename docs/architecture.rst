How Tuxync routes input and files
=================================

Processes and state
-------------------

The Qt frontend owns the settings window, tray and dialogs. A separate
user service owns input, network sessions, transfers and the clipboard.
Closing the window leaves the service running. The frontend connects
to a Unix socket in the user's runtime directory. A lock prevents two
services from controlling the same session.

The service loads its settings and local identity from the Tuxync
configuration directory. Setting changes are saved with QSaveFile.
Preference exports include switching and port settings. The layout
editor exports display geometry separately. Neither export includes
the private key or the list of trusted peers.

Connections
-----------

A subsystem advertises over IPv4 and listens for TLS connections. The
main system initiates connections to paired subsystems. Each control
connection carries capability announcements, input events and latency
probes. A second authenticated connection carries authorized clipboard
and file traffic. Both belong to the same paired identity. Losing the
control connection closes the associated data connection.

A peer becomes eligible for input only after both sides authorize it
and report matching versions. When versions differ, a newer AppImage
main system can send its own image to the older subsystem with file
permission. That exception does not enable input or clipboard traffic.
A local user authorizes installation on the receiving computer.

Input ownership
---------------

The layout assigns each monitor a virtual rectangle, a native rectangle
and a computer identity. A crossing needs an adjacent, available display
at the pointer's position. The service maps that position into the new
rectangle and tracks one active destination. It retains fractional
movement between input samples and releases held input on return,
disconnect or loss of permission.

On X11 the main system grabs input for remote control. The subsystem
injects events using XTest. XRes identifies the process owning a file
selection. On Wayland, capture and injection use separate portal
sessions with libei. Either end can use a different backend. Desktop
permissions and compositor capabilities determine which operations
are available.

Transfers
---------

The sender enumerates folders outside the input event loop. Before
reading a file it checks the open descriptor against the planned
device, inode, modification time and size. The receiver writes a
temporary file and checks length and SHA-256 before publication.
A worker writes one block at a time. The receiver acknowledges each
block after the write succeeds so a slow disk cannot block the input
event loop during that write.
Folder batches use a private staging directory. A destination conflict
leaves the existing item in place.

An X11 file drag has two local stages. Tuxync accepts a copy from
the source file manager and transfers the data. Once verified, the
destination offers the local URLs to the drop target through Xdnd
after the user chooses **Copy here**. Cancelling placement leaves the
verified copy in the transfer folder. This path does not require the
clipboard.
