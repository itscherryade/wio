$ErrorActionPreference = 'Stop'
$native = [Diagnostics.ProcessStartInfo]::new("$PSScriptRoot\build\test.exe")
$native.UseShellExecute = $false
$native.RedirectStandardError = $true
$test = [Diagnostics.Process]::Start($native)
$diagnostics = $test.StandardError.ReadToEndAsync()
if (!$test.WaitForExit(10000)) {
    $test.Kill()
    throw 'Native tests timed out'
}
if ($test.ExitCode) { throw "Native tests failed. $($diagnostics.Result)" }
$exe = "$PSScriptRoot\wio.exe"
$noTarget = [Diagnostics.ProcessStartInfo]::new($exe)
$noTarget.UseShellExecute = $false
$noTarget.RedirectStandardInput = $noTarget.RedirectStandardError = $true
$child = [Diagnostics.Process]::Start($noTarget)
if (!$child.WaitForExit(3000)) { $child.Kill(); throw 'Picker blocked redirected input' }
if ($child.ExitCode -ne 2) { throw 'Expected an explicit target for redirected input' }
if ((& $exe --version) -notmatch '^wio ') { throw 'Missing version' }
& $exe --list
if ($LASTEXITCODE) { throw 'Enumeration failed' }
foreach ($case in 'tcp://localhost:0','tcp://[::1]:65536','tcp://host:123 -b 9600','tcp://host:123 -S inet:123','COM1 -S inet:65536','COM0','--invalid COM3','-b 0 COM2','COM2 --parity=bad','-f invalid COM3','COM2 COM3') {
    $invalid = [Diagnostics.ProcessStartInfo]::new($exe, $case)
    $invalid.UseShellExecute = $false
    $proc = [Diagnostics.Process]::Start($invalid)
    if (!$proc.WaitForExit(3000)) { $proc.Kill(); throw "Hung on $case" }
    if (!$proc.ExitCode) { throw "Accepted $case" }
}
Write-Host 'CLI tests passed'

foreach ($ip in [Net.IPAddress]::Loopback, [Net.IPAddress]::IPv6Loopback) {
    $listener = [Net.Sockets.TcpListener]::new($ip,0)
    $listener.Start()
    $info = [Diagnostics.ProcessStartInfo]::new($exe, "-n tcp://$($listener.LocalEndpoint)")
    $info.UseShellExecute = $false
    $info.RedirectStandardInput = $info.RedirectStandardOutput = $true
    $proc = [Diagnostics.Process]::Start($info)
    $peer = $null
    try {
        $accept = $listener.AcceptTcpClientAsync()
        if (!$accept.Wait(5000)) { throw "Connection timeout on $ip" }
        $peer = $accept.Result
        $peer.ReceiveTimeout = 5000
        $stream = $peer.GetStream()
        $bytes = [byte[]](0..255)
        $proc.StandardInput.BaseStream.Write($bytes,0,$bytes.Length)
        $proc.StandardInput.BaseStream.Close()
        foreach ($b in $bytes) { if ($stream.ReadByte() -ne $b) { throw 'TCP send mismatch' } }
        if ($stream.ReadByte() -ne -1) { throw 'Expected TCP half-close' }
        $stream.Write($bytes,0,$bytes.Length)
        $peer.Close()
        if (!$proc.WaitForExit(5000) -or $proc.ExitCode) { throw 'TCP client did not exit cleanly' }
        foreach ($b in $bytes) {
            if ($proc.StandardOutput.BaseStream.ReadByte() -ne $b) { throw 'TCP receive mismatch' }
        }
    } finally {
        if ($peer) { $peer.Close() }
        $listener.Stop()
        if (!$proc.HasExited) { $proc.Kill() }
    }
    Write-Host "TCP loopback passed on $ip"
}
