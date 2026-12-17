Security and trust
==================

Pair only computers you control. A main system can type into the focused
application on a subsystem, including an unlocked terminal. Treat access
to the main system as access to every connected desktop. Pause sharing
before handling sensitive information. F12 returns input to the main
system. It does not revoke permissions or cancel existing transfers.

Pairing and transport
---------------------

* Discovery advertises a name and a connection port over IPv4. Names and
  addresses are untrusted. Restrict incoming traffic to the intended LAN.
  Check the actual ports in Network settings. The defaults are TCP 24830
  and UDP 24831. Avoid exposing these ports to the Internet.
* Each installation generates a local certificate and private key. During
  pairing, compare both groups on the two physical screens. Each group
  shows the first 16 hexadecimal digits of a SHA-256 certificate fingerprint,
  main system first. Reject unexpected requests and any mismatch.
* Qt and OpenSSL negotiate TLS 1.3 or later. The application checks saved
  full certificate fingerprints on reconnect. Both input and bulk data
  connections require the paired identity. TLS protects records against
  modification and replay. Network messages are limited to 96 KiB per
  line. Rate limits and queue limits cannot prevent all resource exhaustion.
* If a machine or key is compromised, revoke that identity on each peer.
  Stop the affected service and replace the compromised identity before
  pairing again. Keep private keys out of backups shared with other users.

Desktop access and data
-----------------------

The three global switches are on for new installations. Pairing grants
only input access. Files and clipboard require separate grants on both
computers. Use input-only mode unless you need to share data. Check both the global
settings and each computer's permissions. Clipboard managers may retain
sensitive data independently. Other clients on an X11 display can observe
or manipulate input and selections. File manager checks cannot isolate
untrusted programs in the same X11 session. Wayland input depends on
access granted through the desktop portals.

With automatic file copying enabled, crossing an edge within 30 seconds
of copying files can send the selection before you paste it. A direct
drag can also transmit data before destination confirmation. Cancelling
placement may leave verified files in the receiving folder. Use a private
folder with sufficient free space. There is no per-peer disk quota.
SHA-256 verifies transferred bytes. Treat received content as untrusted
and inspect it before opening or executing it.

While versions differ, the only transfer allowed is the newer main
system's AppImage to a paired subsystem with file permission. Received
files are stored without execute permission. Version strings and file
headers alone cannot establish authenticity.

Install updates only from a trusted source. Compare the AppImage digest
with a trusted copy of SHA256SUMS. A checksum distributed alongside a
binary cannot establish publisher identity on its own.

Tuxync contacts GitHub over HTTPS for manual checks and, with separate
per-device permission, to verify an incoming update before restarting.
It trusts the public pacmanics/tuxync release and verifies the stable
tag, expected asset URL, size and GitHub-provided SHA-256 digest before
replacement. This protects against a corrupted download. A compromise
of the publishing account could still distribute a malicious update.

Reporting a vulnerability
-------------------------

Arrange a private channel with PacmanicS before sharing reproduction
details. Include the version, distribution, session type and affected
permissions. Omit keys, clipboard contents, private filenames and raw
session dumps. Avoid public disclosure of unresolved vulnerabilities.
Tuxync has not undergone an independent security audit.
