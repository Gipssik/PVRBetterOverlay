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
    # No -G: CMake picks the newest Visual Studio (on VS 2026, vswhere's product line version isn't a year).
    & $cmake -S $RepoRoot -B $build -A x64
    if ($LASTEXITCODE) { throw 'CMake configure failed' }
}
& $cmake --build $build --config $Config
if ($LASTEXITCODE) { throw 'Build failed' }
foreach ($test in 'layout_test', 'idle_test', 'controllers_test', 'roll_test', 'updatecore_test', 'pimaxconfig_test', 'fpsmeter_test', 'system_test', 'sim_test', 'windows_test', 'widgets_test', 'handsfree_test', 'inputcode_test', 'capture_test', 'input_test', 'filebrowser_test', 'swipe_test', 'swipetyper_test') {
    & (Join-Path $build "$Config\$test.exe")
    if ($LASTEXITCODE) { throw "$test failed" }
}

$bin = Join-Path $RepoRoot 'bin'
$runtime = Get-PimaxRuntimeDir
New-Item -ItemType Directory -Force $bin | Out-Null
# bin\ must be a folder of our own: never Pimax's folder (e.g. through a junction).
$binReal = (Get-Item -LiteralPath $bin).FullName
$binLink = Get-LinkTarget $bin
if ($binLink) { $binReal = Get-FullPath $binLink }
if ((Get-FullPath $binReal) -eq (Get-FullPath $runtime)) { throw "$bin points into Pimax's folder; refusing to deploy there." }

Remove-StaleCopies $bin 'pi_overlay.old-*.exe'
if (Test-Exists $OurExe) {
    if ((Get-Item -LiteralPath $OurExe -Force).LinkType) { throw "$OurExe is a link; deploy only replaces a real file." }
    if (-not (Test-IsOurExe $OurExe)) {
        throw "$OurExe is not a PVRBetterOverlay build (Pimax's overlay?). Move it away; deploy won't overwrite it."
    }
    # A running exe can't be overwritten, but it can be renamed.
    Move-Item -LiteralPath $OurExe (Join-Path $bin "pi_overlay.old-$(Get-Date -Format yyyyMMddHHmmss).exe")
}
Copy-Item (Join-Path $build "$Config\pi_overlay.exe") $OurExe
Write-Host "Deployed $OurExe"

# What runs in Pimax's overlay slot? deploy.ps1 never changes it; install.ps1 does.
$target = Join-Path $runtime 'pi_overlay.exe'
$link = Get-LinkTarget $target
switch (Get-OverlayKind $target) {
    'Ours' {
        if ($link -and (Get-FullPath $link) -eq (Get-FullPath $OurExe)) {
            if (-not $NoRestart) { Restart-Overlay }
        } else {
            $what = if ($link) { $link } else { "a copy in $runtime" }
            Write-Warning "Pimax's overlay slot runs another PVRBetterOverlay ($what), not this build. Run scripts\install.ps1 as administrator to switch it to bin\."
        }
    }
    'Pimax' {
        Write-Warning "Pimax's own overlay is active (a Pimax Play update may have restored it). Run scripts\install.ps1 as administrator; if installed, the repair task also does it within ~10 minutes."
    }
    'Missing' { Write-Host 'Not installed yet. Run scripts\install.ps1 as administrator to replace the Pimax overlay.' }
    default { Write-Warning "$target is neither PVRBetterOverlay nor Pimax's overlay; check that folder." }
}
