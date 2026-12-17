"""Check the staged service follows a relocated desktop installation."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

with tempfile.TemporaryDirectory() as temp:
    root = Path(temp)
    for prefix in ["/usr", "/opt/Shared Tools/100%"]:
        subprocess.run(["cmake", "--install", sys.argv[1], "--prefix", prefix],
                       env=dict(os.environ, DESTDIR=temp), check=True)
        target = root / prefix.lstrip("/")
        binary = target / sys.argv[2] / "tuxync"
        unit = target / sys.argv[3] / "systemd/user/tuxync.service"
        assert os.access(binary, os.X_OK)
        executable = "/" + str(binary.relative_to(root)).replace("%", "%%")
        assert f'ExecStart="{executable}" --service' in unit.read_text().splitlines()
        assert temp not in unit.read_text()
