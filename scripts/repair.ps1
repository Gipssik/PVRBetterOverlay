<#
.SYNOPSIS
  Run by the "PVRBetterOverlay Repair" scheduled task (as SYSTEM: at startup, at logon and every 10
  minutes). If a Pimax Play update has put Pimax's own pi_overlay.exe back, archives that file, keeps it
  as pi_overlay.pimax.exe and links PVRBetterOverlay in again. Does nothing (and logs nothing) otherwise,
  or while the overlay's "Stay installed" switch is off (auto_repair=0 in its settings.ini).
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

    # Switched off in the overlay (Settings > Overlay > Stay installed). Installs from before DataDir was
    # recorded: a release install's app folder is <DataDir>\app.
    $dataDir = $record.DataDir
    if (-not $dataDir -and $record.AppExe -match '\\PVRBetterOverlay\\app\\pi_overlay\.exe$') {
        $dataDir = Split-Path -Parent (Split-Path -Parent $record.AppExe)
    }
    if ($dataDir) {
        $ini = Join-Path $dataDir 'settings.ini'
        if ((Test-Path -LiteralPath $ini) -and (Select-String -LiteralPath $ini -Pattern '^\s*auto_repair\s*=\s*0\s*$' -Quiet)) { return }
    }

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
