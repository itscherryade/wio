# SPDX-License-Identifier: GPL-2.0-or-later
# Embedded by build.ps1. Only the native launcher supplies the target path.
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
function Get-WioDigest([string]$Path) {
    $file = [IO.File]::OpenRead($Path)
    try {
        $sha = [Security.Cryptography.SHA256]::Create()
        try { [BitConverter]::ToString($sha.ComputeHash($file)).Replace('-', '') }
        finally { $sha.Dispose() }
    } finally { $file.Dispose() }
}
$target = $env:WIO_UPDATE_PATH
$base = 'https://github.com/itscherryade/wio/releases/latest/download'
$manifest = (Invoke-WebRequest ($base + '/SHA256SUMS.txt') -UseBasicParsing -TimeoutSec 30).Content
if ($manifest -is [byte[]]) { $manifest = [Text.Encoding]::ASCII.GetString($manifest) }
$lines = @($manifest -split '\r?\n' -cmatch '^[a-fA-F0-9]{64}  wio\.exe$')
if ($lines.Count -ne 1) { throw 'Missing or ambiguous release checksum.' }
$expected = $lines[0].Substring(0, 64)
$current = (Get-WioDigest $target)
if ($current -eq $expected) {
    Write-Output 'wio matches the latest stable release.'
    return
}
if ($env:WIO_UPDATE_MODE -eq 'check') {
    Write-Output 'This build differs from the latest stable release. Run wio update to install it.'
    return
}
if ($env:WIO_UPDATE_MODE -ne 'install') { throw 'Invalid update mode.' }
$temp = Join-Path ([IO.Path]::GetDirectoryName($target)) ([guid]::NewGuid().ToString() + '.exe')
try {
    Invoke-WebRequest ($base + '/wio.exe') -UseBasicParsing -TimeoutSec 120 -OutFile $temp
    if ((Get-WioDigest $temp) -ne $expected) {
        throw 'Checksum mismatch.'
    }
    & $temp --version
    if ($LASTEXITCODE) { throw 'Cannot run the downloaded wio.exe.' }
    if ((Get-WioDigest $target) -ne $current) {
        throw 'The installed binary changed. Retry.'
    }
    [IO.File]::Replace($temp, $target, ($target + '.previous'))
    Write-Output ('Updated ' + $target + '. Restart active sessions to use the new build.')
} finally {
    if ([IO.File]::Exists($temp)) { [IO.File]::Delete($temp) }
}
