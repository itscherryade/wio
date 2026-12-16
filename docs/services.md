# Run a serial bridge at boot

Run one service per named profile. For multiple UARTs under one service, use the [server array](../examples/multi-port.json) with a build that supports `--server`. The same startup commands apply. Use a distinct serial device and TCP port for each entry. Each worker opens its own bridge. If one worker exits, the supervisor stops the others and reports failure. Use separate services when independent failure handling is required.

## Prepare a bridge

Test the [example profile](../examples/settings.json) in a terminal first. Set the serial device, address and port. Use loopback for local access. For LAN access, bind the host's interface address, restrict the firewall to trusted clients and enable TLS on both ends.

~~~json
{
  "profiles": {
    "server": {
      "target": "/dev/ttyUSB0",
      "baudrate": 115200,
      "ip": "127.0.0.1",
      "port": 5000,
      "tls": true,
      "keyFile": "/etc/wio/bridge.key"
    }
  }
}
~~~

Use COM3 on Windows or the appropriate /dev/cu.* device on macOS. A stable /dev/serial/by-id/ path helps Linux hosts with multiple adapters. Stop any foreground host before starting the service.

The interactive defaults are ~/.config/wio/settings.json and ~/.ssh/wio/bridge.key. For boot, use an administrator-controlled copy of the executable and settings. Give the service identity read access to the 32-byte binary key and access to the UART. Transfer the same key privately to clients. Never publish it. An explicit keyFile must already exist.

## Windows

Set up the server profile in ~/.config/wio/settings.json using your COM port, IP and numeric port. For TLS, set keyFile to the absolute path of your existing key or put it at ~/.ssh/wio/bridge.key. Check the [installation script](../install.ps1) before running it with administrator rights.

Use elevated 64-bit PowerShell 7.3 or later under the account that owns the profile. This requires a release with service support.

~~~powershell
$script = curl.exe -fsSL https://raw.githubusercontent.com/itscherryade/wio/main/install.ps1
if ($LASTEXITCODE -eq 0) { & ([scriptblock]::Create($script -join [Environment]::NewLine)) -ServiceProfile server }
Get-Service wio-server
~~~

The script registers wio-server for automatic startup under Local Service. It copies the runtime, selected profile and TLS key into C:\Program Files\wio-server with restricted permissions. Edit the service copy as administrator and run Restart-Service wio-server to apply changes. Edits in your home directory affect interactive sessions only. A running service can still be waiting for its adapter.

To remove the service, run Stop-Service wio-server followed by sc.exe delete wio-server. The script refuses to replace an existing service or directory. Preserve the key and settings before removing the old service directory.

## Linux with systemd

Install the binary at /usr/local/bin/wio and place the profile at /etc/wio/settings.json. Create a dedicated wio system account. The [unit](../services/wio@.service) uses the dialout group for device access. Adjust that group if your distribution uses another one. Set the owner of /etc/wio/bridge.key to wio and its mode to 0600.

~~~bash
sudo install -m 0644 services/wio@.service /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable --now wio@server.service
systemctl status wio@server.service
~~~

For startup errors run `journalctl -u wio@server.service`. To stop and disable it, run `sudo systemctl disable --now wio@server.service`.

## macOS with launchd

Install the binary and settings at the Linux paths above. Set UserName in the [LaunchDaemon](../services/io.wio.server.plist) to an existing non-admin account with serial access. That account must own the key with mode 0600. Keep the executable, profile and containing directories under administrator control.

~~~bash
plist=/Library/LaunchDaemons/io.wio.server.plist
plutil -lint services/io.wio.server.plist
sudo install -o root -g wheel -m 0644 services/io.wio.server.plist "$plist"
sudo launchctl bootstrap system "$plist"
sudo launchctl print system/io.wio.server
~~~

To remove it, run `sudo launchctl bootout system/io.wio.server` and remove the installed plist.

## Verify the bridge

On a client with the matching default key, run `wio --tls tcp://127.0.0.1:5000` on the same machine or substitute the configured LAN address. Check the session count and server output. Restart the service after changing settings. For a group, repeat the connection test for every configured TCP port.
