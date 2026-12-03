<#
.SYNOPSIS
  Put Pimax's original pi_overlay.exe back (from pi_overlay.pimax.exe, or from the archive in
  %ProgramData%\PVRBetterOverlay\originals if that's gone), remove the repair task and the app folder.
  The archive of Pimax's originals is kept unless -Purge is given. Settings and logs in
  %LOCALAPPDATA%\PVRBetterOverlay are kept.
#>
#Requires -RunAsAdministrator
param([switch]$Purge, [switch]$Pause)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\common.ps1"

try {
    $runtime = Get-PimaxRuntimeDir
    $target = Join-Path $runtime 'pi_overlay.exe'
    $backup = Join-Path $runtime 'pi_overlay.pimax.exe'
    $record = Read-InstallRecord

    $targetKind = Get-OverlayKind $target
    if ($targetKind -eq 'Unknown') {
        throw "$target is neither PVRBetterOverlay nor recognizably Pimax's overlay. Not touching it."
    }
    $backupKind = Get-OverlayKind $backup
    if ($targetKind -eq 'Pimax') {
        Unregister-RepairTask
        Write-Log "pi_overlay.exe is already Pimax's (a Pimax Play update probably restored it)."
        if ($backupKind -eq 'Pimax') {
            [void](Save-PimaxOriginal $backup 'backup')
            Remove-Item -LiteralPath $backup -Force
        }
    } else {
        $source = if ($backupKind -eq 'Pimax') { $backup } else { Get-LatestArchivedOriginal }
        if (-not $source) {
            throw "No copy of Pimax's overlay found (neither $backup nor the archive in $OriginalsDir). Repair Pimax Play to get it back."
        }
        # Before touching the slot, so the task can't link us back in halfway through.
        Unregister-RepairTask
        $hash = if ($source -eq $backup) { Save-PimaxOriginal $backup 'backup' } else { Get-Sha256 $source }
        if ($targetKind -eq 'Ours') { Move-Aside $target $runtime 'pi_overlay.pvrbetteroverlay' }
        if ($source -eq $backup) { Move-Item -LiteralPath $backup $target } else { Copy-Item -LiteralPath $source $target }
        if ((Get-OverlayKind $target) -ne 'Pimax' -or (Get-Sha256 $target) -ne $hash) {
            throw "Restoring $target failed; Pimax's overlay is still in $OriginalsDir."
        }
        if ($backupKind -eq 'Ours') { Remove-Item -LiteralPath $backup -Force }
        Write-Log "Restored Pimax's overlay at $target (from $source)"
        Restart-Overlay
    }

    Start-Sleep -Seconds 2
    Remove-StaleCopies $runtime 'pi_overlay.*-old-*.exe'

    # A release install's app folder: only the files PVRBetterOverlay puts there.
    if ($record -and $record.Mode -eq 'release') {
        $appDir = Split-Path -Parent $record.AppExe
        if (Test-Path -LiteralPath (Join-Path $appDir $ReleaseMarker)) {
            foreach ($pattern in 'pi_overlay*.exe', 'pi_overlay.download', 'update.pending.ini', $ReleaseMarker) {
                Remove-StaleCopies $appDir $pattern
            }
            if (-not (Get-ChildItem -LiteralPath $appDir -Force)) { Remove-Item -LiteralPath $appDir -Force }
            Write-Log "Removed $appDir"
        }
    }

    Remove-Item -LiteralPath $InstallRecord -Force -ErrorAction SilentlyContinue
    if ($Purge) {
        Remove-Item -LiteralPath $DataRoot -Recurse -Force -ErrorAction SilentlyContinue
        Write-Host "Removed $DataRoot, including the archive of Pimax's overlays."
    } else {
        foreach ($file in $MaintenanceFiles) {
            Remove-Item -LiteralPath (Join-Path $DataRoot $file) -Force -ErrorAction SilentlyContinue
        }
        Write-Host "Kept the archive of Pimax's overlays in $OriginalsDir (uninstall.ps1 -Purge removes it)."
    }
    Write-Host 'Settings and logs stay in %LOCALAPPDATA%\PVRBetterOverlay; delete that folder to remove them too.'
} catch {
    Write-Log "Uninstall failed: $_"
    Write-Host "Uninstall failed: $_" -ForegroundColor Red
    Wait-IfRequested $Pause
    exit 1
}
Wait-IfRequested $Pause
