# PimaxDesk

A replacement for Pimax's in-headset overlay (`pi_overlay.exe`) on the Pimax Crystal Light, aiming for a
Virtual Desktop-style experience: **every Windows monitor visible at once, laid out exactly like
Display Settings, scaled together**, without SteamVR.

## How it hooks in

Pimax's `pi_server.exe` launches `<Pimax>\Runtime\pi_overlay.exe` as its overlay app and restarts it if it
exits. PimaxDesk is built as `pi_overlay.exe` and installed in that slot, so the Pimax runtime starts it,
gives it the overlay role (drawn over games) and delivers the home button to it. It talks to the runtime
through the native PVR SDK (`external/PVR`, `libPVRClient64.dll`).

Per monitor: Windows.Graphics.Capture → GPU copy into a PVR swapchain → one **quad layer**. The compositor
samples the desktop pixels directly, which keeps text as sharp as possible.

## Build and install

```powershell
scripts\deploy.ps1                 # build + test + copy to bin\ (no admin)
scripts\install.ps1                # as admin, once: backs up Pimax's overlay, links ours in
scripts\deploy.ps1                 # later iterations: rebuild and hot-restart the overlay
scripts\uninstall.ps1              # as admin: restore Pimax's overlay
```

A Pimax Play update may put its own `pi_overlay.exe` back; run `install.ps1` again (it refreshes the backup).

Diagnostics without the headset:

```powershell
build\Release\pi_overlay.exe --test-capture <dir>   # BMP per monitor + logged layout
build\Release\pi_overlay.exe --probe                # connect to the runtime, log what it reports
build\Release\pi_overlay.exe --preview-environment <dir>  # render the environment to env_*.bmp
build\Release\pi_overlay.exe --preview-panel <dir>        # render the toolbar + games sheet to *.bmp
build\Release\pi_overlay.exe --games <file>               # list Pimax's game library (launches nothing)
```

Logs: `%LOCALAPPDATA%\PimaxDesk\pimaxdesk.log`. Settings: `%LOCALAPPDATA%\PimaxDesk\settings.ini`.

## Controls

| Input | Action |
|---|---|
| Home (short press) | show / hide the screens (with no game running, the environment stays; in a game, everything hides) |
| Home (hold) | recenter screens in front of you |
| Point + trigger | move the Windows cursor, left click / drag |
| B / Y | right click |
| Stick | scroll (vertical and horizontal) |
| Grip + stick up/down | scale all screens together (fine adjustment) |
| Grip + stick left/right | move screens closer / farther |

**Toolbar** (below the screens): **Games** · **Theater** · **Passthrough** | **Screenshot** · **Record** |
**Calibrate** · **Settings**, plus a clock on the right.

- **Games** slides up the library; point + trigger on a cover launches it, the stick scrolls.
- **Theater**: only the primary screen, bigger and farther away (its own size/distance), clouds dimmed.
- **Passthrough**: Pimax's camera view behind the screens.
- **Screenshot**: right-eye PNG to `Pictures\PimaxDesk`. **Record**: MP4 to `Videos\PimaxDesk`.
- **Calibrate**: opens Pimax's room setup (PVRGuardian, same as *Settings → Room setup*). Its first screen
  has **Quick mode**, Pimax's quick calibration (stand/sit, area size, touch the floor), and Custom mode.
- **Settings** sheet:
  - *Display*: size and distance sliders (theater's own while theater is on), curved/flat, environment,
    recenter, room setup.
  - *Headset*: Pimax brightness, render quality (games started afterwards), Smart Smoothing, foveated
    rendering. These are Pimax Play's global defaults; per-game profiles can override them.
  - *Audio*: pick the Windows default output / input (sets the default **and** communications device).
    The first change remembers what was set before; **Restore previous** puts it back (stored in
    `settings.ini`, so it survives restarts).

Controllers are drawn with the real Crystal controller models from Pimax's SteamVR driver
(`SteamVRSupport\drivers\aapvr\resources\rendermodels`), placed like OpenXR games place them: the model's
esources
endermodels`), placed like OpenXR games place them: the model's
`openxr_aim` point is aligned with PimaxXR's Crystal aim pose (hand pose, 5 degrees down, 3 cm up, 6 cm forward).

The hand that last pulled its trigger is the active hand. The physical mouse always wins: moving it hands
the cursor back to the mouse (the laser dims), and the controller takes it again once you turn it more
than ~4° or click with it. The overlay also reappears automatically when a game exits.

## Settings (`settings.ini`)

| Key | Default | Meaning |
|---|---|---|
| `primary_width_m` | 1.5 | width of the primary screen in VR; every other screen keeps its Windows size relative to it |
| `distance_m` | 1.4 | distance / curve radius |
| `vertical_offset_m` | -0.1 | primary screen center relative to eye height |
| `curved` | 1 | wrap screens around you (edges touch exactly) instead of one flat wall |
| `srgb` | 1 | treat desktop pixels as sRGB; set 0 if colors look washed out or too dark |
| `environment` | 1 | draw the "above the clouds" environment when no game is running (0 = Pimax's background) |
| `record_fps` | 60 | recording frame rate |
| `record_bitrate_mbps` | 30 | recording video bitrate |
| `record_system_audio` | 1 | record the Windows default output device |
| `record_mic` | 1 | record the Windows default microphone |
| `theater_width_m` / `theater_distance_m` | 3.2 / 2.4 | theater mode screen size and distance |
| `audio_restore_*` | — | Windows audio defaults to restore (present only after PimaxDesk changed them) |

## Games and recording: built on Pimax's own tools

- **Games** come from Pimax's service (`PiPlayService.dll`: `PiService_GetAppList`), the same library Pimax
  Play shows, and launch through `PiService_StartApp`, exactly what Pimax Play's Play button calls, so the
  per-game profile is applied the same way. If Pimax's service isn't reachable, the game is started directly
  from its Steam URL / exe (without the profile; the log says so). Covers are cached in
  `%LOCALAPPDATA%\PimaxDesk\covers`.
- **Recording** runs `Runtime\PimaxToolkit.exe record undistorted --eye RIGHT ...`, Pimax's recorder that
  Pimax Play's capture feature uses: undistorted right-eye view of everything in the headset (game,
  screens, environment) plus system audio and mic from the Windows defaults. Stopping sends
  `PimaxToolkit record stop` and waits for the MP4 to be finalized. Files go to `Videos\PimaxDesk`.
  PimaxDesk passes `--no-analytics`, but the toolkit **ignores it** (its log still says `Analytics ... enabled=1`,
  including in the capture daemon it spawns), so it reports usage to Pimax like Pimax Play does. Block
  `PimaxToolkit.exe` outbound in Windows Firewall to stop that.
- **Pimax mirror bug workaround:** the runtime's undistorted mirror (what the toolkit records) draws
  rotated quad layers in the wrong place (positions rotated backwards: angled screens and the tilted
  toolbar end up near the middle of the view). While a recording runs, PimaxDesk therefore draws the
  screens and panels into its own full-resolution eye buffer ("record mode") instead of quad layers, which
  the mirror handles correctly. Text in the headset is slightly softer during recording only.
  Self-test: touch `%LOCALAPPDATA%\PimaxDesk\record-test.request` for a silent 5 s recording, then
  `pi_overlay.exe --extract-frames <mp4> <dir>` to inspect it.
- **Passthrough** sends `pvr_setIntConfig("toggle_vst", …)`, the same command as Pimax's overlay (any new
  value toggles; values alternate because repeats are dropped), and reads the state back from `show_vst`
  (`support_vst` > 0 = available). `pi_vst.exe` provides the camera view, but the runtime only composites
  it where a client submits a texture-less `pvrLayerType_VST` layer (`vst_layer_exist`), so PimaxDesk puts
  one at the bottom of its layer stack while passthrough is on (and no game is in front). Self-test: touch
  `%LOCALAPPDATA%\PimaxDesk\vst-test.request`.
- **Headset settings** use `PiService_Get/SetIntConfig` and `PiService_Get/SetAppFloatConfig("global", …)`
  with Pimax Play's keys: `piplay_screen_brightness`, `runtime_pixels_per_display_pixel_rate` (+
  `piplay_display_quality_level` = 3, custom), `runtime_dbg_asw_enable`, `runtime_enable_foveated_rendering`.
  Local dimming is left out on purpose: on the Crystal Light it's a paid feature with a trial timer.
- **Screenshots**: this toolkit build has no `screenshot` command (Pimax Play's code calls one that isn't
  there), so PimaxDesk runs `PimaxToolkit mirror undistorted <temp> 1` (one side-by-side frame, 2880x1440),
  crops the right eye's content and saves it as PNG. Record mode is on meanwhile (same mirror bug).
- **Audio switching** uses `IPolicyConfig::SetDefaultEndpoint` (undocumented; what the Sound control panel
  and sound-switcher tools use) for the Console, Multimedia and Communications roles.
- **Room setup** launches `<Pimax>\PVRGuardian\PVRGuardian.exe -screen-fullscreen 0 -screen-height 800
  -screen-width 600 -hideWindow -silent-crashes`, exactly as Pimax Play's "VST Room Setup" does (floor,
  play area and boundary for inside-out tracking). It runs as a VR app, so the overlay steps aside until it
  exits.
- **Quick calibration**: Pimax overlay's own "Quick room setting" is a window inside `pi_overlay.exe`, so it
  goes away with it. PVRGuardian has the same flow as its Quick mode (stand 1.6 m / sit 1.3 m below the
  head, size 1.0 / 1.2 / 1.5 m, then `pvr_calibrateRoomSpace`), but no command line to open it directly, so
  the toolbar's Calibrate button opens PVRGuardian at its mode choice. (`pvr_calibrateRoomSpace` isn't in the
  published SDK: it's the v1.32 interface's `reserved2` slot, `(hmd, const pvrVector3f* floorCenter,
  float yaw, const pvrVector2f* boundary, uint32_t count)`.)
- Not replicated: Pimax overlay's **boundary drawing**: Pimax's overlay rendered the play-area
  boundary for native PVR/OpenXR apps (SteamVR apps get SteamVR's own chaperone). PimaxDesk doesn't draw
  it yet; irrelevant while `disable_room_boundary` is on.
- **Headset sleep** is driven by the overlay, not by `pi_server.exe`: Pimax's `pi_overlay.exe` sends
  `pvr_setIntConfig("display_blank", 0)` after `screen_off_timeout_second` (runtime `profile.json`, 120 s)
  without headset motion, and `display_blank = 1` when it moves again (the key is named backwards: 0 = panels
  off). `pi_server` then logs `setScreenState: 0` and enters standby 3 minutes later. PimaxDesk does the same
  (`src/idle.cpp`): head rotation over 1.5° or movement over 1.5 cm, a controller button/trigger/stick, or
  putting the headset on counts as activity. It goes by motion, not the proximity sensor, like Pimax. Before
  this existed, the screens never turned off with PimaxDesk installed.
| `pointer_pitch_deg` | 0 | tilt the laser if pointing feels off |
| `pointer_smoothing` | 0.5 | 0 = raw, higher = steadier cursor |

## Lessons learned

- **Never query controller battery through the runtime** (`pvr_getTrackedDeviceIntProperty(...,
  BatteryPercent_int)`): every call stalled `pi_server`'s camera/IMU pipeline for up to ~10 s (server log:
  `HeadsetPutHmdImuData consume`, `timestamp jump`, `frameDone CLAMPED`), which lagged tracking and the
  whole PC. Polling every 5 s caused ~6 stalls a minute; with it removed: zero. The service snapshot
  (`PiService_GetHmdInfo`) has no controller data, and Pimax Play's battery values come from a message
  queue (`PiService_PollMessage`) shared with Pimax Play, so PimaxDesk shows no battery levels.

## Status and roadmap

**M1 (done, verified on headset):** hook, multi-monitor quads in Windows layout, group scale/distance,
home toggle/recenter, mouse via controllers. Note: the overlay's layers are only composited while
`show_overlay` is set via `pvr_setIntConfig`.

- **M2 (in progress):** physical mouse coexists with controllers; laser + hit dot in a transparent eye-buffer
  layer on top of the screens; Direct2D control panel (quad layer) with recenter / curve / size;
  procedural "above the clouds" environment in an opaque eye-buffer layer behind the screens (only while
  no game is in front). The overlay re-shows and recenters when the headset is put on (the runtime
  resets `show_overlay` on mount, and repeated identical values are ignored, so it's force-toggled).
  Later: per-screen pinning/hiding, curved (cylinder) layers.
- **M3:** record button: PVR mirror texture → Media Foundation H.264/HEVC + WASAPI loopback audio → MP4.

What Pimax's overlay did that PimaxDesk doesn't (yet): the in-headset Pimax settings menu, the PVRM
gamepad-emulation mode, Pimax notifications.

### First run checklist

1. Install, put the headset on, check `pimaxdesk.log` for `entering frame loop` and `visible app pid`.
2. Press home: the log shows `buttons L=0x.. R=0x..` (button bitmasks); `0x0001` is the system/home button.
3. Start a game, press home: the screens should appear over the game.
