$ErrorActionPreference = 'Stop'
$binary = (Resolve-Path $args[0]).Path
$hash = (Get-FileHash $binary).Hash
function Invoke-WebRequest($Uri, $OutFile, [switch]$UseBasicParsing) {
    if ($OutFile) { Copy-Item -LiteralPath $binary -Destination $OutFile }
    else { [pscustomobject]@{Content="$hash  wio.exe"} }
}
$env:LOCALAPPDATA = Join-Path $env:TEMP ([guid]::NewGuid().ToString())
# Isolate persistent PATH operations from the test account.
$script = (Get-Content ./install.ps1 -Raw).Replace("'User'", "'Process'")
$run = [scriptblock]::Create($script)
& $run
& $run
if ((Get-Command wio.exe).Source -ne "$env:LOCALAPPDATA\wio\bin\wio.exe") { throw 'Unexpected PATH' }
$hash = 'bad'
try { & $run; throw 'Accepted invalid checksum' }
catch { if ($_.Exception.Message -ne 'Checksum mismatch') { throw } }
if ((Get-FileHash "$env:LOCALAPPDATA\wio\bin\wio.exe").Hash -ne (Get-FileHash $binary).Hash) { throw 'Changed binary' }

try { & $run -ServiceProfile 'bad profile'; throw 'Invalid service name accepted' }
catch [System.Management.Automation.ParameterBindingException] {}
if (!(& $binary --help | Select-String -SimpleMatch 'wio --service ')) { throw 'Missing SCM capability' }

# Exercise the embedded updater source without contacting GitHub.
$env:WIO_UPDATE_PATH = Join-Path $env:LOCALAPPDATA 'test update.exe'
[IO.File]::WriteAllText($env:WIO_UPDATE_PATH, 'old')
$env:WIO_UPDATE_MODE = 'check'
$hash = (Get-FileHash $binary).Hash
& ./scripts/update.ps1
if ([IO.File]::ReadAllText($env:WIO_UPDATE_PATH) -ne 'old') { throw 'Check changed binary' }
$env:WIO_UPDATE_MODE = 'install'
$hash = '0' * 64
try { & ./scripts/update.ps1; throw 'Accepted wrong checksum' }
catch { if ($_.Exception.Message -ne 'Checksum mismatch.') { throw } }
$hash = (Get-FileHash $binary).Hash
& ./scripts/update.ps1
if ([IO.File]::ReadAllText($env:WIO_UPDATE_PATH + '.previous') -ne 'old') { throw 'Missing backup' }
if ((Get-FileHash $env:WIO_UPDATE_PATH).Hash -ne $hash) { throw 'Wrong update' }
if (!((& ./scripts/update.ps1) -match 'matches')) { throw 'Expected no-op' }
& $binary update --invalid
if ($LASTEXITCODE -ne 2) { throw 'Invalid update arguments accepted' }
exit 0
