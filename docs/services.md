# Run a serial bridge at boot

Use a system service for each physical UART. These instructions require a build with profile support. The v0.1.0 release predates services.

## Prepare a bridge

Test the [example profile](../examples/settings.json) in a terminal first. Set the serial device, address and port. Use loopback for local access. For LAN access, bind the host's interface address, restrict the firewall to trusted clients and enable TLS on both ends.

~~~json
{
  "profiles": {
    "board": {
      "target": "/dev/ttyUSB0", "baudrate": 115200,
      "ip": "127.0.0.1", "port": 5000,
      "tls": true, "keyFile": "/etc/wio/bridge.key"
    }
  }
}
~~~

Use COM3 on Windows or the appropriate /dev/cu.* device on macOS. A stable /dev/serial/by-id/ path helps Linux hosts with multiple adapters. Stop any foreground host before starting the service.

The interactive defaults are ~/.config/wio/settings.json and ~/.ssh/wio/bridge.key. For boot, use an administrator-controlled copy of the executable and settings. Give the service identity read access to the 32-byte binary key and access to the UART. Transfer the same key privately to clients. Never publish it. An explicit keyFile must already exist.

## Windows

Use an elevated PowerShell window. Place the executable in C:\Program Files\wio and the settings and key in C:\ProgramData\wio. Use "keyFile": "C:/ProgramData/wio/bridge.key". Restrict the key to administrators, SYSTEM and read access for Local Service. Only administrators and SYSTEM should be able to replace these files.

~~~powershell
$command = '"C:\Program Files\wio\wio.exe" --service --settings "C:\ProgramData\wio\settings.json" --profile board'
sc.exe create WioBoard binPath= $command start= auto obj= 'NT AUTHORITY\LocalService'
Start-Service WioBoard
Get-Service WioBoard
~~~

Use PowerShell 7.3 or later for native argument quoting. Check the quoted executable path with `sc.exe qc WioBoard`. A running service can still be waiting for the adapter. To remove it, run `Stop-Service WioBoard` followed by `sc.exe delete WioBoard`.

## Linux with systemd

Install the binary at /usr/local/bin/wio and place the profile at /etc/wio/settings.json. Create a dedicated wio system account. The [unit](../services/wio@.service) uses the dialout group for device access. Adjust that group if your distribution uses another one. Set the owner of /etc/wio/bridge.key to wio and its mode to 0600.

~~~bash
sudo install -m 0644 services/wio@.service /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable --now wio@board.service
systemctl status wio@board.service
~~~

For startup errors run `journalctl -u wio@board.service`. To stop and disable it, run `sudo systemctl disable --now wio@board.service`.

## macOS with launchd

Install the binary and settings at the Linux paths above. Set UserName in the [LaunchDaemon](../services/io.wio.board.plist) to an existing non-admin account with serial access. That account must own the key with mode 0600. Keep the executable, profile and containing directories under administrator control.

~~~bash
plist=/Library/LaunchDaemons/io.wio.board.plist
plutil -lint services/io.wio.board.plist
sudo install -o root -g wheel -m 0644 services/io.wio.board.plist "$plist"
sudo launchctl bootstrap system "$plist"
sudo launchctl print system/io.wio.board
~~~

To remove it, run `sudo launchctl bootout system/io.wio.board` and remove the installed plist.

## Verify the bridge

On a client with the matching default key, run `wio --tls tcp://127.0.0.1:5000` on the same machine or substitute the configured LAN address. Check the session count and board output. Restart the service after changing settings. Use a unique profile, service name, serial device and listening endpoint for each additional bridge.
