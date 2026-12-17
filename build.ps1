# Builds shhh with the Qt 6 MinGW kit from the Qt online installer.
# Usage:  .\build.ps1            (Release)
#         .\build.ps1 -Debug
param([switch]$Debug, [string]$QtRoot = "C:\Qt")

$ErrorActionPreference = "Stop"
$qt = Get-ChildItem "$QtRoot" -Directory | Where-Object { $_.Name -match '^6\.' } |
      Sort-Object { [version]$_.Name } -Descending | Select-Object -First 1
if (-not $qt) { throw "No Qt 6 installation found under $QtRoot" }
$kit = Join-Path $qt.FullName "mingw_64"
$mingw = Get-ChildItem "$QtRoot\Tools" -Directory -Filter "mingw*_64" | Select-Object -Last 1
$env:PATH = "$kit\bin;$($mingw.FullName)\bin;$QtRoot\Tools\CMake_64\bin;$QtRoot\Tools\Ninja;$env:PATH"

$type = if ($Debug) { "Debug" } else { "Release" }
cmake -S $PSScriptRoot -B "$PSScriptRoot\build" -G Ninja "-DCMAKE_BUILD_TYPE=$type" "-DCMAKE_PREFIX_PATH=$kit"
if ($LASTEXITCODE) { exit $LASTEXITCODE }
cmake --build "$PSScriptRoot\build" --parallel
if ($LASTEXITCODE) { exit $LASTEXITCODE }
Write-Host "`nRelease: $PSScriptRoot\build\dist\shhh-*-windows-x64.zip  (the same files: build\dist\shhh-<version>\)"
Write-Host "Development copy: $PSScriptRoot\build\shhh.exe"
