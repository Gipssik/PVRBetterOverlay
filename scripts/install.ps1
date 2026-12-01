<#
.SYNOPSIS
  Replace Pimax's pi_overlay.exe with PimaxDesk. Pimax's file is kept as pi_overlay.pimax.exe;
  uninstall.ps1 puts it back.

  By default Runtime\pi_overlay.exe becomes a symlink to this repo's bin\pi_overlay.exe, so later
  deploys need no admin rights. Use -Copy to install a standalone copy instead.
#>
#Requires -RunAsAdministrator
param([switch]$Copy)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\common.ps1"

$runtime = Get-PimaxRuntimeDir
$target = Join-Path $runtime 'pi_overlay.exe'
$backup = Join-Path $runtime 'pi_overlay.pimax.exe'
if (-not (Test-Path -LiteralPath $OurExe)) { throw "Missing $OurExe. Run scripts\deploy.ps1 first." }

Remove-StaleCopies $runtime 'pi_overlay.pimaxdesk-old-*.exe'
if (Test-Exists $target) {
    if (Test-IsPimaxDesk $target) {
        # Re-install over ourselves. Renaming works even while it's running.
        Move-Item -LiteralPath $target (Join-Path $runtime "pi_overlay.pimaxdesk-old-$(Get-Date -Format yyyyMMddHHmmss).exe")
    } else {
        # Pimax's own overlay: first install, or a Pimax Play update restored it.
        if (Test-Exists $backup) { Remove-Item -LiteralPath $backup -Force }
        Move-Item -LiteralPath $target $backup
        Write-Host "Backed up Pimax's overlay to $backup"
    }
} elseif (-not (Test-Exists $backup)) {
    throw "Neither $target nor $backup exists. Reinstall Pimax Play first."
}

if ($Copy) {
    Copy-Item -LiteralPath $OurExe $target
} else {
    New-Item -ItemType SymbolicLink -Path $target -Target $OurExe | Out-Null
}
Write-Host "Installed PimaxDesk as $target"
Restart-Overlay
