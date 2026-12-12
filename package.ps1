# SPDX-License-Identifier: GPL-2.0-or-later
# Build only committed code and keep its exact source in the same archive.
param([switch]$Installer)
$ErrorActionPreference = 'Stop'
Push-Location $PSScriptRoot
try {
    $revision = git rev-parse --verify HEAD
    if ($LASTEXITCODE) { throw 'Run inside a trusted Git checkout.' }
    $name = "wio-x64-$($revision.Substring(0,12))"
    $stage = New-Item -ItemType Directory -Path "build/package-$([guid]::NewGuid())" -Force
    $bundle = New-Item -ItemType Directory -Path "$stage/$name"
    $source = New-Item -ItemType Directory -Path "$stage/source"
    git archive --format=zip "--output=$bundle/source.zip" $revision
    if ($LASTEXITCODE) { throw 'Could not archive source' }
    & tar.exe -xf "$bundle/source.zip" -C $source.FullName
    if ($LASTEXITCODE) { throw 'Could not extract source' }
    & "$source/build.ps1" -Test
    # Include the exact statically linked dependency in each source distribution.
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $archive = [IO.Compression.ZipFile]::Open("$bundle/source.zip", 'Update')
    try {
        $dep = 'mbedtls-3.6.8.tar.bz2'
        [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archive, "$source/build/$dep", $dep) | Out-Null
    } finally { $archive.Dispose() }
    foreach ($file in 'wio.exe','LICENSE','COPYING','AUTHORS','README.md') {
        Copy-Item -LiteralPath "$source/$file" -Destination $bundle.FullName
    }
    $revision | Set-Content -Encoding ascii "$bundle/REVISION"
    $zip = Join-Path $PSScriptRoot "build/$name.zip"
    & tar.exe -a -cf $zip -C $stage.FullName $name
    if ($LASTEXITCODE) { throw 'Could not package wio' }
    Get-FileHash -Algorithm SHA256 $zip
    if ($Installer) {
        $compiler = Get-Command ISCC.exe -ErrorAction SilentlyContinue
        $iscc = if ($compiler) { $compiler.Source } else {
            @("$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe",
              "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe") | Where-Object { Test-Path $_ } | Select-Object -First 1
        }
        if (!$iscc) { throw 'Install Inno Setup 6 or add ISCC.exe to PATH.' }
        & $iscc /Qp "/O$PSScriptRoot\build" "/DBundle=$bundle" "/DRevision=$($revision.Substring(0,12))" "$source\installer\wio.iss"
        if ($LASTEXITCODE) { throw 'Installer compilation failed' }
        Get-FileHash -Algorithm SHA256 "$PSScriptRoot\build\wio-setup-x64.exe"
    }
} finally {
    Pop-Location
}
