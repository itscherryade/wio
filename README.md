# wio — Serial terminal for Windows, Linux and macOS

**wio** is a cross-platform serial terminal based on [tio](https://github.com/tio/tio) for embedded Linux bring-up. Open a Windows COM port or a Linux or macOS TTY to capture U-Boot output, follow kernel startup and reach the serial login prompt.

For remote debugging, wio can share one USB-to-UART or RS-232 adapter over TCP with optional TLS 1.3. Up to eight wio clients can read and write the same console. Any supported platform can host or join a session.

[Install wio](#install-from-the-shell) · [Open a serial port](#bring-up-a-board) · [Share a UART over TCP](#share-a-lab-uart-over-tcp) · [Command reference](docs/cli.md) · [Troubleshooting](#troubleshooting)

## Install from the shell

Install wio on the computer attached to the board and on any remote workstations. The scripts download the latest stable binary, verify its SHA-256 checksum and add wio to your user PATH.

### Windows x64

Run in PowerShell. The script installs the Windows runtime and updates your PATH.

~~~powershell
$script = curl.exe -fsSL https://raw.githubusercontent.com/itscherryade/wio/main/install.ps1; if ($LASTEXITCODE -eq 0) { & ([scriptblock]::Create($script -join [Environment]::NewLine)) }
~~~

### Linux and macOS

**v0.2.0 ships for Windows and Linux only.** On macOS, build from source for protocol v2 or pin the installer to v0.1.0 for protocol v1. Both ends must use the same protocol.

~~~bash
curl -fsSL https://raw.githubusercontent.com/itscherryade/wio/main/install.sh | WIO_VERSION=v0.1.0 bash
~~~

Linux supports x86-64 and ARM64. macOS requires Apple silicon and macOS 15 or later. Run the command in a native ARM64 shell.

```bash
curl -fsSL https://raw.githubusercontent.com/itscherryade/wio/main/install.sh | bash
```

Review [install.sh](install.sh) or [install.ps1](install.ps1) before running remote code. Rerun the script to upgrade or set `WIO_VERSION` to a published tag to pin a version. The [release binaries](https://github.com/itscherryade/wio/releases/latest) are unsigned. The [checksums](https://github.com/itscherryade/wio/releases/latest/download/SHA256SUMS.txt) come from the same release.

## Bring up a board

1. Connect the USB–UART adapter. For a three-wire console, match the board’s I/O voltage, cross TX and RX, and connect ground. Windows asserts DTR and RTS by default. Check the schematic before wiring those lines because they can reset the board or change its boot mode.
2. Open a new terminal. Run `wio --version` to check the installation, then `wio --list` to find the adapter.
3. Open the port before resetting the target. Replace the example name with the device you found.

| Platform | Open the debug UART |
| --- | --- |
| Windows | `wio COM3` |
| Linux | `wio /dev/ttyUSB0` or `wio /dev/ttyACM0` |
| macOS | `wio /dev/cu.usbserial-1234` |

Reset the board and look for bootloader or kernel output. The defaults are **115200 8N1**, no flow control, local echo off and automatic reconnect. Press **Ctrl-T** then **q** to exit.

### Choose a connection interactively

Run `wio` without a target. On Windows, use **↑/↓** and **Enter** to open a COM port, connect to a TCP host or share a port on localhost. Press **R** to rescan or **Esc** to cancel. On Linux and macOS, enter a device number, path or TCP URI. For redirected input, supply the target explicitly.

### Match the board’s serial settings

| Target configuration | Command |
| --- | --- |
| 1.5 Mbaud debug UART, adapter support required | `wio /dev/ttyUSB0 -b 1500000` |
| 921600 baud with RTS/CTS | `wio COM3 -b 921600 -f hard` |
| 9600 baud, 7E1 | `wio /dev/cu.usbserial-1234 -b 9600 -d 7 -p even` |
| One connection attempt, exit on disconnect | `wio COM3 -n` |

The same flags work across platforms. Baud rates depend on the adapter and driver. See the [command reference](docs/cli.md#serial-settings) for framing and flow control.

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

## Start with saved settings

Run `wio` without arguments to create [settings.json](examples/settings.json) at `~/.config/wio/settings.json` and open the picker. Existing files are left untouched. On Linux and macOS, automatic creation requires user-owned directories without group or public write access. Edit the file to save your settings. Picker choices apply only to the current session.

`server` opens a serial device and listens for connections. `remote` connects to that listener. These are editable profile names. The example uses Windows and loopback.

```json
{
  "profiles": {
    "server": {
      "target": "COM3", "baudrate": 115200, "databits": 8,
      "parity": "none", "stopbits": 1, "flow": "none",
      "ip": "127.0.0.1", "port": 5000, "tls": true
    },
    "remote": { "ip": "127.0.0.1", "port": 5000, "tls": true }
  }
}
```

Replace `COM3` with your device. Run `wio --profile server`, then `wio --profile remote` in another terminal. To start the server automatically, add `"autoStart": "server",` just before `"profiles"`. Add more named profiles for other ports and run one process per profile. Use both ip and port for networking. With a serial target, ip selects the local address to bind. Without a target, ip selects the bridge to connect to. Use an IPv4 or unbracketed IPv6 address and an integer port from 1 to 65535. Omit both fields for local serial access. Optional fields include `reconnect` (default true), `localEcho` (default false), and `keyFile` (absolute path with `tls` enabled). Use forward slashes or escaped backslashes for Windows paths. For example, add `"keyFile": "C:/Users/sam/.ssh/wio/bridge.key"` for an existing shared key. Omit the field to use the default under `~/.ssh/wio/`. Keep key material outside the JSON file. The TLS transport uses a binary shared key, not an X.509 certificate.

Use `wio --settings FILE --profile NAME` to select another file. Explicit device and TCP commands bypass saved settings. Files support up to 32 profiles and 64 KiB. Use literal text with escaped quotes, slashes or backslashes. The v0.1.0 binaries predate profiles and protocol v2. Build from source until the next release.

### Run a bridge at boot

Follow [Run a serial bridge at boot](docs/services.md) for Windows Services, systemd and macOS launchd. For Windows, run the curl script with `-ServiceProfile server` from elevated PowerShell 7.3 or later after configuring the server profile. Each service selects one named profile from a machine-wide settings file. It can run before login and reconnect when the adapter returns.

## Session controls

Hold Shift and type MAV to send uppercase MAV. Arrow keys and other shortcuts send the byte sequences produced by your terminal. Ctrl-C goes to the target. In Windows Terminal, select text and use Ctrl-Shift-C to copy or Ctrl-Shift-V to paste. On macOS use Command-C and Command-V. Pasted newlines can execute shell commands immediately. Use redirected input for binary data containing Ctrl-T.

Press **Ctrl-T**, then the command key. Only the host controls the physical serial port.

| Key | Action |
| --- | --- |
| `?` / `q` | Show shortcuts / exit |
| `e` | Toggle local echo |
| `u` | List the host and connected clients as `username@hostname` |
| `b` | Send a serial BREAK (250 ms on Windows) |
| `d` / `r` | Windows only. Toggle DTR / RTS. Hardware flow control reserves RTS. |
| `m` | Windows only. Report CTS, DSR, DCD and RI |
| **Ctrl-T** | Send a literal Ctrl-T to the target |

## Share a lab UART over TCP

One host opens the serial port exclusively. Configure baud rate and flow control there. Up to eight clients can read and write the same console, including an already authenticated shell. Coordinate input during autoboot. Closing the host disconnects every client.

Use matching protocol v2 builds on both ends. The v0.1.0 release uses protocol v1. **TCP is plaintext and unauthenticated by default.** Anyone who can reach a plaintext listener can read and write the UART. Use `--tls` on both ends for encrypted traffic. There is no automatic downgrade. Preview 2, raw TCP and RFC 2217 clients are incompatible.

```mermaid
graph LR
    device(["Target UART"])
    subgraph host["Serial host"]
        port["USB–UART"]
        bridge["wio bridge<br/>TCP port 5000"]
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

### Share on one computer

In one terminal, start the host with a loopback address. Substitute your serial device for `COM3`.

```sh
wio COM3 -S inet:127.0.0.1:5000
```

Open another terminal under the same account. This loopback example uses plaintext.

```sh
wio tcp://127.0.0.1:5000
```

### Host a UART on the lab network

Run `wio --list` on the machine with the adapter. Choose one host command and replace `192.168.1.100` with that machine's LAN address. Restrict the firewall to trusted workstations. The short form `inet:5000` listens on all IPv4 interfaces.

| Host | Example at 115200 8N1 |
| --- | --- |
| Linux | `wio /dev/ttyUSB0 --tls -S inet:192.168.1.100:5000` |
| macOS | `wio /dev/cu.usbserial-1234 --tls -S inet:192.168.1.100:5000` |
| Windows | `wio COM3 --tls -S inet:192.168.1.100:5000` |

For a 1.5 Mbaud UART, add `-b 1500000` on the host. Keep the host running.

### Join from another workstation

For a trusted isolated network, omit `--tls` on the host and run `wio tcp://192.168.1.100:5000` on the client. The encrypted examples below use the shared key.

When using `--tls`, the host generates a 32-byte key at `%USERPROFILE%\.ssh\wio\bridge.key` on Windows or `~/.ssh/wio/bridge.key` on Linux and macOS. Transfer that file privately to the client as `lab.key` in the user’s home directory. Keep the file binary and restrict access to its owner.

**Linux or macOS client**

```bash
chmod 600 "$HOME/lab.key"
WIO_KEY_FILE="$HOME/lab.key" wio --tls tcp://192.168.1.100:5000
```

**Windows client in PowerShell**

```powershell
$env:WIO_KEY_FILE = "$HOME\lab.key"
wio --tls tcp://192.168.1.100:5000
```

`WIO_KEY_FILE` overrides the default for hosts and clients. It must point to an existing file using an absolute path. The PowerShell setting persists in that shell. Run `Remove-Item Env:WIO_KEY_FILE` to restore the default.

Anyone with the key can operate the console or impersonate the host. To revoke access, stop the bridge, replace the key and distribute the replacement only to trusted users.

### Session status

Interactive sessions reserve the last terminal row for status. Console output scrolls above it, including after a resize. The first client should see `TCP 1/8`. Connect a second client and check that both show `TCP 2/8`. The host is excluded from the count.

```text
 TCP 3/8  |  TLS 1.3  |  lee@lab sending  |  sam@desk  |  Ctrl-T ?
```

The status row highlights another writer for two seconds. On the host and clients, matching device echoes of client input keep their color after the alert clears. The tag [3 sam@lab] identifies the sending slot and its reported username and hostname. Tags appear only in interactive displays. Each of the eight client slots uses a different full-row background for plain console lines. Complex prompts and cursor controls can limit the fill. Colors follow the slot and may change on reconnect. Matching is best effort within 1.5 seconds. Delayed, edited or interleaved echoes may miss the highlight. It does not lock input. Names are self-reported labels, not proof of identity. Press **Ctrl-T** then **u** to list sessions. The alert contains no keystrokes, but the target may echo input to everyone. With redirected output, status goes to stderr and stdout carries device data.

## Troubleshooting

| Symptom | Check |
| --- | --- |
| `wio` command not found | Restart the terminal. For script installs, check that PATH includes `%LOCALAPPDATA%\wio\bin` on Windows or `~/.local/bin` on Linux and macOS. |
| Serial port busy | Close competing monitors. To share an active bridge, connect to its TCP address. |
| TCP connection refused | Verify the host is running and bound to its LAN address. A listener on `127.0.0.1` accepts local clients only. |
| TLS setup or handshake fails | Verify both endpoints use the same 32-byte key and compatible wio releases. Check file ownership and mode `0600` on Linux and macOS. |
| No output after reset | Verify UART selection, common ground, crossed TX/RX and adapter voltage. |
| Corruption begins at a boot stage boundary | Compare the bootloader and kernel baud rates. Reconnect with the speed used by the next stage. |
| RX works but commands never reach the target | Check the adapter TX path and whether RTS/CTS was enabled on a three-wire link. |

## Build from source

For Windows, follow the [Visual Studio build instructions](CONTRIBUTING.md#build-from-source). On Linux and macOS, run these commands from a checkout with CMake 3.22+, a C compiler and Python 3. The build fetches a checksum-pinned Mbed TLS archive.

```bash
cmake -S . -B build/unix -DCMAKE_BUILD_TYPE=Release
cmake --build build/unix --parallel
cmake --install build/unix --prefix "$HOME/.local"
export PATH="$HOME/.local/bin:$PATH"
```

---

For profile filters and log file requirements in the retained Meson build, see the [upstream commands and configuration notes](CONTRIBUTING.md#upstream-compatibility).

[Contributing](CONTRIBUTING.md) · [Security policy](SECURITY.md) · [Software metadata](codemeta.json)

Based on [tio](https://github.com/tio/tio/commit/6fb3a64) · [Authors](AUTHORS) · [GPL-2.0-or-later](COPYING)
