# Security policy

## Reporting a vulnerability

Use **[Report a vulnerability](https://github.com/Gipssik/PVRBetterOverlay/security/advisories/new)** on the
Security tab. It reaches the maintainer privately. Please don't open a public issue for a security problem.

Include what an attacker can do, the steps or a proof of concept, and the version (Settings > Updates, or the
first line of `overlay.log`).

PVRBetterOverlay is maintained by one person in their spare time. Expect a first answer within 7 days
(best effort), and a fix in the next release once the problem is confirmed. You'll be credited in the
advisory unless you'd rather not be.

## Supported versions

Only the latest published release. Installed overlays update themselves to it (Settings > Updates), so
fixes aren't backported.

## In scope

- **The updater and the release chain**: how the overlay finds, downloads, checks and installs a new
  `pi_overlay.exe` (`src/updater.cpp`, `src/updatecore.cpp`), and the workflow that builds releases
  (`.github/workflows/build.yml`).
- **The install scripts** (`scripts/`): they run as administrator, register the "PVRBetterOverlay Repair"
  task that runs as SYSTEM, and protect `%ProgramData%\PVRBetterOverlay` with an ACL (only administrators
  can write there). Anything that lets a normal user get code run with those rights is in scope.
- **Input the overlay parses**: JSON from the GitHub API, game cover images downloaded from the URLs in
  Pimax Play's library, plugin `.zip` files and `plugin.json`, and Le Mans Ultimate's local REST API
  (`http://localhost:6397`).

## Not a vulnerability

- **What a plugin does.** A plugin is a program the overlay starts with your rights, the same as any program
  you run yourself; installing one means trusting it (see [docs/plugins.md](docs/plugins.md)). A plugin that
  can do harm is not a bug in the overlay. A way for a plugin to get more rights than yours, or to get
  installed or switched on without you, is.
- Problems that need an attacker who can already write to your user profile or run code as you.
- `PimaxToolkit.exe` (Pimax's, used for recording) reporting usage to Pimax; see "Good to know" in the README.

## Checking a download

Each release has `pi_overlay.exe.sha256` next to `pi_overlay.exe`. In PowerShell:

```powershell
(Get-FileHash pi_overlay.exe -Algorithm SHA256).Hash   # compare with pi_overlay.exe.sha256
```

Releases after v0.7.0 also carry a build provenance attestation: proof that the zip and the exe were built by
this repository's workflow from the tagged commit. With the [GitHub CLI](https://cli.github.com/):

```powershell
gh attestation verify pi_overlay.exe --repo Gipssik/PVRBetterOverlay
gh attestation verify PVRBetterOverlay-<version>.zip --repo Gipssik/PVRBetterOverlay
```
