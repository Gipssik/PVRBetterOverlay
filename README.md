# PVRBetterOverlay

**A better overlay for Pimax headsets.** All your Windows monitors in VR, laid out exactly like Display
Settings, plus a games library, theater mode, passthrough, recording and quick headset settings. No
SteamVR needed.

PVRBetterOverlay replaces Pimax's in-headset overlay (`pi_overlay.exe`). The Pimax runtime starts it
like the original, draws it over games and sends the home button to it.

![All monitors in VR, arranged like Windows Display Settings, above the clouds](docs/screenshots/desktop.jpg)

> Unofficial community project, not affiliated with or endorsed by Pimax. Developed and tested on a
> **Pimax Crystal Light** with Pimax Play (PVR runtime 1.33) on Windows 11. Other Pimax headsets on the
> same runtime may work but haven't been tested.

## Features

- **Every monitor at once**, each one sharp: each screen is its own compositor layer, sampled straight
  from the desktop pixels. Sizes and positions match Windows' arrangement; curved (wraps around you) or flat.
- **Mouse with your controllers**: point and pull the trigger to click and drag, stick to scroll, B / Y
  for right click. The physical mouse keeps working alongside.
- **Games**: your Pimax Play library with covers. Games start the same way Pimax Play's Play button
  starts them, so per-game profiles still apply.
- **Theater mode**: just the primary screen, big and far away, with dimmed scenery.
- **Passthrough**: Pimax's camera view behind your screens.
- **Screenshot and Record**: PNG / MP4 of the headset view, with system audio and microphone.
- **Settings in the headset**: screen size and distance, Pimax brightness, render quality, Smart
  Smoothing, foveated rendering, Windows audio output / input.
- **Calibrate**: Pimax's room setup and quick floor calibration.
- **Environment**: calm "above the clouds" scenery while no game is running.
- **Screen off when idle**: the headset display turns off after Pimax's timeout (2 min by default)
  without movement, like with Pimax's own overlay.

| Games library | Settings |
|---|---|
| ![Games sheet: the Pimax Play library with covers](docs/screenshots/games.jpg) | ![Settings sheet, Display tab](docs/screenshots/settings.jpg) |
| **Headset settings** | **Theater mode** |
| ![Settings sheet, Headset tab: brightness, render quality, Smart Smoothing, foveated rendering](docs/screenshots/headset-settings.jpg) | ![Theater mode: one large screen, dimmed scenery](docs/screenshots/theater.jpg) |

## Install

**Requirements:** Windows 10 or 11 (64-bit), Pimax Play installed with the headset set up.

1. Download `PVRBetterOverlay-<version>.zip` from [Releases](../../releases) and extract it anywhere.
2. Double-click **`install.cmd`** and allow the administrator prompt (Pimax's folder is protected).
3. Put the headset on. The overlay restarts by itself within a few seconds.

The installer keeps Pimax's original overlay as `pi_overlay.pimax.exe` next to it, so nothing is lost.

**After a Pimax Play update:** an update can put Pimax's own overlay back. Run `install.cmd` again; it
picks up the new original as the backup.

**Update:** extract the new release and run its `install.cmd`. Your settings are kept.

## Uninstall

Double-click **`uninstall.cmd`** (from the release folder) and allow the administrator prompt. It puts
Pimax's original overlay back and restarts it. To remove settings and logs too, delete
`%LOCALAPPDATA%\PVRBetterOverlay`.

Prefer PowerShell? `install.ps1` / `uninstall.ps1` in an administrator PowerShell do the same thing.

## Controls

| Input | Action |
|---|---|
| Home (short press) | show / hide the screens (with no game running the environment stays; in a game everything hides) |
| Home (hold) | recenter the screens in front of you (in a game it only recenters, the overlay stays hidden) |
| Point + trigger | move the Windows cursor, left click / drag |
| B / Y | right click |
| Stick | scroll (vertical and horizontal) |
| Grip + stick up / down | scale all screens together |
| Grip + stick left / right | move the screens closer / farther |

The hand that last pulled its trigger drives the cursor. Moving the physical mouse hands the cursor back
to it (the laser dims); the controller takes over again when you turn it more than ~4° or click with it.
The screens come back automatically when a game exits.

**Toolbar** (below the screens): **Games** · **Theater** · **Passthrough** | **Screenshot** · **Record** |
**Calibrate** · **Settings**, and a clock.

- **Games** slides up the library: point + trigger on a cover launches it, the stick scrolls.
- **Theater**: only the primary screen, bigger and farther away (its own size and distance).
- **Passthrough**: the camera view behind the screens. In a game it replaces the game's view while the
  overlay is shown; hiding the overlay brings the game back.
- **Screenshot**: right-eye PNG to `Pictures\PVRBetterOverlay`. **Record**: MP4 to `Videos\PVRBetterOverlay`.
- **Calibrate**: opens Pimax's room setup (PVRGuardian). Its first screen has **Quick mode** (stand / sit,
  area size, touch the floor) and Custom mode.
- **Settings**:
  - *Display*: size and distance sliders (theater has its own), curved / flat, environment, recenter,
    room setup.
  - *Headset*: brightness, render quality (applies to games started afterwards), Smart Smoothing, foveated
    rendering. These are Pimax Play's global defaults; per-game profiles can override them.
  - *Audio*: the Windows default output / input. The first change remembers what was set before, and
    **Restore previous** puts it back.

## Configuration

Settings live in `%LOCALAPPDATA%\PVRBetterOverlay\settings.ini` (the in-headset sliders write it too). The
log is `overlay.log` in the same folder; please attach it to bug reports.

| Key | Default | Meaning |
|---|---|---|
| `primary_width_m` | 1.5 | width of the primary screen in meters; other screens keep their Windows size relative to it |
| `distance_m` | 1.4 | distance / curve radius |
| `vertical_offset_m` | -0.1 | primary screen center relative to eye height |
| `curved` | 1 | wrap the screens around you (edges touch exactly) instead of one flat wall |
| `srgb` | 1 | treat desktop pixels as sRGB; set 0 if colors look washed out or too dark |
| `environment` | 1 | draw the "above the clouds" scenery when no game runs (0 = Pimax's background) |
| `theater_width_m` / `theater_distance_m` | 3.2 / 2.4 | theater screen size and distance |
| `pointer_pitch_deg` | 0 | tilt the laser if pointing feels off |
| `pointer_smoothing` | 0.5 | 0 = raw, higher = steadier cursor |
| `record_fps` | 60 | recording frame rate |
| `record_bitrate_mbps` | 30 | recording video bitrate |
| `record_system_audio` | 1 | record the Windows default output |
| `record_mic` | 1 | record the Windows default microphone |
| `audio_restore_*` | — | the Windows audio defaults to restore (only present after a change from the overlay) |

The screen-off timeout is Pimax's own setting (`screen_off_timeout_second` in
`%LOCALAPPDATA%\Pimax\runtime\profile.json`, 0 disables it).

## Good to know

- **Recording and screenshots use Pimax's `PimaxToolkit.exe`**, which reports usage to Pimax (it ignores
  the `--no-analytics` flag passed to it), just like when Pimax Play uses it. Block `PimaxToolkit.exe`
  outbound in Windows Firewall if you don't want that. Nothing else talks to the network except
  downloading game covers.
- Text is slightly softer **while recording** (see the mirror workaround below); normal use is unaffected.
- Not replicated from Pimax's overlay: its in-headset Pimax settings menu, the gamepad-emulation mode,
  Pimax notifications, and the play-area boundary for native PVR / OpenXR apps (SteamVR games still get
  SteamVR's chaperone).
- No controller battery levels: querying them through the runtime stalls Pimax's tracking for seconds.

## Building from source

Needs Visual Studio 2022 with *Desktop development with C++* (includes CMake and the Windows SDK).

```powershell
git clone --recurse-submodules https://github.com/Gipssik/PVRBetterOverlay.git
cd PVRBetterOverlay
scripts\deploy.ps1          # build + tests, copies the exe to bin\ (no admin)
scripts\install.ps1         # once, as administrator: backs up Pimax's overlay and links bin\pi_overlay.exe in
scripts\deploy.ps1          # later iterations: rebuild and hot-restart the overlay
scripts\uninstall.ps1       # as administrator: restore Pimax's overlay
scripts\package.ps1         # release zip in dist\ (CI does this for tags)
```

Pushing a `v*` tag that matches the version in `CMakeLists.txt` makes CI build a draft release with the zip.

Diagnostics that don't need the headset on:

```powershell
build\Release\pi_overlay.exe --test-capture <dir>          # BMP per monitor + logged layout
build\Release\pi_overlay.exe --probe                       # connect to the runtime, log what it reports
build\Release\pi_overlay.exe --preview-environment <dir>   # render the environment to env_*.bmp
build\Release\pi_overlay.exe --preview-panel <dir>         # render the toolbar and sheets to *.bmp
build\Release\pi_overlay.exe --games <file>                # list Pimax's game library (launches nothing)
build\Release\pi_overlay.exe --extract-frames <mp4> <dir>  # frames from a recording
```

**Developer commands** drive the running overlay without wearing the headset (that's how the screenshots
above were taken): write commands, one per line, to `%LOCALAPPDATA%\PVRBetterOverlay\command.request`.

```
awake on            keep the display from turning off     controllers off    hide controllers and lasers
recenter full       face the screens squarely             layout 1.7 1.45    primary width / distance (saved)
sheet games         games | settings | none               tab headset        display | headset | audio
theater on          on | off                              show on            on | off
screenshot          right-eye PNG                         record-test        silent 5 s recording
passthrough         toggle
```

## How it works

Pimax's `pi_server.exe` launches `<Pimax>\Runtime\pi_overlay.exe` as its overlay app and restarts it when
it exits. PVRBetterOverlay is built as `pi_overlay.exe` and installed in that slot, so the runtime gives it
the overlay role (drawn over games) and delivers the home button to it. It talks to the runtime through
the native PVR SDK ([`external/PVR`](https://github.com/mbucchia/PVR), `libPVRClient64.dll`).

Per monitor: Windows.Graphics.Capture → GPU copy into a PVR swapchain → one **quad layer**. The compositor
samples the desktop pixels directly, which keeps text as sharp as possible. Lasers and controllers are
drawn in a transparent eye-buffer layer on top; the environment in an opaque one behind. The overlay's
layers are only composited while `show_overlay` is set via `pvr_setIntConfig`, which the runtime resets
when the headset is put on, so the overlay force-toggles it.

Controllers use the real Crystal controller models from Pimax's SteamVR driver
(`SteamVRSupport\drivers\aapvr\resources\rendermodels`), placed like OpenXR games place them: the model's
`openxr_aim` point is aligned with PimaxXR's Crystal aim pose (hand pose, 5° down, 3 cm up, 6 cm forward).

### Built on Pimax's own tools

- **Games** come from Pimax's service (`PiPlayService.dll`: `PiService_GetAppList`), the library Pimax Play
  shows, and launch through `PiService_StartApp`, what Pimax Play's Play button calls, so the per-game
  profile applies. If the service isn't reachable, the game starts from its Steam URL / exe (without the
  profile; the log says so). Covers are cached in `%LOCALAPPDATA%\PVRBetterOverlay\covers`.
- **Recording** runs `Runtime\PimaxToolkit.exe record undistorted --eye RIGHT ...`, the recorder behind
  Pimax Play's capture feature: undistorted right-eye view of everything in the headset plus system audio
  and microphone. Stopping sends `PimaxToolkit record stop` and waits for the MP4 to be finalized.
- **Screenshots**: this toolkit build has no `screenshot` command (Pimax Play's code calls one that isn't
  there), so the overlay runs `PimaxToolkit mirror undistorted <temp> 1` (one side-by-side 2880x1440
  frame) and crops the right eye.
- **Pimax mirror bug workaround:** the runtime's undistorted mirror (what the toolkit captures) draws
  rotated quad layers in the wrong place. While recording or taking a screenshot, the overlay draws the
  screens and panels into its own full-resolution eye buffer ("record mode") instead, which the mirror
  handles correctly.
- **Passthrough** sends `pvr_setIntConfig("toggle_vst", …)`, the same command as Pimax's overlay (values
  alternate because repeats are dropped) and reads the state back from `show_vst`. `pi_vst.exe` provides
  the camera view, but the runtime only composites it where a client submits a texture-less
  `pvrLayerType_VST` layer, so the overlay puts one at the bottom of its layer stack while passthrough is on (over a game only while
  the screens are shown, since the layer covers the game).
- **Headset settings** use `PiService_Get/SetIntConfig` and `PiService_Get/SetAppFloatConfig("global", …)`
  with Pimax Play's keys: `piplay_screen_brightness`, `runtime_pixels_per_display_pixel_rate` (+
  `piplay_display_quality_level` = 3, custom), `runtime_dbg_asw_enable`, `runtime_enable_foveated_rendering`.
  Local dimming is left out on purpose: on the Crystal Light it's a paid feature with a trial timer.
- **Audio switching** uses `IPolicyConfig::SetDefaultEndpoint` (undocumented; what the Sound control panel
  and sound-switcher tools use) for the Console, Multimedia and Communications roles.
- **Room setup** launches `<Pimax>\PVRGuardian\PVRGuardian.exe -screen-fullscreen 0 -screen-height 800
  -screen-width 600 -hideWindow -silent-crashes`, as Pimax Play's "VST Room Setup" does. It runs as a VR
  app, so the overlay steps aside until it exits. (`pvr_calibrateRoomSpace`, used by its Quick mode, isn't
  in the published SDK: it's the v1.32 interface's `reserved2` slot, `(hmd, const pvrVector3f* floorCenter,
  float yaw, const pvrVector2f* boundary, uint32_t count)`.)
- **Screen off when idle** is the overlay's job, not `pi_server`'s: Pimax's overlay sends
  `pvr_setIntConfig("display_blank", 0)` after `screen_off_timeout_second` without headset motion and
  `display_blank = 1` when it moves again (the key is named backwards: 0 = panels off). `pi_server` then
  logs `setScreenState: 0` and enters standby 3 minutes later. PVRBetterOverlay does the same
  (`src/idle.cpp`): head rotation over 1.5° or movement over 1.5 cm, a controller button / trigger / stick,
  or putting the headset on counts as activity. Like Pimax, it goes by motion rather than the proximity
  sensor, which a headset lying on a desk can keep covered.

### Lessons learned

- **Never query controller battery through the runtime** (`pvr_getTrackedDeviceIntProperty(...,
  BatteryPercent_int)`): every call stalled `pi_server`'s camera / IMU pipeline for up to ~10 s (server
  log: `HeadsetPutHmdImuData consume`, `timestamp jump`, `frameDone CLAMPED`), which lagged tracking and
  the whole PC. The service snapshot (`PiService_GetHmdInfo`) has no controller data, and Pimax Play's
  battery values come from a message queue shared with Pimax Play.
- **Replacing the overlay means owning its side jobs.** Headset sleep turned out to be one of them; it
  silently stopped working until the server logs showed that `display_blank` was never sent anymore.

## License

[GPL-3.0](LICENSE). The PVR SDK headers in `external/PVR` are a third-party submodule under their own
terms. "Pimax", "Pimax Play" and "Crystal Light" are trademarks of Pimax; this project only works
alongside their software and doesn't ship any of it.
