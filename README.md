# wio

A serial terminal for **Windows x64**. Read boot logs, talk to a device over USB or RS-232, or share a serial console over TCP from PowerShell.

**[Download the Windows installer (.exe)](https://github.com/itscherryade/wio/releases/download/v0.1.0-preview.2/wio-setup-x64.exe)** · [Portable version (.exe)](https://github.com/itscherryade/wio/releases/download/v0.1.0-preview.2/wio.exe)

Windows x64 · [0.1.0 Preview 2](https://github.com/itscherryade/wio/releases/tag/v0.1.0-preview.2) · [SHA-256 checksums](https://github.com/itscherryade/wio/releases/download/v0.1.0-preview.2/SHA256SUMS.txt)

## Install

1. Click **Download the Windows installer** above. Open your Downloads folder and double-click `wio-setup-x64.exe`. This preview is unsigned, so Windows may show a warning.
2. Follow the prompts. Setup adds `wio` to your user PATH without requiring administrator access.
3. Close your terminal windows. Open **PowerShell** from the Start menu, type `wio --version` and press **Enter**. You should see a line starting with `wio`.

**Using the portable version?** Open PowerShell in the folder containing `wio.exe` and use `.\wio.exe` instead of `wio` in the examples below.

## Connect to a device

Run this command before and after plugging in your USB serial adapter. The port that appears in the second list is usually the one you want.

```powershell
wio --list
```

If your device appears as `COM3`, open it with the command below. Substitute your own port name throughout this guide. Opening a port can reset some boards.

```powershell
wio COM3
```

Look for `Connected to COM3 at 115200 baud`. Some devices only send text during startup or in response to a command.

Check the serial settings in your device manual. If it specifies **9600 baud, 8N1**, only the speed needs to change. Quit the current session and reconnect with `wio COM3 -b 9600`.

**To quit, press Ctrl-T, release it, then press q.** For session help, press **Ctrl-T** then **?**.

## Common commands

The defaults are **115200 baud, 8N1** (8 data bits, no parity, 1 stop bit), no flow control, local echo off and automatic reconnection.

| Goal | Command |
| --- | --- |
| Connect at 9600 baud | `wio COM3 -b 9600` |
| Use 7 data bits and even parity | `wio COM3 -d 7 -p even` |
| Enable hardware flow control | `wio COM3 -f hard` |
| Show what you type | `wio COM3 -e` |
| Try once without reconnecting | `wio COM3 -n` |
| List all options | `wio --help` |

### While connected

Press **Ctrl-T**, release it, then press the key below.

| Key | Action |
| --- | --- |
| `?` | Show session shortcuts |
| `e` | Toggle local echo without reconnecting |
| `m` | Show modem signal states on a direct COM connection |
| **Ctrl-T** | Send a literal Ctrl-T to the device |
| `q` | Quit and return to PowerShell |

## Share one serial port

Windows lets one program open a COM port at a time. The wio bridge shares that connection with **up to eight TCP clients**. Everyone sees the same device output. Take turns typing so commands don’t overlap.

```mermaid
graph LR
    device(["RS-232 device"])
    subgraph host["Windows host"]
        port["COM3"]
        bridge["wio bridge<br/>TCP port 5000"]
        port <--> bridge
    end
    subgraph clients["Up to 8 TCP clients"]
        one["PowerShell A"]
        two["PowerShell B"]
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

Close any direct session first. Start the bridge in one PowerShell window and leave it open.

```powershell
wio COM3 --socket inet:127.0.0.1:5000
```

Run this in each additional window on the same computer.

```powershell
wio tcp://127.0.0.1:5000
```

<details>
<summary>Connect from another computer</summary>

**Raw TCP has no authentication or encryption.** Anyone who can reach the listener can control the device. Use a trusted network and restrict access with your firewall.

Replace `192.168.1.100` with the host’s local IP address in both commands.

| Computer | Command |
| --- | --- |
| Host with the serial adapter | `wio COM3 -S inet:192.168.1.100:5000` |
| Remote client | `wio tcp://192.168.1.100:5000` |

Set baud rate and other serial options on the host. Closing the bridge disconnects all clients.

</details>

## Troubleshooting

| Problem | What to try |
| --- | --- |
| PowerShell can’t find wio | Close all terminal windows and reopen PowerShell. Run `Get-Command wio` to check the installed path. |
| No ports listed | Check **Device Manager → Ports (COM & LPT)**, the driver and the USB data cable. |
| Port busy | Close other serial monitors. Press **Ctrl-C** to stop waiting. |
| Garbled text | Match the device’s baud rate, data bits and parity. |
| Missing or doubled keystrokes | Press **Ctrl-T** then **e** to toggle local echo. |

---

Based on [tio](https://github.com/tio/tio/commit/6fb3a64) · [Authors](AUTHORS) · [GPL-2.0-or-later](COPYING)
