# Contributing

Thanks for helping. Bug reports with a log are as useful as code: see the issue form.

## Before you start

- **For anything bigger than a small fix, open an issue or a [discussion](https://github.com/Gipssik/PVRBetterOverlay/discussions)
  first**, so we agree on the approach before you spend time on it.
- **Keep a pull request narrow**: one feature or one fix. Two features are two pull requests, even if they
  touch the same files. Narrow PRs get reviewed and merged faster.
- **New dependencies need a discussion first**: a submodule, a library, or a new network endpoint. Today the
  overlay talks only to the GitHub API (updates), the game cover URLs in Pimax Play's library, and localhost
  (Le Mans Ultimate's REST API). Keep it that way unless there's a good reason.

## Building

Needs Visual Studio 2022 or newer with *Desktop development with C++* (it includes CMake and the Windows SDK).

```powershell
git clone --recurse-submodules https://github.com/Gipssik/PVRBetterOverlay.git
# already cloned without it? run this once in the repository:
git submodule update --init
```

Without the submodule (`external/PVR`) the build fails with
`C1083: Cannot open include file: 'PVR_API.h'`.

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure   # the same tests CI runs
```

The build has to stay free of warnings at `/W4`. CI builds and tests every pull request; it must be green.

## Trying it on a headset

`scripts\deploy.ps1` builds, runs the tests, copies the exe to `bin\` and restarts the overlay (no admin
needed once `scripts\install.ps1` has linked it in). See
[Building from source](README.md#building-from-source) for the scripts and the diagnostics that don't need the
headset on, such as `--probe` and the `--preview-*` renders. The log is
`%LOCALAPPDATA%\PVRBetterOverlay\overlay.log` (see [Configuration](README.md#configuration)).

In the pull request, say what you tried it on: the headset model, the controllers, and the tracking
(Crystal's inside-out cameras or Lighthouse base stations). If you couldn't try something, say so.

## Things to avoid

- **Asking the runtime for things every frame.** Some calls are expensive for `pi_server`: reading a
  controller's battery stalls tracking for seconds (see the comment at the top of `src/system/pimaxplay.h`
  and "Lessons learned" in the README). Ask once, or rarely, and cache the answer.
- **Blocking work on the render thread**: network requests, file I/O that can wait, starting processes. Do it
  on a worker thread and hand the result over.
- **Changing what users without your feature see.** A new feature should be opt-in, or leave the defaults
  as they are, unless the change is the point of the PR (then say so).

## Style

Follow the code around your change: naming, formatting, file layout. Comments explain *why*, not what the
next line does. If a setting or a behavior changes, update the README or `docs/` in the same PR.

## License

PVRBetterOverlay is GPL-3.0. By contributing you agree that your contribution is licensed under the same
license (inbound = outbound). No CLA or sign-off is needed.

## Conduct

This project follows the [Code of Conduct](CODE_OF_CONDUCT.md). For security problems see
[SECURITY.md](SECURITY.md) instead of opening an issue.
