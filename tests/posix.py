# SPDX-License-Identifier: GPL-2.0-or-later
import fcntl
import struct
import termios
import os
import json
import pwd
import select
import socket
import subprocess
import sys
import tempfile
import time


def expect(fd, token):
    data = b""
    deadline = time.monotonic() + 6
    while token not in data:
        assert select.select([fd], [], [], max(0, deadline - time.monotonic()))[0], data
        chunk = os.read(fd, 4096)
        assert chunk, (token, data)
        data += chunk
    return data


with tempfile.TemporaryDirectory() as home:
    os.environ["HOME"] = home
    os.environ.pop("WIO_KEY_FILE", None)
    help_text = subprocess.check_output([sys.argv[1], "-h"])
    assert help_text == subprocess.check_output([sys.argv[1], "--help"])
    assert b"\033" not in help_text and b"\n      --log FILE " in help_text
    for flags, colored in [([], True), (["--no-color"], False)]:
        screen, tty = os.openpty()
        try:
            subprocess.run([sys.argv[1], *flags, "-h"], stdout=tty, check=True)
            assert (b"\033[1;36mUsage" in expect(screen, b"Ctrl-T")) == colored
        finally:
            os.close(tty)
            os.close(screen)
    children = []

    def start(*args):
        child = subprocess.Popen([sys.argv[1], "-n", *args], stdin=subprocess.PIPE,
                                 stdout=subprocess.PIPE, stderr=subprocess.PIPE, bufsize=0)
        children.append(child)
        return child

    master, slave = os.openpty()
    path = os.ttyname(slave)
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
        address = "127.0.0.1:%d" % sock.getsockname()[1]
    try:
        target = "tcp://" + address
        directory = home + "/.config/wio"
        config = directory + "/settings.json"
        def first_run():
            return subprocess.run([sys.argv[1]], stdin=subprocess.DEVNULL, timeout=5,
                                  capture_output=True)

        with tempfile.TemporaryDirectory() as other:
            os.symlink(other, home + "/.config")
            first_run()
            assert not os.listdir(other)
            os.unlink(home + "/.config")
        os.mkdir(home + "/.config", 0o700)
        os.chmod(home + "/.config", 0o777)
        first_run()
        assert not os.path.exists(directory)
        os.chmod(home + "/.config", 0o700)
        first_run()
        assert os.stat(config).st_mode & 0o777 == 0o600
        with open(config) as file:
            text = file.read()
            starter = json.loads(text)
            assert text == json.dumps(starter, indent=2) + "\n"
        assert "autoStart" not in starter
        assert set(starter["profiles"]) == {"server", "remote"}
        assert starter["profiles"]["server"]["target"].startswith("/dev/")
        assert "target" not in starter["profiles"]["remote"]
        with open(config, "w") as file:
            file.write("invalid user settings")
        assert first_run().returncode == 2
        with open(config) as file:
            assert file.read() == "invalid user settings"
        print("First launch and settings preservation passed")
        with open(config, "w") as file:
            json.dump({"autoStart": "host", "profiles": {
                "host": {"logFile": home + "/host.log", "target": path, "ip": "127.0.0.1", "port": int(address.split(":")[1]), "baudrate": 115200,
                         "parity": "none", "stopbits": 1, "databits": 8, "flow": "none"},
                "remote": {"logFile": home + "/disabled.log", "ip": "127.0.0.1", "port": int(address.split(":")[1]), "reconnect": False}}}, file)

        def saved(*args):
            child = subprocess.Popen([sys.argv[1], *args], stdin=subprocess.PIPE,
                                     stdout=subprocess.PIPE, stderr=subprocess.PIPE, bufsize=0)
            children.append(child)
            return child

        # Two devices served by one supervisor, with a separate TLS session on each.
        second, second_slave = os.openpty()
        try:
            with socket.socket() as one, socket.socket() as two:
                bridges = []
                for sock, tty, baud in [(one, slave, 115200), (two, second_slave, 9600)]:
                    sock.bind(("127.0.0.1", 0))
                    bridges.append(dict(target=os.ttyname(tty), baudrate=baud, tls=True,
                                        ip="127.0.0.1", port=sock.getsockname()[1]))
            group_file = home + "/ports.json"
            def group(entries):
                with open(group_file, "w") as file:
                    json.dump({"profiles": {"server": entries}}, file)
                return saved("--server", "--settings", group_file)

            for invalid in ([], [bridges[0], dict(bridges[1], port=bridges[0]["port"])],
                            [bridges[0], dict(bridges[1], target=path)], [{"target": path}]):
                assert group(invalid).wait(timeout=3) == 2
            supervisor = group(bridges)
            expect(supervisor.stderr.fileno(), b"Connected")
            clients = []
            for entry in bridges:
                child = saved("--tls", "tcp://127.0.0.1:%d" % entry["port"])
                clients.append(child)
                expect(child.stderr.fileno(), b"1/8")
            for i, device in enumerate((master, second)):
                clients[i].stdin.write(b"MAV")
                expect(device, b"MAV")
                assert not select.select([(second, master)[i]], [], [], 0.1)[0]
                os.write(device, b"reply")
                expect(clients[i].stdout.fileno(), b"reply")
                assert not select.select([clients[1-i].stdout], [], [], 0.1)[0]
            supervisor.terminate()
            assert supervisor.wait(timeout=5) == 0
            for child in clients:
                child.terminate()
                child.wait(timeout=4)
            os.unlink(home + "/.ssh/wio/bridge.key")
            print("Two independent TLS ports and coordinated shutdown passed")
        finally:
            os.close(second)
            os.close(second_slave)

        plain = subprocess.Popen([sys.argv[1]], stdin=subprocess.DEVNULL,
                                 stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
        children.append(plain)
        expect(plain.stderr.fileno(), b"Connected")
        peer = saved("--no-log", "--settings", config, "--profile", "remote")
        expect(peer.stderr.fileno(), b"1/8")
        assert not os.path.exists(home + "/.ssh/wio/bridge.key")
        peer.stdin.write(bytes(range(256)))
        expect(master, bytes(range(256)))
        os.write(master, b"plain reply")
        expect(peer.stdout.fileno(), b"plain reply")
        assert not os.path.exists(home + "/disabled.log")
        with open(home + "/host.log", "rb") as log:
            assert log.read() == b"plain reply"
        for proc in (peer, plain):
            proc.terminate()
            proc.wait(timeout=5)
        children.clear()
        for fields in ({"ip": "::1"}, {"port": 5000}, {"ip": "bad", "port": 12},
                       {"ip": "::1", "port": "12"}, {"ip": "::1", "port": 65536}):
            with open(config, "w") as file:
                json.dump({"autoStart": "bad", "profiles": {"bad": fields}}, file)
            assert saved().wait(timeout=3) == 2
        children.clear()
        for invalid in ('{}', '{"profiles":{}}', '{"profiles":{"host":{"target":"-h"}}}',
                        '{"autoStart":"x","profiles":{"x":{"target":"COM1","tls":1}}}'):
            with open(config, "w") as file:
                file.write(invalid)
            assert saved().wait(timeout=3) == 2
        children.clear()
        with socket.socket() as sock:
            sock.bind(("127.0.0.1", 0))
            address = "127.0.0.1:%d" % sock.getsockname()[1]
        os.symlink(home + "/host.log", home + "/linked.log")
        assert start(path, "--log", home + "/linked.log").wait(timeout=5) == 2
        children.pop()
        host = start(path, "--tls", "-S", "inet:" + address)
        expect(host.stderr.fileno(), b"Connected")
        key = home + "/.ssh/wio/bridge.key"
        assert os.stat(key).st_mode & 0o777 == 0o600
        target = "tcp://" + address
        wrong = start(target)
        assert wrong.wait(timeout=10) != 0
        children.remove(wrong)
        a = start("--tls", target, "--log", home + "/host.log")
        expect(a.stderr.fileno(), b"1/8")
        b = start("--tls", target)
        expect(b.stderr.fileno(), b"2/8")
        expect(a.stderr.fileno(), b"2/8")
        data = bytes(range(256))
        os.write(master, data)
        for proc in children:
            expect(proc.stdout.fileno(), data)
        with open(home + "/host.log", "rb") as log:
            assert log.read() == b"plain reply" + data
        a.stdin.write(data)
        expect(master, data)
        expect(b.stderr.fileno(), f"{pwd.getpwuid(os.geteuid()).pw_name[:31]}@{socket.gethostname()[:32]} sending".encode())
        screen, tty = os.openpty()
        try:
            fcntl.ioctl(tty, termios.TIOCSWINSZ, struct.pack("HHHH", 8, 100, 0, 0))
            console = subprocess.Popen([sys.argv[1], "-n", "--tls", target], stdin=tty, stdout=tty, stderr=tty)
            children.append(console)
            expect(screen, b"\033[1;7r\0338")
            expect(a.stderr.fileno(), b"3/8")
            for label, chunk in [
                ("Shift + mav", b"MAV"), ("Ctrl-C", b"\x03"),
                ("Up and Shift-Left", b"\x1b[A\x1b[1;2D"), ("Tab and DEL", b"\t\x7f"),
                ("Literal Ctrl-T", b"\x14\x14"), ("UTF-8 paste", b"echo \xce\xbb\r\n" * 250),
                ("Bracketed paste", b"\x1b[200~a\nb\x1b[201~")
            ]:
                expected = b"\x14" if chunk == b"\x14\x14" else chunk
                assert os.write(screen, chunk) == len(chunk)
                received = b""
                while len(received) < len(expected):
                    assert select.select([master], [], [], 5)[0], label
                    received += os.read(master, 4096)
                assert received == expected and not select.select([master], [], [], 0.1)[0], label
                print(f"{label:20} {chunk[:16]!r:34} {received[:16]!r:34} {len(received):4} PASS", flush=True)
            os.write(master, b"first\r\nsecond\r\n")
            expect(screen, b"second")
            fcntl.ioctl(tty, termios.TIOCSWINSZ, struct.pack("HHHH", 6, 90, 0, 0))
            expect(screen, b"\033[1;5r\0338")
            time.sleep(0.8)  # End the previous writer notification burst.
            a.stdin.write(b"uptime\r")
            expect(master, b"uptime\r")
            name = f"{pwd.getpwuid(os.geteuid()).pw_name[:31]}@{socket.gethostname()[:32]}".encode()
            expect(screen, b"[1 " + name + b"] sending")
            os.write(master, b"uptime\r\nboard ready\r\n")
            expect(screen, b"\033[30;106muptime\033[39;49m")
            expect(a.stdout.fileno(), b"uptime\r\nboard ready\r\n")
            expect(screen, b"Idle")
            extra = []
            for count in range(4, 9):
                other = start("--tls", target)
                extra.append(other)
                expect(other.stderr.fileno(), f"{count}/8".encode())
            palette = [106, 103, 102, 105, 101, 44, 107, 45]
            for slot, sender in enumerate([a, b, console, *extra]):
                cmd = f"slot-{slot+1}".encode()
                os.write(master, b"board# ")
                expect(screen, b"board# ")
                os.write(screen if sender == console else sender.stdin.fileno(), cmd + b"\r")
                expect(master, cmd + b"\r")
                os.write(master, cmd + b"\r\n")
                bg = palette[slot]
                color = f"\033[{97 if bg < 100 else 30};{bg}m".encode()
                expect(screen, color + cmd + b"\033[39;49m")
            print("Eight sender colors and status tags passed")
            for other in extra:
                other.terminate()
                other.wait(timeout=5)
            expect(a.stderr.fileno(), b"3/8")
            console.terminate()
            console.wait(timeout=5)
            expect(a.stderr.fileno(), b"2/8")
            with open(config, "w") as file:
                json.dump({"profiles": {"remote": dict(target=target, tls=True, color=False,
                                                       senderTags=False, reconnect=False)}}, file)
            for flags, colored, tagged in [([], False, False), (["--tags"], False, True),
                                            (["--colour", "--no-tags"], True, False)]:
                proc = subprocess.Popen([sys.argv[1], "--settings", config, "--profile", "remote", *flags],
                                        stdin=tty, stdout=tty, stderr=tty)
                children.append(proc)
                expect(screen, b"3/8")
                expect(a.stderr.fileno(), b"3/8")
                time.sleep(0.8)
                a.stdin.write(b"probe\r")
                expect(master, b"probe\r")
                activity = expect(screen, b" sending")
                os.write(master, b"probe\r\n")
                line = expect(screen, b"probe")
                assert (b"\033[30;106m" in line) == colored, line
                assert (b"[1 " + name in activity) == tagged, activity
                assert (b"\033[7m" in activity) != colored, activity
                proc.terminate()
                proc.wait(timeout=5)
                expect(a.stderr.fileno(), b"2/8")
            print("Profile and CLI output controls passed")
        finally:
            os.close(tty)
            os.close(screen)
        assert start(key).wait(timeout=5) == 2
        os.environ["WIO_KEY_FILE"] = home + "/link"
        os.symlink(key, home + "/link")
        assert start("--tls", target).wait(timeout=5) == 2
        os.environ["WIO_KEY_FILE"] = key
        os.chmod(key, 0o644)
        assert start("--tls", target).wait(timeout=5) != 0
        os.chmod(key, 0o600)
        with open(key, "wb") as f:
            f.write(os.urandom(32))
        assert start("--tls", target).wait(timeout=10) != 0
        b.terminate()
        expect(a.stderr.fileno(), b"1/8")
        print("Serial, TLS, key checks, membership and writer alerts passed")
    finally:
        for child in children:
            child.terminate()
            child.wait(timeout=5)
        os.close(slave)
        os.close(master)
