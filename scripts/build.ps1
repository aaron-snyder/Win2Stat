param(
    [ValidateSet('Debug','Release')]
    [string]$Configuration = 'Release'
)

$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
$cmake = Get-Command cmake -ErrorAction SilentlyContinue

if (-not $cmake) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (Test-Path -LiteralPath $vswhere) {
        $vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
        if ($vsPath) {
            $candidate = Join-Path $vsPath 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
            if (Test-Path -LiteralPath $candidate) { $cmake = Get-Item -LiteralPath $candidate }
        }
    }
}

if (-not $cmake) {
    throw 'CMake was not found. Install Visual Studio Desktop development with C++, or CMake from cmake.org.'
}

Push-Location $projectRoot
try {
    & $cmake.FullName -S . -B build
    if ($LASTEXITCODE -ne 0) { throw 'CMake configure failed.' }
    & $cmake.FullName --build build --config $Configuration --parallel
    if ($LASTEXITCODE -ne 0) { throw 'Build failed.' }
} finally {
    Pop-Location
}
