param([switch]$Test, [switch]$Analyze)
$ErrorActionPreference = 'Stop'
$finder = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs = & $finder -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$vs) { throw 'Install Visual Studio Build Tools with Desktop development with C++.' }
Push-Location $PSScriptRoot
try {
    New-Item -ItemType Directory -Force build | Out-Null
    $flags = '/nologo /std:c11 /W4 /WX /O2 /MT /D_CRT_SECURE_NO_WARNINGS /Fobuild\'
    $compile = "cl $flags src\options.c src\windows.c /Fewio.exe"
    if ($Analyze) {
        # Exclude SDK headers while retaining diagnostics for all project headers.
        $compile += " /external:env:INCLUDE /external:W0 /analyze:external- /analyze /analyze:log build\analysis.sarif"
    }
    if ($Test) { $compile += " && cl $flags src\options.c tests\windows.c /Febuild\test.exe" }
    & cmd.exe /d /c "call `"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && $compile"
    if ($LASTEXITCODE) { throw 'Native build failed' }
    if ($Test) { & .\test.ps1 }
} finally { Pop-Location }
