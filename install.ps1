# SPDX-License-Identifier: GPL-2.0-or-later
& {
    $ErrorActionPreference = 'Stop'
    if ($env:OS -ne 'Windows_NT' -or ($env:PROCESSOR_ARCHITECTURE -ne 'AMD64' -and $env:PROCESSOR_ARCHITEW6432 -ne 'AMD64')) {
        throw 'Use Windows x64 or run install.sh on Linux and macOS.'
    }
    $base = 'https://github.com/itscherryade/wio/releases'
    if ($env:WIO_VERSION) {
        if ($env:WIO_VERSION -cnotmatch '^v[0-9]+\.[0-9]+\.[0-9]+(-preview\.[0-9]+)?$') { throw 'Invalid WIO_VERSION' }
        $base += "/download/$env:WIO_VERSION"
    } else { $base += '/latest/download' }
    $bin = Join-Path $env:LOCALAPPDATA 'wio\bin'
    [IO.Directory]::CreateDirectory($bin) | Out-Null
    $temp = Join-Path $bin "$([guid]::NewGuid()).exe"
    $target = Join-Path $bin 'wio.exe'
    try {
        $sums = (Invoke-WebRequest "$base/SHA256SUMS.txt" -UseBasicParsing).Content
        if ($sums -is [byte[]]) { $sums = [Text.Encoding]::ASCII.GetString($sums) }
        Invoke-WebRequest "$base/wio.exe" -OutFile $temp -UseBasicParsing
        $hash = (Get-FileHash -LiteralPath $temp -Algorithm SHA256).Hash
        if (($sums -split '\r?\n') -notcontains "$hash  wio.exe") { throw 'Checksum mismatch' }
        & $temp --version
        if ($LASTEXITCODE) { throw 'Cannot run the downloaded wio.exe' }
        if ([IO.File]::Exists($target)) { [IO.File]::Replace($temp, $target, "$temp.bak"); Remove-Item -LiteralPath "$temp.bak" }
        else { [IO.File]::Move($temp, $target) }
    } finally {
        if (Test-Path -LiteralPath $temp) { Remove-Item -LiteralPath $temp }
    }
    $path = [Environment]::GetEnvironmentVariable('Path', 'User')
    if (($path -split ';') -notcontains $bin) {
        [Environment]::SetEnvironmentVariable('Path', "$bin;$path".TrimEnd(';'), 'User')
    }
    if (($env:Path -split ';') -notcontains $bin) { $env:Path = "$bin;$env:Path" }
    Write-Host "Installed $target. Run wio --list to enumerate serial ports."
}
