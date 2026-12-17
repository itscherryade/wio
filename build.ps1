param([switch]$Test, [switch]$Analyze)
$ErrorActionPreference = 'Stop'
$finder = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs = & $finder -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$vs) { throw 'Install Visual Studio Build Tools with Desktop development with C++.' }
Push-Location $PSScriptRoot
try {
    New-Item -ItemType Directory -Force build | Out-Null
    & "$PSScriptRoot\tls-build.ps1" $vs
    $lib = 'build\mbedtls-3.6.8-static'
    $libraries = "$lib\library\mbedtls.lib $lib\library\mbedx509.lib $lib\library\mbedcrypto.lib $lib\3rdparty\everest\everest.lib $lib\3rdparty\p256-m\p256m.lib bcrypt.lib"
    $script = Get-Content -LiteralPath scripts/update.ps1 -Raw
    $command = 'powershell.exe -NoLogo -NoProfile -NonInteractive -Command "' + $script + '"'
    $units = [int[]]$command.ToCharArray()
    ('static wchar_t update_command[] = {' + ($units -join ',') + ',0};') |
        Set-Content -LiteralPath build/update_script.h -Encoding ascii
    $flags = '/Ibuild /nologo /std:c11 /Isrc /W4 /WX /O2 /MT /D_CRT_SECURE_NO_WARNINGS /external:Ibuild\mbedtls-3.6.8\include /external:W0 /Fobuild\'
    $compile = "cl $flags $libraries src\options.c src\windows.c /Fewio.exe"
    if ($Analyze) {
        # Exclude SDK headers while retaining diagnostics for all project headers.
        $compile += " /external:env:INCLUDE /analyze:external- /analyze /analyze:log build\analysis.sarif"
    }
    if ($Test) { $compile += " && cl $flags $libraries src\options.c tests\windows.c /Febuild\test.exe" }
    & cmd.exe /d /c "call `"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && $compile"
    if ($LASTEXITCODE) { throw 'Native build failed' }
    if ($Test) { & .\test.ps1 }
} finally { Pop-Location }
