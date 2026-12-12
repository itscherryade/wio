# SPDX-License-Identifier: GPL-2.0-or-later
# Called from build.ps1 in the project root.
param([string]$VisualStudio)
$ErrorActionPreference = 'Stop'
$name = 'mbedtls-3.6.8'
$sha = 'bc54b818e87f49c0b3281dd85d24adaede0e63b4e822e3fbd49c005a38b9595b'
$archive = "build/$name.tar.bz2"
if (Test-Path "$name.tar.bz2") { Copy-Item "$name.tar.bz2" $archive -Force }
if (!(Test-Path $archive)) {
    Write-Host "Downloading $name"
    $ProgressPreference = 'SilentlyContinue'
    Invoke-WebRequest -UseBasicParsing -TimeoutSec 90 -Uri "https://github.com/Mbed-TLS/mbedtls/releases/download/$name/$name.tar.bz2" -OutFile "$archive.part"
    if ((Get-FileHash "$archive.part").Hash -ne $sha) { throw 'TLS source download failed' }
    Move-Item "$archive.part" $archive
}
if ((Get-FileHash $archive).Hash -ne $sha) { throw 'Unexpected Mbed TLS source checksum' }
$binary = "build/$name-static"
$config = (Resolve-Path src/wio_tls_config.h).Path.Replace('\', '/')
$configHash = (Get-FileHash $config).Hash
if (!(Test-Path "$binary/complete") -or (Get-Content "$binary/complete" -Raw) -ne $configHash) {
    Write-Host "Extracting $name"
    if ($env:GITHUB_ACTIONS -eq 'true') {
        python -m tarfile -e $archive build
    } else {
        tar.exe -xf $archive -C build
    }
    if ($LASTEXITCODE) { throw 'Cannot unpack Mbed TLS' }
    Write-Host "Compiling $name"
    $setup = Join-Path $VisualStudio 'VC\Auxiliary\Build\vcvars64.bat'
    & cmd.exe /d /c "call `"$setup`" >nul && cmake -S build/$name -B $binary -G Ninja -DMBEDTLS_CONFIG_FILE=`"$config`" -DCMAKE_BUILD_TYPE=Release -DENABLE_TESTING=OFF -DENABLE_PROGRAMS=OFF -DMSVC_STATIC_RUNTIME=ON -DMBEDTLS_FATAL_WARNINGS=OFF -DCMAKE_POLICY_VERSION_MINIMUM=3.5 && cmake --build $binary --parallel 4"
    if ($LASTEXITCODE) { throw 'Mbed TLS build failed. Install the Visual Studio CMake tools.' }
    Set-Content "$binary/complete" -NoNewline -Value $configHash
}
