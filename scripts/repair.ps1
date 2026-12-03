<#
.SYNOPSIS
  Run by the "PVRBetterOverlay Repair" scheduled task (as SYSTEM: at startup, at logon and every 10
  minutes). If a Pimax Play update has put Pimax's own pi_overlay.exe back, archives that file, keeps it
  as pi_overlay.pimax.exe and links PVRBetterOverlay in again. Does nothing (and logs nothing) otherwise.
  Logs to %ProgramData%\PVRBetterOverlay\maintenance.log.
#>
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\common.ps1"

try {
    $record = Read-InstallRecord
    if (-not $record) { return }  # uninstalled
    $runtime = Get-PimaxRuntimeDir
    $target = Join-Path $runtime 'pi_overlay.exe'

    # Ours: fine. Missing: Pimax Play may be updating right now. Unknown: not ours to touch.
    if ((Get-OverlayKind $target) -ne 'Pimax') { return }

    # Don't race an update that is still writing files.
    $item = Get-Item -LiteralPath $target
    $changed = @($item.CreationTime, $item.LastWriteTime) | Sort-Object -Descending | Select-Object -First 1
    if (((Get-Date) - $changed).TotalMinutes -lt 2) { return }

    if (-not (Test-IsOurExe $record.AppExe)) {
        Write-Log "repair: Pimax's overlay is active, but $($record.AppExe) is missing or not PVRBetterOverlay; leaving it."
        return
    }
    Write-Log "repair: Pimax's overlay is back in $target (Pimax Play update?); putting PVRBetterOverlay back"
    if (Set-OverlaySlot $runtime $record.AppExe) { Restart-Overlay }
} catch {
    Write-Log "repair failed: $_"
    exit 1
}
