<#
.SYNOPSIS
  Put Pimax's original pi_overlay.exe back.
#>
#Requires -RunAsAdministrator
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\common.ps1"

$runtime = Get-PimaxRuntimeDir
$target = Join-Path $runtime 'pi_overlay.exe'
$backup = Join-Path $runtime 'pi_overlay.pimax.exe'

if (-not (Test-Exists $backup)) { throw "No backup at $backup, nothing to restore." }

if (Test-Exists $target) {
    if (-not (Test-IsPimaxDesk $target)) {
        Write-Host "pi_overlay.exe is already Pimax's (a Pimax Play update probably restored it). Removing the old backup."
        Remove-Item -LiteralPath $backup -Force
        return
    }
    Move-Item -LiteralPath $target (Join-Path $runtime "pi_overlay.pimaxdesk-old-$(Get-Date -Format yyyyMMddHHmmss).exe")
}
Move-Item -LiteralPath $backup $target
Write-Host "Restored Pimax's overlay at $target"
Restart-Overlay

Start-Sleep -Seconds 2
Remove-StaleCopies $runtime 'pi_overlay.pimaxdesk-old-*.exe'
