Contributing to Tuxync
======================

Build from source using the README and run CTest before proposing a
change. Format modified C++ files with clang-format using the project
configuration. Keep interface text and documentation in English.

For input changes, include a regression test covering return to the
main system after disconnect. For clipboard or file changes, test a
denied transfer as well as a successful one. Describe the distribution,
session type and file manager used. Distinguish physical desktop tests
from Xvfb or simulated portal tests. See the `test matrix <docs/testing.rst>`_.

Use temporary profiles for testing. Exclude credentials, device names,
private paths and clipboard contents from reports. Follow the
`security policy <SECURITY.rst>`_ for vulnerabilities.
