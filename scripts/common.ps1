# Shared helpers for the PVRBetterOverlay scripts. Dot-source this file.
#
# Safety rules for Pimax's own overlay (Runtime\pi_overlay.exe):
#   - Every file in the overlay slot is classified first (Get-OverlayKind): ours, Pimax's, missing or unknown.
#     Unknown files are never moved, replaced or deleted.
#   - Before Pimax's overlay leaves the slot it's archived by SHA-256 in %ProgramData%\PVRBetterOverlay\originals
#     (never deleted automatically) and kept as Runtime\pi_overlay.pimax.exe; both copies are hash-checked.
#   - Our exe is never written over, or kept as, Pimax's backup.

$script:RepoRoot = Split-Path -Parent $PSScriptRoot
# A release zip has the exe right next to the scripts; a repo checkout has it in bin\ (deploy.ps1).
$script:IsRelease = Test-Path -LiteralPath (Join-Path $PSScriptRoot 'pi_overlay.exe')
$script:OurExe = if ($script:IsRelease) { Join-Path $PSScriptRoot 'pi_overlay.exe' } else { Join-Path $script:RepoRoot 'bin\pi_overlay.exe' }

# Machine-wide state, changeable by administrators only (the repair task runs these scripts as SYSTEM).
$script:DataRoot = Join-Path $env:ProgramData 'PVRBetterOverlay'
$script:OriginalsDir = Join-Path $script:DataRoot 'originals'
$script:OriginalsManifest = Join-Path $script:OriginalsDir 'manifest.csv'
$script:InstallRecord = Join-Path $script:DataRoot 'install.json'
$script:LogFile = Join-Path $script:DataRoot 'maintenance.log'
$script:RepairTaskName = 'PVRBetterOverlay Repair'
# Marks a release install's app folder; the overlay only updates itself in a folder that has it.
$script:ReleaseMarker = 'PVRBetterOverlay.release'
$script:MaintenanceFiles = @('common.ps1', 'repair.ps1', 'uninstall.ps1', 'uninstall.cmd')

function Wait-IfRequested([bool]$Pause) {
    # install.cmd / uninstall.cmd run the script in a new elevated window; keep it open to show the result.
    if ($Pause) { Read-Host 'Press Enter to close' | Out-Null }
}

function Write-Log([string]$Message) {
    Write-Host $Message
    try {
        if (Test-Path -LiteralPath $script:DataRoot) {
            Add-Content -LiteralPath $script:LogFile -Value "[$(Get-Date -Format s)] $Message" -Encoding UTF8
        }
    } catch {}
}

function Get-PimaxRuntimeDir {
    $dir = (Get-ItemProperty 'HKLM:\SOFTWARE\Pimax' -ErrorAction SilentlyContinue).RuntimePath
    if (-not $dir) { $dir = 'C:\Program Files\Pimax\Runtime' }
    if (-not (Test-Path -LiteralPath (Join-Path $dir 'pi_server.exe'))) {
        throw "Pimax runtime not found at $dir. Is Pimax Play installed?"
    }
    return $dir.TrimEnd('\')
}

function Get-PimaxPlayVersion {
    $keys = 'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\*',
            'HKLM:\SOFTWARE\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall\*'
    $entry = Get-ItemProperty $keys -ErrorAction SilentlyContinue |
        Where-Object { $_.DisplayName -match '^Pimax' -and $_.DisplayVersion } | Select-Object -First 1
    if ($entry) { return "$($entry.DisplayName) $($entry.DisplayVersion)" }
    return 'unknown'
}

function Test-Exists([string]$Path) {
    # Unlike Test-Path, this also sees a symlink whose target is gone.
    return [bool](Get-Item -LiteralPath $Path -Force -ErrorAction SilentlyContinue)
}

function Get-FullPath([string]$Path) {
    return [IO.Path]::GetFullPath($Path).TrimEnd('\')
}

function Get-Sha256([string]$Path) {
    return (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant()
}

function Test-IsOurExe([string]$Path) {
    if (-not $Path -or -not (Test-Path -LiteralPath $Path -PathType Leaf)) { return $false }
    # 'PimaxDesk' is this project's former name.
    return (Get-Item -LiteralPath $Path -Force).VersionInfo.ProductName -in @('PVRBetterOverlay', 'PimaxDesk')
}

function Test-LooksLikePimaxOverlay([string]$Path) {
    # Pimax's overlay carries no version info and no signature, so recognize it by what it is: a Windows
    # program that talks to the PVR runtime as its overlay.
    $bytes = [IO.File]::ReadAllBytes($Path)
    if ($bytes.Length -lt 64KB -or $bytes[0] -ne 0x4D -or $bytes[1] -ne 0x5A) { return $false }
    $text = [Text.Encoding]::ASCII.GetString($bytes)
    return $text.Contains('libPVRClient') -and $text.Contains('show_overlay')
}

# 'Missing', 'Ours', 'Pimax' or 'Unknown'.
function Get-OverlayKind([string]$Path) {
    $item = Get-Item -LiteralPath $Path -Force -ErrorAction SilentlyContinue
    if (-not $item) { return 'Missing' }
    if ($item.LinkType) {
        # Only this project puts links in Pimax's folder; a dangling one is ours too.
        $target = @($item.Target)[0]
        if (-not $target -or -not (Test-Path -LiteralPath $target)) { return 'Ours' }
        if (Test-IsOurExe $target) { return 'Ours' }
        return 'Unknown'
    }
    if (Test-IsOurExe $item.FullName) { return 'Ours' }
    if (Test-LooksLikePimaxOverlay $item.FullName) { return 'Pimax' }
    return 'Unknown'
}

function Get-LinkTarget([string]$Path) {
    $item = Get-Item -LiteralPath $Path -Force -ErrorAction SilentlyContinue
    if ($item -and $item.LinkType) { return @($item.Target)[0] }
    return $null
}

function Initialize-DataRoot {
    foreach ($dir in $script:DataRoot, $script:OriginalsDir) {
        if (-not (Test-Path -LiteralPath $dir)) { New-Item -ItemType Directory -Force $dir | Out-Null }
    }
    # The repair task runs scripts from here as SYSTEM, so only administrators may change anything in it.
    $acl = Get-Acl -LiteralPath $script:DataRoot
    $acl.SetAccessRuleProtection($true, $false)
    foreach ($rule in @($acl.Access)) { [void]$acl.RemoveAccessRule($rule) }
    $inherit = [System.Security.AccessControl.InheritanceFlags]'ContainerInherit, ObjectInherit'
    $grants = @(
        @('S-1-5-18', 'FullControl'),       # SYSTEM
        @('S-1-5-32-544', 'FullControl'),   # Administrators
        @('S-1-5-32-545', 'ReadAndExecute') # Users
    )
    foreach ($grant in $grants) {
        $sid = New-Object System.Security.Principal.SecurityIdentifier($grant[0])
        $acl.AddAccessRule((New-Object System.Security.AccessControl.FileSystemAccessRule(
            $sid, $grant[1], $inherit, [System.Security.AccessControl.PropagationFlags]::None, 'Allow')))
    }
    Set-Acl -LiteralPath $script:DataRoot -AclObject $acl
}

# Copies Pimax's overlay into the archive (once per distinct file) and returns its SHA-256.
function Save-PimaxOriginal([string]$Path, [string]$Source) {
    if ((Get-OverlayKind $Path) -ne 'Pimax') { throw "$Path is not Pimax's overlay; not archiving it." }
    Initialize-DataRoot
    $hash = Get-Sha256 $Path
    $dest = Join-Path $script:OriginalsDir "pi_overlay-$($hash.Substring(0, 16)).exe"
    if ((Test-Path -LiteralPath $dest) -and (Get-Sha256 $dest) -eq $hash) { return $hash }
    Copy-Item -LiteralPath $Path $dest -Force
    if ((Get-Sha256 $dest) -ne $hash) {
        Remove-Item -LiteralPath $dest -Force
        throw "Archiving Pimax's overlay failed: the copy in $dest doesn't match."
    }
    [pscustomobject]@{
        Date = (Get-Date -Format s)
        Sha256 = $hash
        Size = (Get-Item -LiteralPath $Path).Length
        PimaxPlay = Get-PimaxPlayVersion
        File = Split-Path -Leaf $dest
        Source = $Source
    } | Export-Csv -LiteralPath $script:OriginalsManifest -Append -NoTypeInformation -Encoding UTF8
    Write-Log "Archived Pimax's overlay ($Source, sha256 $hash) as $dest"
    return $hash
}

# The newest archived Pimax overlay that is still intact, or $null.
function Get-LatestArchivedOriginal {
    if (-not (Test-Path -LiteralPath $script:OriginalsManifest)) { return $null }
    foreach ($row in (Import-Csv -LiteralPath $script:OriginalsManifest | Sort-Object Date -Descending)) {
        $path = Join-Path $script:OriginalsDir $row.File
        if ((Test-Path -LiteralPath $path) -and (Get-Sha256 $path) -eq $row.Sha256) { return $path }
    }
    return $null
}

function Move-Aside([string]$Path, [string]$Dir, [string]$Prefix) {
    $item = Get-Item -LiteralPath $Path -Force
    if ($item.LinkType) {
        Remove-Item -LiteralPath $Path -Force  # removes the link only
    } else {
        # A running exe can't be deleted or overwritten, but it can be renamed.
        Move-Item -LiteralPath $Path (Join-Path $Dir "$Prefix-old-$(Get-Date -Format yyyyMMddHHmmss).exe")
    }
}

# Puts $AppExe (via a symlink) in Pimax's overlay slot, keeping Pimax's overlay safe. Returns $true if anything
# changed. Throws instead of touching files it doesn't recognize.
function Set-OverlaySlot([string]$Runtime, [string]$AppExe) {
    $target = Join-Path $Runtime 'pi_overlay.exe'
    $backup = Join-Path $Runtime 'pi_overlay.pimax.exe'
    if (-not (Test-IsOurExe $AppExe)) { throw "$AppExe is not a PVRBetterOverlay build; refusing to install it." }
    if ((Get-FullPath (Split-Path -Parent $AppExe)) -eq (Get-FullPath $Runtime)) {
        throw "PVRBetterOverlay must not live in Pimax's folder itself ($Runtime)."
    }

    $targetKind = Get-OverlayKind $target
    $backupKind = Get-OverlayKind $backup
    if ($targetKind -eq 'Unknown') {
        throw "$target is neither PVRBetterOverlay nor recognizably Pimax's overlay. Not touching it: move it away or repair Pimax Play first."
    }
    if ($backupKind -eq 'Unknown') {
        throw "$backup is not Pimax's overlay. Not touching it: move it away first."
    }

    if ($targetKind -eq 'Pimax') {
        # First install, or a Pimax Play update put its overlay back.
        $hash = Save-PimaxOriginal $target 'runtime'
        if ($backupKind -eq 'Pimax') {
            [void](Save-PimaxOriginal $backup 'previous backup')
            Remove-Item -LiteralPath $backup -Force
        } elseif ($backupKind -eq 'Ours') {
            Remove-Item -LiteralPath $backup -Force  # our exe is never a backup of Pimax's
        }
        Move-Item -LiteralPath $target $backup
        if ((Get-Sha256 $backup) -ne $hash) { throw "Backup check failed for $backup." }
        Write-Log "Kept Pimax's overlay as $backup"
    } else {
        # Ours or missing: the backup must still be Pimax's overlay.
        if ($backupKind -eq 'Ours') {
            Remove-Item -LiteralPath $backup -Force
            $backupKind = 'Missing'
        }
        if ($backupKind -eq 'Pimax') {
            [void](Save-PimaxOriginal $backup 'backup')
        } else {
            $archived = Get-LatestArchivedOriginal
            if ($archived) {
                Copy-Item -LiteralPath $archived $backup
                Write-Log "Restored the backup of Pimax's overlay from $archived"
            } elseif ($targetKind -eq 'Missing') {
                throw "Neither $target nor a copy of Pimax's overlay exists. Repair Pimax Play first."
            } else {
                Write-Warning "No copy of Pimax's overlay found; uninstalling will need a Pimax Play repair."
            }
        }
        if ($targetKind -eq 'Ours') {
            $link = Get-LinkTarget $target
            if ($link -and (Get-FullPath $link) -eq (Get-FullPath $AppExe)) { return $false }
            Move-Aside $target $Runtime 'pi_overlay.pvrbetteroverlay'
        }
    }
    New-OverlayLink $target $AppExe
    Write-Log "Linked $target -> $AppExe"
    return $true
}

function New-OverlayLink([string]$Path, [string]$Target) {
    New-Item -ItemType SymbolicLink -Path $Path -Target $Target | Out-Null
}

function Copy-MaintenanceScripts {
    Initialize-DataRoot
    if ((Get-FullPath $PSScriptRoot) -eq (Get-FullPath $script:DataRoot)) { return }
    foreach ($file in $script:MaintenanceFiles) {
        Copy-Item -LiteralPath (Join-Path $PSScriptRoot $file) (Join-Path $script:DataRoot $file) -Force
    }
}

function Register-RepairTask {
    $script = Join-Path $script:DataRoot 'repair.ps1'
    $action = New-ScheduledTaskAction -Execute 'powershell.exe' `
        -Argument "-NoProfile -NonInteractive -ExecutionPolicy Bypass -WindowStyle Hidden -File `"$script`""
    $triggers = @(
        (New-ScheduledTaskTrigger -AtStartup),
        (New-ScheduledTaskTrigger -AtLogOn),
        (New-ScheduledTaskTrigger -Once -At (Get-Date).Date -RepetitionInterval (New-TimeSpan -Minutes 10))
    )
    $principal = New-ScheduledTaskPrincipal -UserId 'SYSTEM' -LogonType ServiceAccount -RunLevel Highest
    $settings = New-ScheduledTaskSettingsSet -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries -StartWhenAvailable `
        -ExecutionTimeLimit (New-TimeSpan -Minutes 5) -MultipleInstances IgnoreNew
    Register-ScheduledTask -TaskName $script:RepairTaskName -Action $action -Trigger $triggers -Principal $principal `
        -Settings $settings -Force `
        -Description "Puts PVRBetterOverlay back after a Pimax Play update restores Pimax's pi_overlay.exe (keeping that file archived)." |
        Out-Null
    Write-Log "Registered scheduled task '$($script:RepairTaskName)'"
}

function Unregister-RepairTask {
    if (Get-ScheduledTask -TaskName $script:RepairTaskName -ErrorAction SilentlyContinue) {
        Unregister-ScheduledTask -TaskName $script:RepairTaskName -Confirm:$false
        Write-Log "Removed scheduled task '$($script:RepairTaskName)'"
    }
}

function Read-InstallRecord {
    if (-not (Test-Path -LiteralPath $script:InstallRecord)) { return $null }
    return Get-Content -Raw -LiteralPath $script:InstallRecord | ConvertFrom-Json
}

function Restart-Overlay {
    $procs = Get-Process -Name pi_overlay -ErrorAction SilentlyContinue
    if (-not $procs) {
        Write-Host 'pi_overlay is not running; pi_server will start it with the headset.'
        return
    }
    $procs | Stop-Process -Force
    Write-Host 'Stopped pi_overlay; pi_server restarts it within a few seconds.'
}

function Remove-StaleCopies([string]$Dir, [string]$Pattern) {
    # Old copies can't be deleted while still running; they're retried on the next run.
    Get-ChildItem -LiteralPath $Dir -Filter $Pattern -Force -ErrorAction SilentlyContinue |
        Remove-Item -Force -ErrorAction SilentlyContinue
}
