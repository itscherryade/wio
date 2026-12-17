# wio command reference

[wio](../README.md) is a serial terminal for Windows, Linux and macOS. A local session opens one serial device. A host also listens for TCP connections. A client connects to the host without opening a local serial port.

## Update the running copy

| Command | Behavior |
| --- | --- |
| `wio update --check` | Fetch the stable checksum manifest and report whether the executable matches. |
| `wio update` | Download, verify and install the stable binary if it differs. |

Both commands skip profile loading and return zero on success, including when the installed build differs during a check. An error returns a nonzero exit code. Neither command runs automatically. Use a writable installation owned by your account. Windows uses Windows PowerShell. Linux and macOS use Bash, curl and either sha256sum or shasum. Use the shell installer for a specific tag.

## Choose a connection

| Task | Command |
| --- | --- |
| List detected devices | `wio --list` |
| Choose interactively | `wio` |
| Open a Windows COM port | `wio COM3` |
| Open a Linux USB serial adapter | `wio /dev/ttyUSB0` |
| Open a macOS serial device | `wio /dev/cu.usbserial-1234` |
| Share a local port on the same machine | `wio /dev/ttyUSB0 -S inet:127.0.0.1:5000` |
| Join from a second terminal | `wio tcp://127.0.0.1:5000` |

Replace the example device with the one reported by `wio --list`. For redirected input, specify the device or TCP URI. Press **Ctrl-T** followed by **q** to quit or **?** for [session controls](../README.md#session-controls).

## Serial settings

Set these options on the computer connected to the UART. The default is **115200 8N1** with flow control disabled.

| Option | Values | Default |
| --- | --- | --- |
| `-b`, `--baudrate` | Bits per second supported by the OS and adapter | `115200` |
| `-d`, `--databits` | `5`, `6`, `7`, `8` | `8` |
| `-p`, `--parity` | `none`, `even`, `odd`, plus `mark` or `space` on Windows and Linux | `none` |
| `-s`, `--stopbits` | `1`, `2` | `1` |
| `-f`, `--flow` | `none`, `hard` (RTS/CTS), `soft` (XON/XOFF) | `none` |

For example, `wio COM3 -b 9600 -d 7 -p even` uses 9600 baud and 7E1. See [board bring-up](../README.md#bring-up-a-board) for wiring and bootloader checks.

## TCP host and client addresses

The host uses `-S` or `--socket`. Omit it for a local serial session without a listener. Use a port from 1 to 65535.

| Scope | Host option | Client target |
| --- | --- | --- |
| IPv4 loopback | `-S inet:127.0.0.1:5000` | `tcp://127.0.0.1:5000` |
| IPv6 loopback | `-S inet6:[::1]:5000` | `tcp://[::1]:5000` |
| Specific LAN interface | `-S inet:192.168.1.100:5000` | `tcp://192.168.1.100:5000` |

The short forms `inet:5000` and `inet6:5000` listen on all interfaces of that address family. For [remote access](../README.md#host-a-uart-on-the-lab-network), bind to the host's LAN address and restrict the firewall to trusted clients.

### Authentication and compatibility

The `tcp://` target uses plaintext wio frames by default. Set `-T` or `--tls` on both host and client for TLS 1.3. Both peers must use protocol v2. Raw TCP, RFC 2217 and Preview 2 clients are incompatible. Up to eight clients share the same read/write console. The host is excluded from that count.

The TLS host creates a 32-byte key at `%USERPROFILE%\.ssh\wio\bridge.key` on Windows or `~/.ssh/wio/bridge.key` on Linux and macOS. Transfer the key privately. Set `WIO_KEY_FILE` to the absolute path of an existing key to override the default. On Linux and macOS, use file mode `0600`. Anyone with the key can operate the console or impersonate a host. See the [security policy](../SECURITY.md).

## Other options

| Option | Effect |
| --- | --- |
| `-n`, `--no-reconnect` | Disable automatic reconnection |
| `-e`, `--local-echo` | Echo keyboard input locally |
| `-l`, `--list` | List serial ports and exit |
| `-h`, `--help` | Print command help |
| `-v`, `--version` | Print build information |

## Session output

`--no-color` disables wio highlighting. `--no-tags` hides the slot number in the status row. Use `--color` and `--tags` to enable them. Both default to true and override `color` and `senderTags` in the selected profile. `--colour` and `--no-colour` are aliases. The interactive display reserves the bottom row when the device clears the screen or resets its scrolling region. Redirected output and logs preserve the original bytes.

Use `--log FILE` to append the received byte stream, or `--no-log` to override a saved `logFile`. Relative paths resolve from the working directory. Use a different file per port in a server array. A single `--log FILE` cannot be shared by the group. A log open or write failure stops the session. Capture files can contain sensitive device output and grow until stopped.

## Saved profiles

Use both ip and port for networking. With a serial target, ip selects the local address to bind. Without a target, ip selects the bridge to connect to. Use an IPv4 or unbracketed IPv6 address and an integer port from 1 to 65535. Omit both fields for local serial access.

Optional fields include `reconnect` (default true), `localEcho` (default false), and `keyFile` (absolute path with `tls` enabled). Use forward slashes or escaped backslashes for Windows paths. For example, add `"keyFile": "C:/Users/sam/.ssh/wio/bridge.key"` for an existing shared key. Omit the field to use the default under `~/.ssh/wio/`. Keep key material outside the JSON file. The TLS transport uses a binary shared key, not an X.509 certificate.

Use `wio --settings FILE --profile NAME` to select another file. Explicit device and TCP commands bypass saved settings. Files support up to 32 entries and 64 KiB. Each array element counts as one entry. Use literal text with escaped quotes, slashes or backslashes.

### Multiple serial ports

`wio --server` selects `--profile server`. Use `wio --settings FILE --server` with an alternate file. To run the group automatically, set `"autoStart": "server"` alongside `profiles`. Existing single-object profiles keep their interactive behavior.

An array starts one background worker per entry. Each requires a serial target, IP address and numeric port. Use distinct devices and TCP ports. On Windows, group names accept up to 40 letters, digits, underscores or hyphens. Each entry can set its own baud rate, framing, flow control, reconnect policy and TLS key. Use different keys to restrict clients to particular devices.

The supervisor does not accept serial input. Connect as a client to interact with a board. If a worker exits, the group stops. With automatic reconnect enabled, a missing adapter can reconnect while the other ports keep running.
