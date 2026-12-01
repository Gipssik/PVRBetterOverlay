<#
.SYNOPSIS
  Build PVRBetterOverlay, run the tests, copy the exe to bin\ and restart the overlay if installed.
  No admin rights needed: install.ps1 links Pimax's pi_overlay.exe to bin\pi_overlay.exe once.
#>
param(
    [ValidateSet('Release', 'Debug')][string]$Config = 'Release',
    [switch]$NoRestart
)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\common.ps1"

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -property installationPath
$cmake = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
$build = Join-Path $RepoRoot 'build'

if (-not (Test-Path (Join-Path $build 'CMakeCache.txt'))) {
    $major = (& $vswhere -latest -products * -property installationVersion).Split('.')[0]
    $year = & $vswhere -latest -products * -property catalog_productLineVersion
    & $cmake -S $RepoRoot -B $build -G "Visual Studio $major $year" -A x64
    if ($LASTEXITCODE) { throw 'CMake configure failed' }
}
& $cmake --build $build --config $Config
if ($LASTEXITCODE) { throw 'Build failed' }
foreach ($test in 'layout_test', 'idle_test') {
    & (Join-Path $build "$Config\$test.exe")
    if ($LASTEXITCODE) { throw "$test failed" }
}

$bin = Join-Path $RepoRoot 'bin'
New-Item -ItemType Directory -Force $bin | Out-Null
Remove-StaleCopies $bin 'pi_overlay.old-*.exe'
if (Test-Path -LiteralPath $OurExe) {
    # A running exe can't be overwritten, but it can be renamed.
    Move-Item -LiteralPath $OurExe (Join-Path $bin "pi_overlay.old-$(Get-Date -Format yyyyMMddHHmmss).exe")
}
Copy-Item (Join-Path $build "$Config\pi_overlay.exe") $OurExe
Write-Host "Deployed $OurExe"

$installed = Test-IsOurOverlay (Join-Path (Get-PimaxRuntimeDir) 'pi_overlay.exe')
if (-not $installed) {
    Write-Host 'Not installed yet. Run scripts\install.ps1 as administrator to replace the Pimax overlay.'
} elseif (-not $NoRestart) {
    Restart-Overlay
}
