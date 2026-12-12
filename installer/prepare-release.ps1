# SPDX-License-Identifier: GPL-2.0-or-later
param(
    [Parameter(Mandatory)][string]$Artifact,
    [Parameter(Mandatory)][ValidatePattern('^[0-9a-f]{40}$')][string]$Revision,
    [Parameter(Mandatory)][string]$OutputDirectory
)
$ErrorActionPreference = 'Stop'
$zip = "wio-x64-$($Revision.Substring(0,12)).zip"
$files = @('wio-setup-x64.exe', $zip)
$manifest = Get-Content (Join-Path $Artifact SHA256SUMS.txt)
foreach ($file in $files) {
    $hash = (Get-FileHash -LiteralPath (Join-Path $Artifact $file)).Hash
    if ($manifest -notcontains "$hash  $file") { throw "Checksum mismatch for $file" }
}
$destination = New-Item -ItemType Directory -Path $OutputDirectory
foreach ($file in $files) {
    Copy-Item -LiteralPath (Join-Path $Artifact $file) -Destination $destination.FullName
}
$stage = Join-Path $env:TEMP "wio-$([guid]::NewGuid())"
Expand-Archive -LiteralPath (Join-Path $Artifact $zip) -DestinationPath $stage
$bundle = Join-Path $stage ([IO.Path]::GetFileNameWithoutExtension($zip))
if ((Get-Content "$bundle/REVISION" -Raw).Trim() -ne $Revision) { throw 'Wrong portable build' }
foreach ($name in 'wio.exe','source.zip','LICENSE','COPYING','AUTHORS') {
    Copy-Item -LiteralPath (Join-Path $bundle $name) -Destination $destination.FullName
}
$checksums = Get-ChildItem -LiteralPath $destination.FullName -File | Sort-Object Name | ForEach-Object {
    "$((Get-FileHash -LiteralPath $_.FullName).Hash)  $($_.Name)"
}
$checksums | Set-Content (Join-Path $destination.FullName SHA256SUMS.txt) -Encoding ascii
$checksums
