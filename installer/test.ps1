# SPDX-License-Identifier: GPL-2.0-or-later
# Exercise the installer only on a disposable hosted runner.
$ErrorActionPreference = 'Stop'
if ($env:RUNNER_ENVIRONMENT -ne 'github-hosted') { throw 'Use a GitHub-hosted runner' }
$folder = Join-Path $env:LOCALAPPDATA 'Programs\wio'
if (Test-Path $folder) { throw 'Expected a clean runner' }
function Invoke-Setup([string]$File) {
    $process = Start-Process -FilePath $File -ArgumentList '/VERYSILENT /SUPPRESSMSGBOXES /NORESTART' -WindowStyle Hidden -Wait -PassThru
    if ($process.ExitCode) { throw "$File failed with $($process.ExitCode)" }
}
$before = [Environment]::GetEnvironmentVariable('Path','User')
foreach ($pass in 1,2) {
    Invoke-Setup "$PSScriptRoot\..\build\wio-setup-x64.exe"
    $path = [Environment]::GetEnvironmentVariable('Path','User')
    if (@($path.Split(';') | Where-Object { $_ -eq $folder }).Count -ne 1) { throw "PATH failure on pass $pass" }
    if ((Get-Content "$folder\REVISION") -ne (git rev-parse HEAD)) { throw 'Revision mismatch' }
    if (!(Test-Path "$folder\source.zip")) { throw 'Source missing' }
    $env:Path = [Environment]::GetEnvironmentVariable('Path','Machine') + ';' + $path
    Push-Location $env:TEMP
    try {
        if ((Get-Command wio).Source -ne "$folder\wio.exe") { throw 'Unexpected binary' }
        foreach ($shell in 'powershell.exe','pwsh.exe') {
            $version = & $shell -NoProfile -Command 'wio --version'
            if ($LASTEXITCODE -or $version -notmatch '^wio ') { throw "Resolution failed in $shell" }
        }
    } finally { Pop-Location }
}
Invoke-Setup "$folder\unins000.exe"
if ((Test-Path "$folder\wio.exe") -or [Environment]::GetEnvironmentVariable('Path','User') -ne $before) {
    throw 'Uninstall failed to restore the original state'
}
