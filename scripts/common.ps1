# Shared helpers for the PimaxDesk scripts. Dot-source this file.

$script:RepoRoot = Split-Path -Parent $PSScriptRoot
$script:OurExe = Join-Path $script:RepoRoot 'bin\pi_overlay.exe'

function Get-PimaxRuntimeDir {
    $dir = (Get-ItemProperty 'HKLM:\SOFTWARE\Pimax' -ErrorAction SilentlyContinue).RuntimePath
    if (-not $dir) { $dir = 'C:\Program Files\Pimax\Runtime' }
    if (-not (Test-Path -LiteralPath (Join-Path $dir 'pi_server.exe'))) {
        throw "Pimax runtime not found at $dir. Is Pimax Play installed?"
    }
    return $dir
}

function Test-Exists([string]$Path) {
    # Unlike Test-Path, this also sees a symlink whose target is gone.
    return [bool](Get-Item -LiteralPath $Path -Force -ErrorAction SilentlyContinue)
}

function Test-IsPimaxDesk([string]$Path) {
    $item = Get-Item -LiteralPath $Path -Force -ErrorAction SilentlyContinue
    if (-not $item) { return $false }
    if ($item.LinkType -eq 'SymbolicLink') {
        $target = @($item.Target)[0]
        if (-not (Test-Path -LiteralPath $target)) { return $true }  # dangling link: only we create these
        $item = Get-Item -LiteralPath $target
    }
    return $item.VersionInfo.ProductName -eq 'PimaxDesk'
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
