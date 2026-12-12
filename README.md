# wio

A serial terminal for **Windows x64**. Read boot logs, talk to a device over USB or RS-232, or share a serial console over TCP from PowerShell.

**[Download the Windows installer (.exe)](https://github.com/itscherryade/wio/releases/download/v0.1.0-preview.2/wio-setup-x64.exe)** · [Portable version (.exe)](https://github.com/itscherryade/wio/releases/download/v0.1.0-preview.2/wio.exe)

Windows x64 · [0.1.0 Preview 2](https://github.com/itscherryade/wio/releases/tag/v0.1.0-preview.2) · [SHA-256 checksums](https://github.com/itscherryade/wio/releases/download/v0.1.0-preview.2/SHA256SUMS.txt)

## Install

1. Click **Download the Windows installer** above. Open your Downloads folder and double-click `wio-setup-x64.exe`. This preview is unsigned, so Windows may show a warning.
2. Follow the prompts. Setup adds `wio` to your user PATH without requiring administrator access.
3. Close your terminal windows. Open **PowerShell** from the Start menu, type `wio --version` and press **Enter**. You should see a line starting with `wio`.

**Using the portable version?** Open PowerShell in the folder containing `wio.exe` and use `.\wio.exe` instead of `wio` in the examples below.

## Your first connection

### 1. Find your device

Windows gives each serial port a name like `COM3`. Run this command in PowerShell before plugging in your USB serial adapter, then run it again after you plug it in.

```powershell
wio --list
```

For example, if you saw only `COM1` before and now see the list below, your adapter is `COM3`.

```text
COM1
COM3
```

Use your own port name in place of `COM3` from here on.

### 2. Open the port

Check your device manual for the **baud rate** (connection speed). If it says **115200, 8N1**, use the defaults. Opening the port can reset some boards.

```powershell
wio COM3
```

You should see this message from wio.

```text
Connected to COM3 at 115200 baud
```

This means Windows opened the port. The device may still be silent, especially if it only sends messages during startup.

### 3. Read or send a message

While wio is connected, **what you type goes to the device**. If you’re watching boot messages, just leave the window open. If the device has a command prompt, follow its manual.

For example, a board that supports a `help` command might show this after you type `help` and press **Enter**.

```text
board> help
Available commands: help, status, version
board>
```

The prompt and reply come from the board. Other devices have different commands. To see **wio’s own help** at any time, press **Ctrl-T**, release it, then press **?**.

### 4. Return to PowerShell

Press **Ctrl-T**, release it, then press lowercase **q**. Once the PowerShell prompt returns, you can run another `wio` command.

## Match your device settings

In **8N1**, the first number means 8 data bits, **N** means no parity, and the last number means 1 stop bit. wio defaults to 115200 baud, 8N1, no flow control and automatic reconnection. Only specify what changes.

| If the manual says… | Run in PowerShell |
| --- | --- |
| 115200, 8N1 | `wio COM3` |
| 9600, 8N1 | `wio COM3 -b 9600` |
| 9600, 7E1 (even parity) | `wio COM3 -b 9600 -d 7 -p even` |
| 19200, 8N2 (two stop bits) | `wio COM3 -b 19200 -s 2` |
| 115200, 8N1, RTS/CTS | `wio COM3 -f hard` |

For a single connection attempt, use `wio COM3 -n`. To see all available options, run `wio --help`.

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
