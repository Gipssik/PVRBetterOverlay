<#
.SYNOPSIS
  Build the release files in dist\: PVRBetterOverlay-<version>.zip (pi_overlay.exe, the install / uninstall /
  repair scripts, README and LICENSE), plus pi_overlay.exe and pi_overlay.exe.sha256, which the in-headset
  updater downloads. Expects a Release build in build\Release (deploy.ps1 or CI makes one).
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
foreach ($f in 'install.cmd', 'uninstall.cmd', 'install.ps1', 'uninstall.ps1', 'repair.ps1', 'common.ps1') {
    Copy-Item (Join-Path $PSScriptRoot $f) $stage
}
Copy-Item (Join-Path $root 'LICENSE') (Join-Path $stage 'LICENSE.txt')
Copy-Item (Join-Path $root 'README.md') $stage
# The word lists inside the exe: sources and licenses.
Copy-Item (Join-Path $root 'data\swipe\README.md') (Join-Path $stage 'WORDLISTS.md')

$zip = Join-Path $dist "$name.zip"
if (Test-Path $zip) { Remove-Item -Force $zip }
Compress-Archive -Path $stage -DestinationPath $zip
Write-Host "Packaged $zip"

# The updater's assets: the bare exe and its SHA-256 ("<hash>  pi_overlay.exe", like sha256sum).
$distExe = Join-Path $dist 'pi_overlay.exe'
Copy-Item $exe $distExe -Force
$hash = (Get-FileHash -LiteralPath $distExe -Algorithm SHA256).Hash.ToLowerInvariant()
$sha = "$distExe.sha256"
[IO.File]::WriteAllText($sha, "$hash  pi_overlay.exe`n")
Write-Host "Update assets: $distExe ($hash)"
if ($env:GITHUB_OUTPUT) {
    "zip=$zip", "exe=$distExe", "sha=$sha" | Out-File -Append -Encoding utf8 $env:GITHUB_OUTPUT
}
