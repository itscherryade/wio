# SPDX-License-Identifier: GPL-2.0-or-later
param([ValidatePattern('^[a-zA-Z0-9_-]{1,40}$')][string]$ServiceProfile)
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
    if ($ServiceProfile) {
        if ($PSVersionTable.PSVersion -lt [version]'7.3' -or ![Environment]::Is64BitProcess) {
            throw 'Use 64-bit PowerShell 7.3 or later for service installation.'
        }
        $profilePath = Join-Path $HOME '.config\wio\settings.json'
        $settings = Get-Content -LiteralPath $profilePath -Raw | ConvertFrom-Json -AsHashtable
        $profile = $settings.profiles[$ServiceProfile]
        $bridges = @($profile)
        if (!$bridges.Count -or $bridges.Count -gt 32) { throw 'Select one to 32 serial ports.' }
        $keys = @{}
        $devices = @{}
        $ports = @{}
        foreach ($board in $bridges) {
            if (!$board -or $board.target -notmatch '^COM[1-9][0-9]*$' -or
                !$board.ip -or ![Net.IPAddress]::TryParse($board.ip, [ref]$null) -or
                $board.port -isnot [long] -or $board.port -lt 1 -or $board.port -gt 65535) {
                throw 'Each bridge needs a COM target, IP address and numeric port.'
            }
            if ($devices[$board.target] -or $ports[$board.port]) { throw 'Duplicate COM or TCP port.' }
            $devices[$board.target] = $ports[$board.port] = $true
            if ($board.tls) {
                $keyPath = if ($board.keyFile) { $board.keyFile } else { Join-Path $HOME '.ssh\wio\bridge.key' }
                if ($keyPath -notmatch '^[a-zA-Z]:[\\/]' -or (Get-Item -LiteralPath $keyPath).Length -ne 32) {
                    throw 'Provide a 32-byte TLS key on a local drive.'
                }
                $keys[$board.target] = $keyPath
            }
        }
        $principal = [Security.Principal.WindowsPrincipal]::new([Security.Principal.WindowsIdentity]::GetCurrent())
        if (!$principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
            throw 'Run PowerShell as administrator to install a service.'
        }
        $name = "wio-$ServiceProfile"
        $bin = Join-Path ([Environment]::GetFolderPath('ProgramFiles')) $name
        if ((Get-Service -Name $name -ErrorAction SilentlyContinue) -or (Test-Path -LiteralPath $bin)) {
            throw "Service or directory already exists for $name. No files changed."
        }
        New-Item -ItemType Directory -Path $bin | Out-Null
        & "$env:SystemRoot\System32\icacls.exe" $bin /inheritance:r /grant:r '*S-1-5-18:(OI)(CI)F' '*S-1-5-32-544:(OI)(CI)F' '*S-1-5-19:(OI)(CI)RX'
        if ($LASTEXITCODE) { throw 'Cannot secure the service directory.' }
    } else {
        [IO.Directory]::CreateDirectory($bin) | Out-Null
    }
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
        if ($ServiceProfile) {
            if (!(& $temp --help | Select-String -SimpleMatch 'wio --service ')) {
                throw 'This release does not support Windows services.'
            }
            $config = Join-Path $bin 'settings.json'
            if ($profile -is [array] -and !(& $temp --help | Select-String -SimpleMatch '--server')) {
                throw 'This release does not support multiple serial ports per service.'
            }
            foreach ($board in $bridges) {
                if (!$board.tls) { continue }
                $keyName = if ($profile -is [array]) { "bridge-$($board.target).key" } else { 'bridge.key' }
                $board.keyFile = Join-Path $bin $keyName
                Copy-Item -LiteralPath $keys[$board.target] -Destination $board.keyFile
            }
            @{profiles=@{$ServiceProfile=$profile}} | ConvertTo-Json -Depth 5 |
                Set-Content -LiteralPath $config -Encoding utf8NoBOM
            [IO.File]::Move($temp, $target)
            $command = '"{0}" --service --settings "{1}" --profile {2}' -f $target,$config,$ServiceProfile
            $PSNativeCommandArgumentPassing = 'Standard'
            & "$env:SystemRoot\System32\sc.exe" create $name binPath= $command start= auto obj= 'NT AUTHORITY\LocalService'
            if ($LASTEXITCODE) { throw "Cannot register $name." }
            Start-Service -Name $name
            Get-Service -Name $name
            return
        }
        if ([IO.File]::Exists($target)) { [IO.File]::Replace($temp, $target, "$temp.bak"); Remove-Item -LiteralPath "$temp.bak" }
        else { [IO.File]::Move($temp, $target) }
    } finally {
        if (Test-Path -LiteralPath $temp) { Remove-Item -LiteralPath $temp }
        if ($ServiceProfile -and !(Get-ChildItem -LiteralPath $bin -Force)) {
            [IO.Directory]::Delete($bin)
        }
    }
    $path = [Environment]::GetEnvironmentVariable('Path', 'User')
    if (($path -split ';') -notcontains $bin) {
        [Environment]::SetEnvironmentVariable('Path', "$bin;$path".TrimEnd(';'), 'User')
    }
    if (($env:Path -split ';') -notcontains $bin) { $env:Path = "$bin;$env:Path" }
    Write-Host "Installed $target. Run wio --list to enumerate serial ports."
}
