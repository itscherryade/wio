# SPDX-License-Identifier: GPL-2.0-or-later
"""Exercise the real TCP renderer against a virtual serial device and tmux."""
import os
import select
import shlex
import socket
import subprocess
import sys
import time


def tmux(*args):
    return subprocess.check_output(["tmux", "-L", server, "-f", "/dev/null", *args], text=True)


def screen():
    return tmux("capture-pane", "-p").splitlines()


def cursor():
    return tmux("display-message", "-p", "#{cursor_x},#{cursor_y}").strip()


def wait_for(check):
    deadline = time.monotonic() + 4
    while time.monotonic() < deadline:
        if check():
            return
        time.sleep(0.04)
    raise AssertionError((cursor(), screen()))


def banner():
    lines = screen()
    return "TCP 1/8" in lines[-1] and sum("TCP " in line for line in lines) == 1


def send(data):
    os.write(master, data)
    time.sleep(0.1)


server = "wio-test-%d" % os.getpid()
binary = os.path.abspath(sys.argv[1])
master, slave = os.openpty()
with socket.socket() as sock:
    sock.bind(("127.0.0.1", 0))
    addr = "127.0.0.1:%d" % sock.getsockname()[1]
host = subprocess.Popen([binary, "-n", os.ttyname(slave), "-S", "inet:" + addr],
                        stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, bufsize=0)
try:
    while True:
        assert select.select([host.stderr], [], [], 5)[0]
        line = host.stderr.readline()
        assert line
        if b"Connected" in line:
            break
    tmux("new-session", "-d", "-x", "80", "-y", "24",
         "exec " + shlex.join([binary, "-n", "tcp://" + addr]))
    wait_for(banner)
    assert int(cursor().split(",")[1]) < 8, cursor()
    send(b"\033[2J\033[Hboard# ")
    wait_for(banner)
    for split in (b"x\b\033[", b"\r\033[", b"\033[2"):
        send(split)
        send(b"J")
        wait_for(banner)
    for key, reply in [("Tab", b"\rboard# echo \033[J"), ("Up", b"\rboard# history\033[J")]:
        tmux("send-keys", key)
        assert select.select([master], [], [], 3)[0]
        os.read(master, 32)
        send(reply)
        wait_for(banner)
    send(b"\033[Hboard# ")
    pos = cursor()
    for width, height in [(80, 30), (79, 29), (78, 28), (77, 27), (76, 26),
                          (75, 25), (74, 24), (73, 23), (80, 24)]:
        tmux("resize-window", "-x", str(width), "-y", str(height))
        time.sleep(0.12)
        wait_for(banner)
        assert cursor() == pos, (pos, cursor())
    tmux("resize-window", "-x", "10", "-y", "2")
    time.sleep(0.15)
    tmux("resize-window", "-x", "80", "-y", "24")
    wait_for(banner)
    send(b"\033[r" + b"line\r\n" * 26)
    wait_for(banner)
    assert screen()[-2] == "", screen()
    send(b"\033[2J\033[Hsaved\0337\033[8;5H")
    # Force a membership redraw between remote save and restore.
    peer = subprocess.Popen([binary, "-n", "tcp://" + addr], stdin=subprocess.PIPE,
                            stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, bufsize=0)
    try:
        while True:
            line = peer.stderr.readline()
            assert line
            if b"2/8" in line:
                break
        send(b"\0338!")
        wait_for(lambda: screen()[0] == "saved!" and "TCP 2/8" in screen()[-1])
    finally:
        peer.terminate()
        peer.wait(timeout=5)
    wait_for(banner)
    send(b"\033[2J\033[H\033[32;44mboard# ")
    tmux("send-keys", "-l", "world")
    assert select.select([master], [], [], 3)[0] and os.read(master, 5) == b"world"
    send(b"world")
    wait_for(lambda: screen()[0] == "board# world" and "[1 " in screen()[-1])
    assert cursor() == "12,0" and "Ctrl-T ?" in screen()[-1]
    send(b"\b\b")
    tmux("send-keys", "BSpace")
    assert select.select([master], [], [], 3)[0] and os.read(master, 1) in (b"\x7f", b"\b")
    send(b"\b\033[Jld\b\b")
    wait_for(banner)
    assert screen()[0] == "board# wold" and cursor() == "9,0", screen()
    styled = tmux("capture-pane", "-p", "-e").splitlines()[0]
    assert "wold" in styled and "106m" in styled, repr(styled)
    send(b"\r\nnext")
    assert "44m" in tmux("capture-pane", "-p", "-e").split("next")[0].split("wold")[-1]
    for key, message in [("?", "Ctrl-T q quit"), ("u", "(you)"),
                         ("b", "BREAK requires"), ("e", "Local echo on")]:
        tmux("send-keys", "C-t", key)
        wait_for(lambda: any(message in row for row in screen()) and banner())
        assert "b serial break" not in "\n".join(screen())
    send(b"\033[0m\033[2J\033[Hboard# ")
    typed = ""
    for letter in "hello":
        tmux("send-keys", "-l", letter)
        assert select.select([master], [], [], 3)[0] and os.read(master, 1) == letter.encode()
        typed += letter
        wait_for(lambda: screen()[0] == "board# " + typed)
        send(letter.encode())
        assert screen()[0] == "board# " + typed, screen()
    tmux("send-keys", "C-t", "e")
    wait_for(lambda: any("Local echo off" in row for row in screen()) and banner())
    # Start a second client from a shell already at the bottom of its pane.
    tmux("new-window", "-n", "full",
         "printf '\\033[24;1H'; exec " + shlex.join([binary, "-n", "tcp://" + addr]))
    wait_for(lambda: "TCP 2/8" in screen()[-1])
    send(b"prompt# ")
    assert "prompt#" in screen()[-2] and "TCP 2/8" in screen()[-1], screen()
    print("Local echo and TCP controls passed")
    print("Status row, resize, saved cursor and scroll margin tests passed")
finally:
    subprocess.run(["tmux", "-L", server, "kill-server"], stderr=subprocess.DEVNULL)
    host.terminate()
    host.wait(timeout=5)
    os.close(master)
    os.close(slave)
