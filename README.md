# wio — Serial terminal for Windows, Linux and macOS

**wio** is a cross-platform serial terminal based on [tio](https://github.com/tio/tio) for embedded Linux bring-up. Open a Windows COM port or a Linux or macOS TTY to capture U-Boot output, follow kernel startup and reach the serial login prompt.

Share a UART with up to eight clients over TCP with optional TLS 1.3. A [multi-port server](#share-multiple-serial-ports-from-one-server) can expose several adapters, each on its own TCP port.

[Install wio](#install-from-the-shell) · [Open a serial port](#bring-up-a-board) · [Share a UART over TCP](#share-a-lab-uart-over-tcp) · [Command reference](docs/cli.md) · [Troubleshooting](#troubleshooting)

## Install from the shell

Install wio on the computer attached to the board and on any remote workstations. The scripts download the latest stable binary, verify its SHA-256 checksum and add wio to your user PATH.

### Windows x64

Run in PowerShell. The script installs the Windows runtime and updates your PATH.

~~~powershell
$script = curl.exe -fsSL https://raw.githubusercontent.com/itscherryade/wio/main/install.ps1; if ($LASTEXITCODE -eq 0) { & ([scriptblock]::Create($script -join [Environment]::NewLine)) }
~~~

### Linux and macOS

Linux supports x86-64 and ARM64. macOS requires Apple silicon and macOS 15 or later. Run the command in a native ARM64 shell. Releases cross-compile the Apple silicon executable on Linux and verify its architecture and ad hoc signature. Native Mac tests run weekly and on demand.

```bash
curl -fsSL https://raw.githubusercontent.com/itscherryade/wio/main/install.sh | bash
```

Review [install.sh](install.sh) or [install.ps1](install.ps1) before running remote code. Rerun the script to upgrade or set `WIO_VERSION` to a published tag to pin a version. The [release binaries](https://github.com/itscherryade/wio/releases/latest) are unsigned. The [checksums](https://github.com/itscherryade/wio/releases/latest/download/SHA256SUMS.txt) come from the same release.

### Update wio

```sh
wio update --check
wio update
```

The first command compares the executable with the latest stable release without installing anything. The second replaces the copy you ran only if the checksums differ. This can switch a preview or custom build back to stable. If `wio -h` does not list `update`, rerun the installer above once a release with the updater is available.

wio verifies the download against the release SHA-256 manifest and runs `--version` before replacement. Settings, keys and PATH stay unchanged. Restart active sessions to use the new binary. On Windows the previous executable is saved as `wio.exe.previous`. Update service installations separately during maintenance.

## Bring up a board

Run `wio -h` or `wio --help` for options grouped by task. Use `wio --no-color -h` for plain headings. Redirected help is always plain text.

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

## Session controls

Ctrl-C goes to the target. In Windows Terminal, select text and use Ctrl-Shift-C to copy or Ctrl-Shift-V to paste. On macOS use Command-C and Command-V. Pasted newlines can execute shell commands immediately. Use redirected input for binary data containing Ctrl-T.

Press **Ctrl-T**, then the command key. Only the host controls the physical serial port.

| Key | Action |
| --- | --- |
| `?` / `q` | Show shortcuts / exit |
| `e` | Toggle local echo and show its new state |
| `u` | List the host and connected clients as `username@hostname` |
| `b` | Local serial only. Send a BREAK (250 ms on Windows) |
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

Ask the host operator for the server address, port and TLS key. Replace `192.168.1.100:5000` below with their endpoint. You do not need a local serial adapter.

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

Interactive sessions reserve the last terminal row for status. Console output starts below the connection message and scrolls above the status row. The row refreshes after clears and resizes. During a remote cursor save, updates wait for the corresponding restore. `--no-color` uses reverse video to separate status from serial output. The first client should see `TCP 1/8`. Connect a second client and check that both show `TCP 2/8`. The host is excluded from the count.

```text
 TCP 3/8 | TLS 1.3 | [3 lee@lab] sending | sam@desk | Ctrl-T ?
```

The status row shows the active writer for two seconds. Sender labels such as `[3 sam@lab]` stay in the status row so they never change how the shell wraps commands. Only echoed characters get the sender’s color. Matching is best effort for delayed echoes, edits and simultaneous input. Names are self-reported. All clients can type at once.

Use `-e` for devices that do not echo. In an interactive TCP client, wio displays your input immediately and skips matching device echoes attributed to you for up to 1.5 seconds. Captured logs retain the original received bytes.

With redirected output, stdout carries device bytes and stderr carries status messages.

Use `wio --profile remote --no-color` to keep sender labels without highlighting. Add `--no-tags` to hide slot numbers too. The session count and active writer remain visible. Save `"color": false` or `"senderTags": false` in a profile to change its defaults. The switches `--color` and `--tags` restore them for one session. Both spellings of `--colour` and `--no-colour` work.

### Capture serial output

In v0.3.1, run `wio --profile remote --log boot.log` to append received bytes to a local file. To save that choice, add `"logFile": "boot.log"` inside the profile in `settings.json`. Use `--no-log` to skip capture for one session. Logging defaults to off.

Logs include device echoes and decrypted TLS output, so keep them private. They exclude wio colors, labels and status messages. Use a distinct absolute path per server entry for services. Choose an existing directory and a regular file path without a symlink at the end. On Windows, choose a path on a drive such as `C:/Logs/boot.log`. On Linux and macOS, existing files must be owned by the user and private (mode `0600`).

## Start with saved settings

Run `wio` without arguments to create [settings.json](examples/settings.json) at `~/.config/wio/settings.json` and open the picker. Existing files are left untouched. On Linux and macOS, automatic creation requires user-owned directories without group or public write access. Edit the file to save your settings. Picker choices apply only to the current session.

`server` opens a serial device and listens for connections. `remote` connects to that listener. These are editable profile names. The example uses Windows and loopback.

```json
{
  "profiles": {
    "server": {
      "target": "COM3",
      "baudrate": 115200,
      "databits": 8,
      "parity": "none",
      "stopbits": 1,
      "flow": "none",
      "ip": "127.0.0.1",
      "port": 5000,
      "tls": true,
      "color": true,
      "senderTags": true
    },
    "remote": {
      "ip": "127.0.0.1",
      "port": 5000,
      "tls": true,
      "color": true,
      "senderTags": true
    }
  }
}
```

Replace `COM3` with your device. Run `wio --profile server`, then `wio --profile remote` in another terminal. To start the server automatically, add `"autoStart": "server",` just before `"profiles"`. For a local serial session, omit `ip` and `port`. See [saved profiles](docs/cli.md#saved-profiles) for key paths, reconnect options and file limits.

### Share multiple serial ports from one server

Multi-port profiles require wio v0.3.0 or later. Check for `--server` in `wio --help`. Save this [two-port example](examples/multi-port.json) in `~/.config/wio/settings.json` and replace the device names with yours.

```json
{
  "profiles": {
    "server": [
      {
        "target": "COM3",
        "baudrate": 115200,
        "ip": "127.0.0.1",
        "port": 5000,
        "tls": true
      },
      {
        "target": "COM4",
        "baudrate": 9600,
        "ip": "127.0.0.1",
        "port": 5001,
        "tls": true
      }
    ],
    "remote": {
      "ip": "127.0.0.1",
      "port": 5000,
      "tls": true,
      "color": true,
      "senderTags": true
    },
    "remote2": {
      "ip": "127.0.0.1",
      "port": 5001,
      "tls": true,
      "color": true,
      "senderTags": true
    }
  }
}
```

1. Start `wio --server` on the computer with both adapters. Leave that terminal open.
2. In another terminal, run `wio --profile remote` for COM3. Use `wio --profile remote2` for COM4.
3. Press **Ctrl-T**, then **q** to leave one client. Press **Ctrl-C** in the server terminal to stop both bridges.

Each TCP port carries one independent UART and supports up to eight clients. The example uses TLS on loopback. For LAN access, use the server's LAN address in both sets of profiles and [share the key privately](#join-from-another-workstation).

### Run a bridge at boot

Follow [Run a serial bridge at boot](docs/services.md) for Windows Services, systemd and macOS launchd. For Windows, run the curl script with `-ServiceProfile server` from elevated PowerShell 7.3 or later after configuring the server profile. Each service selects one named profile, which can contain several bridges. It can run before login and reconnect when the adapter returns.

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

If Linux goes silent after U-Boot, [trace the console handoff](docs/bring-up.md).

## Build from source

For Windows, follow the [Visual Studio build instructions](CONTRIBUTING.md#build-from-source). On Linux and macOS, run these commands from a checkout with CMake 3.22+, a C compiler and Python 3. The build fetches a checksum-pinned Mbed TLS archive.

```bash
cmake -S . -B build/unix -DCMAKE_BUILD_TYPE=Release
cmake --build build/unix --parallel
cmake --install build/unix --prefix "$HOME/.local"
export PATH="$HOME/.local/bin:$PATH"
```

---

[Contributing](CONTRIBUTING.md) · [Security policy](SECURITY.md) · [Software metadata](codemeta.json)

## License and credits

wio is a fork of [tio](https://github.com/tio/tio/commit/6fb3a64ba234cc255f9637ba938cf0c01e132e4a) distributed under [GPL-2.0-or-later](COPYING). The [copyright notice](LICENSE) and [credits](AUTHORS) cover wio and upstream tio. Each release includes matching source in `source.zip`.
