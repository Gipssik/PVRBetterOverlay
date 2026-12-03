<#
.SYNOPSIS
  Put PVRBetterOverlay in Pimax's overlay slot (Runtime\pi_overlay.exe). Pimax's own file is archived in
  %ProgramData%\PVRBetterOverlay\originals and kept as pi_overlay.pimax.exe; uninstall.ps1 puts it back.

  From a release zip, the exe is copied to %LOCALAPPDATA%\PVRBetterOverlay\app (-AppDir) and
  Runtime\pi_overlay.exe becomes a symlink to it, so the overlay can update itself without admin rights.
  From a repo checkout, the symlink points at bin\pi_overlay.exe, so later deploys need no admin rights.

  A scheduled task ("PVRBetterOverlay Repair", as SYSTEM) puts the link back if a Pimax Play update
  restores Pimax's overlay; -NoRepairTask skips it.
#>
#Requires -RunAsAdministrator
param([string]$AppDir, [switch]$NoRepairTask, [switch]$Pause)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\common.ps1"

try {
    $runtime = Get-PimaxRuntimeDir
    if (-not (Test-Path -LiteralPath $OurExe)) { throw "Missing $OurExe. Run scripts\deploy.ps1 first." }
    if (-not (Test-IsOurExe $OurExe)) { throw "$OurExe is not a PVRBetterOverlay build." }
    # Downloaded files carry the "from the internet" mark; pi_server launches the exe, so clear it.
    Unblock-File -LiteralPath $OurExe -ErrorAction SilentlyContinue
    Initialize-DataRoot

    if ($IsRelease) {
        # install.cmd passes the signed-in user's folder (an elevated prompt may run as another account).
        if (-not $AppDir) { $AppDir = Join-Path $env:LOCALAPPDATA 'PVRBetterOverlay\app' }
        $AppDir = Get-FullPath $AppDir
        if ($AppDir -eq (Get-FullPath $runtime) -or $AppDir.StartsWith((Get-FullPath $runtime) + '\', 'OrdinalIgnoreCase')) {
            throw "-AppDir must be outside Pimax's folder."
        }
        New-Item -ItemType Directory -Force $AppDir | Out-Null
        $appExe = Join-Path $AppDir 'pi_overlay.exe'
        if (Test-Exists $appExe) {
            if (-not (Test-IsOurExe $appExe)) { throw "$appExe exists and is not PVRBetterOverlay; not replacing it." }
            Remove-StaleCopies $AppDir 'pi_overlay.old-*.exe'
            Move-Item -LiteralPath $appExe (Join-Path $AppDir "pi_overlay.old-$(Get-Date -Format yyyyMMddHHmmss).exe")
        }
        Copy-Item -LiteralPath $OurExe $appExe
        if ((Get-Sha256 $appExe) -ne (Get-Sha256 $OurExe)) { throw "Copying to $appExe failed." }
        Set-Content -LiteralPath (Join-Path $AppDir $ReleaseMarker) -Value 'Release install: the overlay updates itself in this folder.'
        # A manual install supersedes an in-headset update that hasn't settled yet.
        Remove-Item -LiteralPath (Join-Path $AppDir 'update.pending.ini') -Force -ErrorAction SilentlyContinue
        Write-Log "Copied PVRBetterOverlay $((Get-Item $appExe).VersionInfo.ProductVersion) to $appExe"
    } else {
        $appExe = Get-FullPath $OurExe
        # bin\ only changes with deploy.ps1; don't link in a build older than the source.
        $source = [regex]::Match((Get-Content -Raw (Join-Path $RepoRoot 'CMakeLists.txt')), 'project\(\S+ VERSION ([\d.]+)').Groups[1].Value
        $built = (Get-Item -LiteralPath $appExe).VersionInfo.ProductVersion
        if ($source -and $built -ne $source) {
            throw "bin\pi_overlay.exe is version $built, but the source is $source. Run scripts\deploy.ps1 first."
        }
    }

    Copy-MaintenanceScripts
    [void](Set-OverlaySlot $runtime $appExe)
    [pscustomobject]@{
        AppExe = $appExe
        Mode = $(if ($IsRelease) { 'release' } else { 'dev' })
        Version = (Get-Item -LiteralPath $appExe).VersionInfo.ProductVersion
        InstalledAt = (Get-Date -Format s)
    } | ConvertTo-Json | Set-Content -LiteralPath $InstallRecord -Encoding UTF8

    if ($NoRepairTask) { Unregister-RepairTask } else { Register-RepairTask }
    Write-Log "Installed PVRBetterOverlay: $runtime\pi_overlay.exe -> $appExe"
    Write-Host "Pimax's original overlay is archived in $OriginalsDir"
    Restart-Overlay
} catch {
    Write-Log "Install failed: $_"
    Write-Host "Install failed: $_" -ForegroundColor Red
    Wait-IfRequested $Pause
    exit 1
}
Wait-IfRequested $Pause
