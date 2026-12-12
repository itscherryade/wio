# SPDX-License-Identifier: GPL-2.0-or-later
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

with tempfile.TemporaryDirectory() as home:
    os.environ.update(HOME=home, XDG_CONFIG_HOME=home)
    root = Path(home) / "tio"
    root.mkdir()
    config = root / "config"
    profile = root / "profile"
    profile.write_text("[lab]\ndevice = /dev/ttyUSB0\n")
    config.write_text("[include profile]\n")
    command = [sys.argv[1], "--complete-profiles"]
    assert b"lab" in subprocess.check_output(command, timeout=5)
    outside = Path(home) / "other"
    outside.write_text(profile.read_text())
    (root / "alias").symlink_to(outside)
    for name in ("../other", "alias"):
        config.write_text("[include " + name + "]\n")
        assert subprocess.run(command, capture_output=True, timeout=5).returncode == 1
    config.unlink()

    keyboard, terminal = os.openpty()
    master, slave = os.openpty()
    config.write_text("[default]\ntimestamp = true\ntimestamp-format = iso8601\n"
                      "[lab]\ntimestamp = true\ndevice = " + os.ttyname(slave) + "\n"
                      "exclude-drivers = unused\nexclude-tids = unused\n")
    log = Path(home) / "serial.log"
    proc = subprocess.Popen([sys.argv[1], "-n", "-L", "--log-file", str(log),
                             "lab"], stdin=terminal,
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    try:
        deadline = time.monotonic() + 5
        while time.monotonic() < deadline:
            assert proc.poll() is None, proc.stderr.read()
            if log.exists():
                os.write(master, b"boot test\n")
                if b"boot test" in log.read_bytes():
                    break
            time.sleep(0.05)
        assert log.stat().st_mode & 0o777 == 0o600
        assert b"boot test" in log.read_bytes()
        assert b"T" in log.read_bytes().split(b"boot test")[0], log.read_bytes()
    finally:
        proc.terminate()
        proc.wait(timeout=5)
        os.close(keyboard)
        os.close(terminal)
        os.close(slave)
        os.close(master)
