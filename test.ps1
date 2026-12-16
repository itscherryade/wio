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
$helpText = & $exe -h
if (Compare-Object $helpText (& $exe --help)) { throw 'Help aliases differ' }
if (($helpText -join "") -match [char]27 -or
    !($helpText -match '^  -b, --baudrate BPS +Baud rate') -or
    !($helpText -match '^      --log FILE +Append')) { throw 'Invalid help layout' }
$noTarget = [Diagnostics.ProcessStartInfo]::new($exe)
$noTarget.UseShellExecute = $false
$noTarget.RedirectStandardInput = $noTarget.RedirectStandardError = $true
$child = [Diagnostics.Process]::Start($noTarget)
if (!$child.WaitForExit(3000)) { $child.Kill(); throw 'Picker blocked redirected input' }
if ($child.ExitCode -ne 2) { throw 'Expected an explicit target for redirected input' }
if ((& $exe --version) -notmatch '^wio ') { throw 'Missing version' }
foreach ($argsLine in @(@("-b", "115200", "--version"), @("--baudrate=115200", "--version"))) {
    if ((& $exe @argsLine) -notmatch "^wio ") { throw "Option parsing failed" }
}
& $exe --list
if ($LASTEXITCODE) { throw 'Enumeration failed' }
foreach ($case in '--service','--service --settings relative.json --profile board','tcp://localhost:0','tcp://[::1]:65536','tcp://host:123 -b 9600','tcp://host:123 -S inet:123','COM1 -S inet:65536','COM0','--invalid COM3','-b 0 COM2','COM2 --parity=bad','-f invalid COM3','COM2 COM3') {
    $invalid = [Diagnostics.ProcessStartInfo]::new($exe, $case)
    $invalid.UseShellExecute = $false
    $proc = [Diagnostics.Process]::Start($invalid)
    if (!$proc.WaitForExit(3000)) { $proc.Kill(); throw "Hung on $case" }
    if (!$proc.ExitCode) { throw "Accepted $case" }
}
$profiles = Join-Path $PSScriptRoot 'build/test-profiles.json'
'{"autoStart":"board","profiles":{"board":{"target":"COM3","baudrate":0}}}' | Set-Content $profiles -Encoding ascii
& $exe --settings $profiles
if (!$LASTEXITCODE) { throw 'Invalid profile accepted' }
& $exe --settings $profiles --profile missing
if ($LASTEXITCODE -ne 2) { throw 'Missing profile accepted' }
$ports = @(
    @{target='COM60001';ip='127.0.0.1';port=57001},
    @{target='COM60002';ip='127.0.0.1';port=57002}
)
function Write-TestBridgeSettings {
    @{autoStart='server';profiles=@{server=$ports}} | ConvertTo-Json -Depth 5 | Set-Content $profiles -Encoding ascii
}
Write-TestBridgeSettings
$group = [Diagnostics.Process]::Start($exe, "--settings `"$profiles`" --server")
try {
    if ($group.WaitForExit(1000)) { throw "Server exited early with $($group.ExitCode)" }
    $workers = @(Get-CimInstance Win32_Process -Filter "ParentProcessId=$($group.Id) AND Name='wio.exe'")
    if ($workers.Count -ne 2) { throw 'Expected one worker per COM port' }
} finally {
    if (!$group.HasExited) { $group.Kill(); $group.WaitForExit() }
}
foreach ($worker in $workers) {
    $child = Get-Process -Id $worker.ProcessId -ErrorAction SilentlyContinue
    if ($child -and !$child.WaitForExit(3000)) { throw 'Orphaned server worker' }
}
$ports[1].port = 57001
Write-TestBridgeSettings
& $exe --settings $profiles
if ($LASTEXITCODE -ne 2) { throw 'Duplicate TCP port accepted' }
$ports[1].port = 57002
$ports[1].target = 'com60001'
Write-TestBridgeSettings
& $exe --settings $profiles --profile server
if ($LASTEXITCODE -ne 2) { throw 'Duplicate COM port accepted' }
Write-Host 'Multi-port startup, cleanup and CLI tests passed'

# Misconfigured clients must fail closed before attempting a connection.
$previous = $env:WIO_KEY_FILE
try {
    $env:WIO_KEY_FILE = Join-Path $PSScriptRoot 'build/missing-key'
    & $exe --tls -n tcp://127.0.0.1:1
    if ($LASTEXITCODE -ne 1) { throw 'Missing key was not rejected' }
} finally { $env:WIO_KEY_FILE = $previous }
# Avoid propagating the expected failure from the negative test.
& $exe --version
