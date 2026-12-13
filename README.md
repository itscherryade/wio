# wio — Serial terminal for Windows, Linux and macOS

**wio** is a cross-platform serial terminal based on [tio](https://github.com/tio/tio) for embedded Linux bring-up. Open a Windows COM port or a Linux or macOS TTY to capture U-Boot output, follow kernel startup and reach the serial login prompt.

For remote debugging, wio can share one USB-to-UART or RS-232 adapter over TCP with TLS 1.3. Up to eight wio clients can read and write the same console. Any supported platform can host or join a session.

[Install wio](#install-from-the-shell) · [Open a serial port](#bring-up-a-board) · [Share a UART over TCP](#share-a-lab-uart-over-tcp) · [Command reference](docs/cli.md) · [Troubleshooting](#troubleshooting)

**[Download the Windows installer (.exe)](https://github.com/itscherryade/wio/releases/latest/download/wio-setup-x64.exe)** · [Portable version (.exe)](https://github.com/itscherryade/wio/releases/latest/download/wio.exe)

Windows x64 · [Latest stable release](https://github.com/itscherryade/wio/releases/latest) · [SHA-256 checksums](https://github.com/itscherryade/wio/releases/latest/download/SHA256SUMS.txt)

The unsigned installer adds `wio` to your user PATH. Restart the terminal after installation. For standalone use, run `.\wio.exe` from the download directory.

## Install from the shell

**Linux and macOS** · Run one command on the serial host and each client.

```bash
curl -fsSL https://raw.githubusercontent.com/itscherryade/wio/main/install.sh | bash
```

The installer selects the prebuilt x86-64 or ARM64 binary for your OS. No compiler or administrator privileges are required.

**PowerShell on Windows x64**

```powershell
irm https://raw.githubusercontent.com/itscherryade/wio/main/install.ps1 | iex
```

Review [install.ps1](install.ps1) or [install.sh](install.sh) before executing remote code. Each script checks SHA-256 hashes before installing under `%LOCALAPPDATA%\wio\bin` or `~/.local/bin`. The checksum and binary share a release and are unsigned. Set `WIO_VERSION` to a published tag to pin a version. Rerun to upgrade. For Bash, PATH is added to `.bash_profile` on macOS or `.bashrc` on Linux when needed. Zsh uses `.zshrc`. Restart your shell and check `wio --version` and `wio --list`.

## Serial ports on Linux and macOS

GitHub Actions tests Linux and macOS on x86-64 and ARM64 using a pseudo-terminal and two encrypted clients. macOS binaries target macOS 15 or later.

To build from source instead, use CMake 3.22+, a C compiler and Python 3. The build fetches the pinned Mbed TLS source. All platforms use a TLS 1.3-only configuration with AES-128-GCM.

```bash
cmake -S . -B build/unix -DCMAKE_BUILD_TYPE=Release
cmake --build build/unix --parallel
cmake --install build/unix --prefix "$HOME/.local"
export PATH="$HOME/.local/bin:$PATH"

wio --list
wio /dev/ttyUSB0                        # Linux
wio /dev/cu.usbserial-1234 -b 921600   # macOS
wio /dev/ttyACM0 -S inet:127.0.0.1:5000
```

Run `wio` to select a numbered device or enter a path or TCP URI. The host creates `~/.wio/bridge.key` on first share. Transfer the 32-byte key privately to each client. Use an absolute path to an owner-only regular key file. Serial aliases must resolve to TTY devices under `/dev/`.

```bash
chmod 600 "$HOME/lab.key"
WIO_KEY_FILE="$HOME/lab.key" wio tcp://192.168.1.100:5000
```

Use **Ctrl-T** then **q** to quit, **e** for echo, **b** for a local serial break or **Ctrl-T** for a literal prefix. Linux accepts standard termios speeds including 1500000. macOS depends on driver support for custom speeds and lacks mark and space parity.

## Select a connection on Windows

Run `wio` without a target to open the interactive picker. Use **↑/↓** to navigate, **Enter** to select, **R** to rescan after hot-plugging an adapter and **Esc** to cancel.

| Selection | Result |
| --- | --- |
| `COM3  Serial` | Open the selected UART. Run `wio -b 1500000` to preset a different baud rate. |
| `Connect to TCP host` | Enter `labhost:5000` or `[::1]:5000`. No local COM port is required. |
| `Share COM3 over TCP (localhost)` | Enter a port or accept `5000` to listen on `127.0.0.1`. |

Serial options limit the picker to COM connections. Explicit targets bypass it. Both `-b 115200` and `--baudrate=115200` are accepted on Windows. For scripts and redirected stdin, supply a COM name or TCP URI.

## Bring up a board

Open the debug UART before resetting the target to catch early boot output. For a three-wire console, use TX, RX and ground with a USB–UART adapter matched to the board’s I/O voltage. Check the board schematic before connecting DTR or RTS. **The Windows build asserts both by default**, which can reset a target or change its boot mode.

```powershell
wio --list
wio COM3
```

Defaults are **115200 8N1**, no flow control, local echo off and automatic reconnect. Use **Ctrl-T** then **q** to exit.

| Target configuration | PowerShell |
| --- | --- |
| 1.5 Mbaud debug UART, adapter support required | `wio COM3 -b 1500000` |
| 921600 baud with RTS/CTS | `wio COM3 -b 921600 -f hard` |
| 9600 baud, 7E1 | `wio COM3 -b 9600 -d 7 -p even` |
| One connection attempt, exit on disconnect | `wio COM3 -n` |

### Trace the U-Boot to Linux handoff

If U-Boot is readable but output stops at `Starting kernel ...`, check which UART Linux selects before assuming the kernel hung.

1. Interrupt autoboot at the U-Boot prompt and inspect the environment with `printenv baudrate stdout stderr bootargs`. A boot script may construct the final command line later.
2. Check the kernel’s [serial console configuration](https://docs.kernel.org/admin-guide/serial-console.html). For example, `console=ttyS0,115200n8` selects the target’s `ttyS0` at 115200 8N1. The Windows adapter can still be `COM3`. Verify the target UART name and built-in console driver for your SoC.
3. If the board is reachable over SSH, compare the running kernel’s command line with its registered consoles.

```sh
cat /proc/cmdline
cat /proc/consoles
```

If kernel messages reach the UART but no login prompt appears, check the userspace getty. On a systemd target using `ttyS0`, run `systemctl status serial-getty@ttyS0.service`.

## Session controls

Press **Ctrl-T**, then the command key. Only the host controls the physical serial port.

| Key | Action |
| --- | --- |
| `?` / `q` | Show shortcuts / exit |
| `e` | Toggle local echo |
| `b` | Send a serial BREAK (250 ms on Windows) |
| `d` / `r` | Windows only. Toggle DTR / RTS. Hardware flow control reserves RTS. |
| `m` | Windows only. Report CTS, DSR, DCD and RI |
| **Ctrl-T** | Send a literal Ctrl-T to the target |

## Share a lab UART over TCP

**Windows, Linux and macOS can each host a UART or join as a client.** Both ends require TLS 1.3. Upgrade Preview 2 hosts and clients to v0.1.0 or later before sharing. There is no plaintext fallback.

The host creates a random 32-byte key at `~/.wio/bridge.key` on Linux and macOS or `%LOCALAPPDATA%\wio\bridge.key` on Windows. Local clients use it automatically. For remote workstations, copy that file through a trusted channel into a private directory. Point PowerShell at the copy before connecting.

```powershell
$env:WIO_KEY_FILE = "$HOME\.wio\lab.key"
```

The override applies to hosts and clients and must name an existing regular binary key file using an absolute path. On Windows, use a drive-letter path. The host only creates a key at the default location. Anyone with the key can operate the console or impersonate the host. To revoke it, stop the bridge, replace the shared key and provision each trusted client again.

One wio process opens the serial port exclusively. Every client sees the same serial output and can write to the same console. Coordinate input, especially during autoboot. A second client joins the existing session, including any authenticated shell.

```mermaid
graph LR
    device(["Target UART"])
    subgraph host["Serial host"]
        port["USB–UART"]
        bridge["wio bridge<br/>TLS port 5000"]
        port <--> bridge
    end
    subgraph clients["Up to 8 TCP clients"]
        one["Local console"]
        two["Remote console"]
        more["More clients"]
    end
    device <--> port
    bridge <--> one
    bridge <--> two
    bridge <--> more

    classDef serial fill:#fff0d6,stroke:#b66a10,color:#542e05,stroke-width:2px
    classDef hub fill:#104e57,stroke:#0d4249,color:#fff,stroke-width:2px
    classDef terminal fill:#e8f1ff,stroke:#4874aa,color:#173c68
    class device,port serial
    class bridge hub
    class one,two,more terminal
    style host fill:#eef8f6,stroke:#71a59b,color:#143f3c
    style clients fill:#f4f7fc,stroke:#9eb8d9,color:#173c68
    linkStyle default stroke:#66849b,stroke-width:2px
```

### Session status

On interactive terminals, the bottom row shows the number of authenticated TCP clients. The host is excluded from the count. When a different session writes to the UART, the row highlights the writer for two seconds.

```text
 TCP 3/8  |  Client #2 sending  |  TLS 1.3  |  Client #1  |  Ctrl-T ?
```

Client numbers identify connections and may be reused after disconnect. The host and other clients see an activity signal, never a copy of the input in the notification. The target can still echo input to every client. These alerts do not lock the console. With redirected output, status goes to stderr and stdout carries only device data.

**Local sharing.** Bind to `127.0.0.1` for clients on the same computer. This example uses PowerShell.

```powershell
# Host
wio COM3 -S inet:127.0.0.1:5000

# Client
wio tcp://127.0.0.1:5000
```

### Host a UART on the lab network

Run `wio --list` on the machine with the adapter. Choose one host command and replace `192.168.1.100` with that machine's LAN address. Restrict the firewall to trusted workstations. The short form `inet:5000` listens on all IPv4 interfaces.

| Host | Example at 115200 8N1 |
| --- | --- |
| Linux | `wio /dev/ttyUSB0 -S inet:192.168.1.100:5000` |
| macOS | `wio /dev/cu.usbserial-1234 -S inet:192.168.1.100:5000` |
| Windows | `wio COM3 -S inet:192.168.1.100:5000` |

For a 1.5 Mbaud UART, add `-b 1500000` on the host. Keep the host running.

### Join from another workstation

Copy the host key privately to the client and set `WIO_KEY_FILE` as shown above. Connect from any supported OS.

```sh
wio tcp://192.168.1.100:5000
```

The first client should see `TCP 1/8`. Connect another client and check that both show `TCP 2/8`.

Configure baud rate, framing and flow control on the host. The bridge carries serial bytes in encrypted wio frames. Raw TCP clients and RFC 2217 are unsupported. Closing the host session disconnects all clients.

## Troubleshooting

| Symptom | Check |
| --- | --- |
| COM port busy | Close competing serial monitors. Use `-n` to surface an open failure immediately. |
| No output after reset | Verify UART selection, common ground, crossed TX/RX and adapter voltage. |
| Corruption begins at a boot stage boundary | Compare the bootloader and kernel baud rates. Reconnect with the speed used by the next stage. |
| RX works but commands never reach the target | Check the adapter TX path and whether RTS/CTS was enabled on a three-wire link. |

---

For profile filters and log file requirements in the retained Meson build, see the [upstream commands and configuration notes](CONTRIBUTING.md#upstream-compatibility).

[Contributing](CONTRIBUTING.md) · [Security policy](SECURITY.md) · [Software metadata](codemeta.json)

Based on [tio](https://github.com/tio/tio/commit/6fb3a64) · [Authors](AUTHORS) · [GPL-2.0-or-later](COPYING)
