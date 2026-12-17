Release notes
=============

1.0.1
-----

* Send the running AppImage to the selected older subsystem in one click.
  Show the recipient and version before sending. Refuse to send a launcher
  that has been replaced since the service started.
* Allow a subsystem to verify updates from a selected main system against
  the latest public GitHub release and restart without another prompt.

* Start the window and service together at desktop login. Use the running
  service's installed AppImage path when configuring startup from an update.
* Migrate service-only login entries and detect missing executables and
  disabled desktop entries.

1.0.0
-----

* Control multiple Linux computers with a single keyboard and mouse.
  Arrange displays, switch at shared edges and return with F12.
* Discover nearby computers, verify pairing on both screens and
  manage permissions independently for each device.
* Share text, screenshots, files and folders. X11 desktops with
  compatible file managers also support cross-screen drag and drop.
* Install from an x86-64 AppImage or build from source. Wayland input
  is experimental and depends on desktop portal support.
