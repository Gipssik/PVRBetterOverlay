<#
.SYNOPSIS
  Replace Pimax's pi_overlay.exe with PVRBetterOverlay. Pimax's file is kept as pi_overlay.pimax.exe;
  uninstall.ps1 puts it back.

  From a release zip, the exe is copied into Pimax's Runtime folder. From a repo checkout,
  Runtime\pi_overlay.exe becomes a symlink to bin\pi_overlay.exe by default, so later deploys need no
  admin rights; use -Copy to install a standalone copy instead.
#>
#Requires -RunAsAdministrator
param([switch]$Copy, [switch]$Pause)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\common.ps1"

try {
    $runtime = Get-PimaxRuntimeDir
    $target = Join-Path $runtime 'pi_overlay.exe'
    $backup = Join-Path $runtime 'pi_overlay.pimax.exe'
    if (-not (Test-Path -LiteralPath $OurExe)) { throw "Missing $OurExe. Run scripts\deploy.ps1 first." }
    # Downloaded files carry the "from the internet" mark; pi_server launches the exe, so clear it.
    Unblock-File -LiteralPath $OurExe -ErrorAction SilentlyContinue

    Remove-StaleCopies $runtime 'pi_overlay.*-old-*.exe'
    if (Test-Exists $target) {
        if (Test-IsOurOverlay $target) {
            # Re-install over ourselves. Renaming works even while it's running.
            Move-Item -LiteralPath $target (Join-Path $runtime "pi_overlay.pvrbetteroverlay-old-$(Get-Date -Format yyyyMMddHHmmss).exe")
        } else {
            # Pimax's own overlay: first install, or a Pimax Play update restored it.
            if (Test-Exists $backup) { Remove-Item -LiteralPath $backup -Force }
            Move-Item -LiteralPath $target $backup
            Write-Host "Backed up Pimax's overlay to $backup"
        }
    } elseif (-not (Test-Exists $backup)) {
        throw "Neither $target nor $backup exists. Reinstall Pimax Play first."
    }

    if ($Copy -or $IsRelease) {
        Copy-Item -LiteralPath $OurExe $target
    } else {
        New-Item -ItemType SymbolicLink -Path $target -Target $OurExe | Out-Null
    }
    Write-Host "Installed PVRBetterOverlay as $target"
    Restart-Overlay
} catch {
    Write-Host "Install failed: $_" -ForegroundColor Red
    Wait-IfRequested $Pause
    exit 1
}
Wait-IfRequested $Pause
