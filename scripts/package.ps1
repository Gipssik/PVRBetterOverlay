<#
.SYNOPSIS
  Build the release zip: dist\PVRBetterOverlay-<version>.zip with pi_overlay.exe, the install/uninstall
  scripts, README and LICENSE. Expects a Release build in build\Release (deploy.ps1 or CI makes one).
#>
param([string]$BuildDir = (Join-Path (Split-Path -Parent $PSScriptRoot) 'build\Release'))
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot

$version = [regex]::Match((Get-Content -Raw (Join-Path $root 'CMakeLists.txt')), 'project\(\S+ VERSION ([\d.]+)').Groups[1].Value
if (-not $version) { throw 'Version not found in CMakeLists.txt' }
$exe = Join-Path $BuildDir 'pi_overlay.exe'
if (-not (Test-Path -LiteralPath $exe)) { throw "Missing $exe. Build Release first." }

$name = "PVRBetterOverlay-$version"
$dist = Join-Path $root 'dist'
$stage = Join-Path $dist $name
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
New-Item -ItemType Directory -Force $stage | Out-Null

Copy-Item $exe $stage
foreach ($f in 'install.cmd', 'uninstall.cmd', 'install.ps1', 'uninstall.ps1', 'common.ps1') {
    Copy-Item (Join-Path $PSScriptRoot $f) $stage
}
Copy-Item (Join-Path $root 'LICENSE') (Join-Path $stage 'LICENSE.txt')
Copy-Item (Join-Path $root 'README.md') $stage

$zip = Join-Path $dist "$name.zip"
if (Test-Path $zip) { Remove-Item -Force $zip }
Compress-Archive -Path $stage -DestinationPath $zip
Write-Host "Packaged $zip"
if ($env:GITHUB_OUTPUT) { "zip=$zip" | Out-File -Append -Encoding utf8 $env:GITHUB_OUTPUT }
