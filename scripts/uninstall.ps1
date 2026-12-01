<#
.SYNOPSIS
  Put Pimax's original pi_overlay.exe back.
#>
#Requires -RunAsAdministrator
param([switch]$Pause)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\common.ps1"

try {
    $runtime = Get-PimaxRuntimeDir
    $target = Join-Path $runtime 'pi_overlay.exe'
    $backup = Join-Path $runtime 'pi_overlay.pimax.exe'

    if (-not (Test-Exists $backup)) { throw "No backup at $backup, nothing to restore." }

    if (Test-Exists $target) {
        if (-not (Test-IsOurOverlay $target)) {
            Write-Host "pi_overlay.exe is already Pimax's (a Pimax Play update probably restored it). Removing the old backup."
            Remove-Item -LiteralPath $backup -Force
            Wait-IfRequested $Pause
            return
        }
        Move-Item -LiteralPath $target (Join-Path $runtime "pi_overlay.pvrbetteroverlay-old-$(Get-Date -Format yyyyMMddHHmmss).exe")
    }
    Move-Item -LiteralPath $backup $target
    Write-Host "Restored Pimax's overlay at $target"
    Restart-Overlay

    Start-Sleep -Seconds 2
    Remove-StaleCopies $runtime 'pi_overlay.*-old-*.exe'
} catch {
    Write-Host "Uninstall failed: $_" -ForegroundColor Red
    Wait-IfRequested $Pause
    exit 1
}
Wait-IfRequested $Pause
