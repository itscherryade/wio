# wio — Windows tio

**wio** is a native Windows serial terminal for reading boot logs, working with embedded boards and talking to devices through USB serial adapters. Give it a COM port from Device Manager and it opens a two-way console.

This source fork of [tio](https://github.com/tio/tio) shares tio's serial defaults and value parsers. We compile them with a Win32 console and serial backend into one x64 executable. No MSYS2, WSL, .NET or separate tio installation is needed to run it.

## Your first serial session

You'll install wio, find your device and open a console. You need x64 Windows, PowerShell and a serial device with its Windows driver installed. You can verify the installation without a device.

### 1. Install wio

1. Open [GitHub Releases](https://github.com/itscherryade/wio/releases). Pick a version and download **wio-setup-x64.exe** and **SHA256SUMS.txt** from its assets. Preview builds are for testing.
2. The installer is unsigned. In your downloads folder run `Get-FileHash .\wio-setup-x64.exe -Algorithm SHA256`. Compare the complete hash with the installer line in SHA256SUMS.txt. If they differ, stop and download the files again.
3. Run `wio-setup-x64.exe`. Setup installs for your account in `%LOCALAPPDATA%\Programs\wio` and adds that folder to your user PATH. No administrator access is needed.
4. Close all Windows Terminal windows and open a new PowerShell window. From any directory run

```powershell
wio --version
wio --help
```

Look for a version line beginning with `wio` and a list of commands. If PowerShell cannot find it, see [Troubleshooting](#troubleshooting).

### 2. Find your port

Run this once before connecting your adapter and again after plugging it in.

```powershell
wio --list
```

The new name is usually your device. For example, if the second list adds `COM12`, use that name below. You can confirm it under **Device Manager → Ports (COM & LPT)**.

### 3. Connect and exit

Opening a port asserts DTR and RTS, which can reset some boards. Close any other terminal using the same port. For a device configured for 115200 baud and 8N1, run

```powershell
wio COM12
```

Expect `Connected to COM12 at 115200 baud`. You may see boot messages. A quiet device can stay silent until it has data to send. Press **Ctrl-T**, release it, then press **?** to see local commands. Press **Ctrl-T**, then **q** to return to PowerShell.

## Install, update or remove wio

- **Verify a download.** From your downloads folder, run `Get-FileHash .\wio-setup-x64.exe -Algorithm SHA256` and compare the entire hash with the checksum file.
- **Use a portable copy.** Download and extract the `wio-x64-*.zip` and run `.\wio.exe --version` from its folder. This leaves PATH unchanged.
- **Update.** Close running wio sessions and run the newer installer. Reopen your terminal.
- **Uninstall.** In Windows Settings, open **Apps → Installed apps**, find **wio** and select **Uninstall**. Setup removes the PATH entry it added. Reopen your terminal.

## Troubleshooting

| Symptom | What to check |
| --- | --- |
| PowerShell cannot find wio | Try `& "$env:LOCALAPPDATA\Programs\wio\wio.exe" --version`. If it works, restart the terminal host, including VS Code if applicable. Check `Get-Command wio -All` for an earlier copy or alias. |
| No ports appear | Check Device Manager, the USB driver and whether the cable carries data. |
| Cannot open the port | Confirm the COM number and close other serial monitors. Use `wio -n COM12` for a single attempt. Ctrl-C stops the initial wait. |
| Garbled output | Match the device's baud rate, data bits, parity and stop bits. Try `wio COM12 -b 9600` only if the device uses 9600 baud. |
| Typing looks invisible or doubled | Ctrl-T then e toggles local echo. Leave it off if the device already echoes input. |

## Serial over TCP

### Can two terminals open the same RS-232 device?

RS-232 connects two physical endpoints. Windows gives one process exclusive access to the COM port. If one terminal is running `wio COM3`, another direct open of COM3 fails or waits for the port to become available. Separate COM ports can run independent sessions.

For several viewers, let one wio process own COM3. It copies the device's output to every connected client. All writers share one input stream and one device state.

```mermaid
flowchart LR
    device["RS-232 device"] <-->|"One cable"| port["COM3"]
    port <-->|"Exclusive access"| host["wio bridge"]
    host <-->|"TCP"| first["Terminal A"]
    host <-->|"TCP"| second["Terminal B"]
    host <-->|"TCP"| more["Terminals C through H"]
```

### Share a console on this computer

Close any direct session first. In one PowerShell window run

```powershell
wio COM3 --socket inet:127.0.0.1:5000
```

Leave that window open. In each additional PowerShell window run

```powershell
wio -n tcp://127.0.0.1:5000
```

Only local clients can reach this listener. Each sees the same device output. The ninth connection is closed until a client leaves and a new connection is made. Use Ctrl-T then q to leave one client. Quitting the bridge disconnects everyone.

**Choose one person to type.** Every client can write. Commands can interleave and the device may echo a command to every viewer. A login, prompt or reset affects the shared device. All viewers share the same device login.

### Connect with upstream tio on Linux

In an interactive Linux terminal with `socat` and `tio` installed, create a private pseudo-terminal on each client. Replace the host address with the address of a reachable bridge. Use a separate temporary directory for each session.

```sh
session=$(mktemp -d)
socat "PTY,link=$session/serial,raw,echo=0,wait-slave" TCP:192.168.1.100:5000 &
bridge=$!
while [ ! -e "$session/serial" ] && kill -0 "$bridge" 2>/dev/null; do sleep 0.1; done
tio -n "$session/serial"
wait "$bridge"
rmdir "$session"
```

The pseudo-terminal adapts raw bytes for tio. Configure the physical baud rate and control lines at the Windows host. Use a trusted connection because this transport has no authentication or encryption.

### Share across a trusted network

To connect across a trusted network, run the first command on the computer with the serial adapter. Replace the example address in the second command with that computer's address.

```powershell
wio COM3 -b 9600 -S inet:5000
wio tcp://192.168.1.100:5000
```

**The short forms `inet:5000` and `inet6:5000` listen on all IPv4 or IPv6 interfaces respectively.** Raw TCP has no authentication or encryption. Anyone who can reach the listener can read and write the device. Use a loopback bind or restrict access with firewall rules. For IPv6 loopback use `inet6:[::1]:5000` and `tcp://[::1]:5000`.

Up to eight clients share one COM port. Every client receives serial output. Input from different clients can interleave. Slow clients may be disconnected to keep the console responsive. Closing the COM session closes its clients.

Set baud rate, flow and parity on the COM host. The client carries raw bytes without Telnet or RFC 2217 negotiation. Ctrl-T then q or e works locally. Use `-n` to disable retries. Redirected client input sends a TCP half-close at EOF and continues reading until the peer closes. A persistent serial bridge does not frame requests or promise a reply after EOF.

## Serial settings

The defaults are **115200 baud, 8 data bits, no parity, 1 stop bit (8N1)**, no flow control, local echo off and reconnect enabled. Override only the settings your device requires.

| Goal | Command |
| --- | --- |
| Change only the baud rate | `wio COM12 -b 9600` |
| Use 7E1 | `wio -d 7 -p even COM12` |
| Enable RTS/CTS or XON/XOFF | `wio COM12 -f hard` or `wio COM12 -f soft` |
| Enable local echo | `wio -e COM12` |
| Exit if the port is unavailable or a read fails | `wio -n COM12` |

COM names are case insensitive. Both `COM101` and `\\.\COM101` work. Opening the port asserts DTR and RTS by default, which can reset some boards. Hardware flow control gives the driver control of RTS.

## In a session

Press **Ctrl-T**, release it, then press a command key.

| Key | Action |
| --- | --- |
| `?` | Show commands |
| `q` | Quit |
| `e` | Toggle local echo |
| `b` | Send a 250 ms break |
| `d` or `r` | Toggle DTR or RTS |
| `m` | Read CTS, DSR, DCD and RI |
| Ctrl-T | Send a literal Ctrl-T |

Redirected input bypasses command handling. Status messages go to stderr. A failed write ends the session to avoid replaying partially transmitted data.

## Build from source

Install Visual Studio 2022 Build Tools with **Desktop development with C++** and a Windows SDK. In PowerShell at the repository root, run

```powershell
.\build.ps1 -Test
.\wio.exe --list
.\wio.exe COM12
```

## How wio works

Windows opens the COM port exclusively. A TCP bridge lets multiple clients share the same connection and its serial settings. A TCP client can run without a local adapter. Upstream profiles, Lua scripts, logging, timestamps, file transfers and RS-485 settings are not implemented in wio. The [upstream README](README.upstream.md) describes the original Unix build.

The test suite checks configuration, argument handling and binary transfers over a duplex named pipe, plus IPv4 and IPv6 loopback transfers. To verify a physical loopback adapter, leave echo off and confirm each typed character returns once. Disconnect and reconnect the adapter to check recovery. Hardware flow control and modem lines require a compatible peer.

## Source and license

Based on [tio commit 6fb3a64](https://github.com/tio/tio/commit/6fb3a64). See [AUTHORS](AUTHORS) and the [GNU GPL](LICENSE). The Windows entry point is in [src/windows.c](src/windows.c) and shared options are in [src/options.c](src/options.c).

wio is free software under the GNU General Public License, version 2 or later, without warranty. See the [full GPLv2 text](COPYING). For binary releases, include LICENSE and COPYING and provide the matching complete source tree, including build scripts, alongside the executable for the same recipients.

Run `.\package.ps1` from a Git checkout to build and test the committed HEAD. The local ZIP under build includes the executable, notices, commit ID and matching source.zip. The script does not publish anything.

## Static analysis

Run `.\build.ps1 -Analyze -Test` to scan the native Windows sources with MSVC. GitHub Actions runs this on pull requests, pushes to main and weekly. Project warnings fail the build. Download the `wio-msvc-analysis` SARIF artifact from the workflow run within 14 days.

CodeQL checks both the Windows and upstream Linux builds on public repositories. For a private repository with GitHub Code Security enabled, set the Actions variable `CODE_SECURITY_ENABLED` to `true` to run it too.

For private reporting, supported builds and safe network use, see the [security policy](SECURITY.md).

## Publish a Windows build

The repository owner opens [Windows packages](https://github.com/itscherryade/wio/actions/workflows/windows-package.yml) and selects **Run workflow** on main. Leave the tag blank for test artifacts only. For a release, enter an unused tag such as `v0.1.0-preview.2` for a prerelease or `v0.1.0` for a stable release.

Check the revision, installer tests and hashes. Select **Review deployments** for **release-approval** to authorize publication. The job refuses to publish if main moved during review. Run it again on the new revision in that case.
