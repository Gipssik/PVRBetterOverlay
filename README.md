# PVRBetterOverlay

**A better overlay for Pimax headsets.** All your Windows monitors in VR, laid out exactly like Display
Settings, plus a games library, theater mode, passthrough, recording and quick headset settings. No
SteamVR needed.

PVRBetterOverlay replaces Pimax's in-headset overlay (`pi_overlay.exe`). The Pimax runtime starts it
like the original, draws it over games and sends the home button to it.

![All monitors in VR, arranged like Windows Display Settings, above the clouds](docs/screenshots/desktop.jpg)

> Unofficial community project, not affiliated with or endorsed by Pimax. Developed and tested on a
> **Pimax Crystal Light** with Pimax Play (PVR runtime 1.33) on Windows 11. Other Pimax headsets on the
> same runtime may work but haven't been tested. Lighthouse tracking with Valve Index controllers or Vive
> wands is **experimental**; see [Lighthouse tracking](#lighthouse-tracking).

## Features

- **Every monitor at once**, each one sharp: each screen is its own compositor layer, sampled straight
  from the desktop pixels. Sizes and positions match Windows' arrangement; curved (wraps around you) or flat.
- **Single windows next to your screens**: show Discord, a browser, OBS or any other window on its own,
  beside the screens, and move and resize it with the laser. It shows even while it's covered on the desktop,
  and clicking it brings it to the front. **Pin** it to keep it over your games, in place or with your head;
  set its opacity. Grip + trigger on a window on a monitor pulls it out. Windows are remembered and come back
  when their app opens them again.
- **Mouse with your controllers**: point and pull the trigger to click and drag, stick to scroll, B / Y
  for right click. The physical mouse keeps working alongside.
- **Virtual keyboard**: a full keyboard below the toolbar. Keys can be held with the trigger or latched with
  a stick click, so shortcuts like Ctrl+Shift+Esc work; slide from Shift to a letter for one capital. Key
  labels follow your Windows input language, and a globe key switches it. Optional **swipe typing**: draw
  through a word's letters with the laser (English and Ukrainian).
- **Games**: your Pimax library with covers. Games start the same way Pimax's Play button starts them,
  so per-game settings still apply. The gear on a tile sets that game's own render quality, Quad Views,
  Center Rendering, Smart Smoothing and half frame rate.
- **Theater mode**: just the primary screen, big and far away, with dimmed scenery.
- **Passthrough**: Pimax's camera view behind your screens.
- **Screenshot and Record**: PNG / JPEG / MP4 of the headset view, with system audio and microphone, using
  Pimax Play's own capture settings (resolution, frame rate, bitrate...), which Settings > Recording edits too.
- **Pimax settings and EVO profiles in the headset**: brightness, local dimming, render quality, Quad
  Views, Center Rendering, Smart Smoothing; switch, save, revert, create and delete Pimax EVO profiles
  without taking the headset off.
- **Settings in the headset**: screen size and distance, headset volume, Windows audio output / input.
- **System widgets**: FPS and frame time (green at the headset's refresh rate, "SS" while Smart Smoothing
  runs), a frame time graph, frame rate stability (average, 1% low, time at full rate), the headset's Pimax
  settings, GPU (load, VRAM, temperature, clock, power, fan), CPU (load, busiest thread, clock, power, temperature), power
  draw and energy used, memory, a
  one-line summary, a clock and the session time with a break reminder. They show whenever the screens are
  hidden, in a game or not.
- **Sim racing widgets over your game**: delta, lap times, relative, standings, fuel / energy, tyres,
  inputs, gear & revs, a proximity radar and damage for Le Mans Ultimate, ported from
  [TinyPedal](https://github.com/TinyPedal/TinyPedal). Grab them with the laser to place them in the cockpit
  or pin them to your view, resize them by a corner; presets that switch with the game.
- **Themes for the widgets**: Standard, Detailed (everything, compact), Large (the key numbers, big) and
  Minimal (just the numbers), each with a panel or transparent. One for all of a plugin's widgets, or a different
  one for any of them.
- **Plugins**: the widgets come in plugins, each with its own page (widgets, look, presets, settings).
  Other programs can add plugins (any language; they draw into shared memory). Import them from
  Downloads, switch them on and off in the headset. See [docs/plugins.md](docs/plugins.md).
- **Shortcuts**: a keyboard key and an alternative (a key, or a button on a wheel, button box or Xbox-style
  controller) for showing / hiding the overlay, recentering, hands-free mode, hiding the widgets or the
  pinned windows, passthrough, theater, screenshots and recording. They work over games too. Recenter
  does what holding Home does: the game, SteamVR, the widgets and the windows line up together, so the button
  doesn't need to be bound to the game's own "Center VR" as well. Nothing is bound by default.
- **Hands-free mode**: no controllers needed. Look at something and press both of the headset's volume
  buttons to click it; hold them 1 s to show or hide the overlay, 2 s to hold down (drag a slider, move a
  widget or a window, hold the mouse button on a screen). Progress rings in the middle of the view show
  which one letting go does.
- **Headset volume buttons**: they turn the headset's volume (in 5% steps, repeating while held), as in
  Pimax's own overlay, and the volume shows for a moment, over games too. A change from Windows shows the
  same way.
- **Calibrate**: Pimax's room setup and quick floor calibration.
- **Environment**: calm "above the clouds" scenery while no game is running, or a picture of your own
  (Settings > Display > Choose a picture): any photo, or a 360° panorama that surrounds you. You pick it in
  the overlay itself, with the controllers.
- **Screen off when idle**: the headset display turns off after Pimax's timeout (2 min by default)
  without movement, like with Pimax's own overlay.
- **Updates from the headset**: new releases show up in Settings > Updates; "Update now" installs them
  without leaving VR.

| Games library (the gear opens a game's settings) | A game's own Pimax settings |
|---|---|
| ![Games sheet: the Pimax library with covers and a gear on each tile](docs/screenshots/games.jpg) | ![A game's settings: render quality, Quad Views, Center Rendering, Smart Smoothing, half frame rate](docs/screenshots/game-settings.jpg) |
| **Quality: render quality, Quad Views, Center Rendering, EVO profile** | **Pimax EVO profiles: switch or delete** |
| ![Settings sheet, Quality tab](docs/screenshots/quality.jpg) | ![The profile list with delete buttons](docs/screenshots/profiles.jpg) |
| **New profile, named on the virtual keyboard** | **Headset: volume, brightness, local dimming** |
| ![New profile name typed on the virtual keyboard, with game-name suggestions](docs/screenshots/new-profile.jpg) | ![Settings sheet, Headset tab](docs/screenshots/headset-settings.jpg) |
| **Shortcuts: a key and a wheel, button box or gamepad button per action** | **Overlay: hands-free mode, screens to you, stay installed** |
| ![Settings sheet, Shortcuts tab: show / hide overlay on Ctrl+Alt+O and a wheel button, recenter on F12 and another wheel button](docs/screenshots/shortcuts.jpg) | ![Settings sheet, Overlay tab: hands-free mode, screens to you and stay installed](docs/screenshots/overlay-settings.jpg) |
| **Hands-free: both volume buttons held, the ring fills** | **The headset volume, shown when it changes** |
| ![The hands-free ring in the middle of the view: the inner ring is full, the outer one fills](docs/screenshots/hands-free.jpg) | ![The volume indicator over the screens: 60%](docs/screenshots/volume.jpg) |
| **Recording: Pimax Play's capture settings, shared with Play** | **A window minimized on the PC keeps its last image** |
| ![Settings sheet, Recording tab: resolution, aspect ratio, eye, frame rate, bitrate, microphone, watermark, screenshot eye and image format](docs/screenshots/recording-settings.jpg) | ![A chat window in VR, dimmed, with a card: Minimized on the PC, not updating until it's restored](docs/screenshots/window-minimized.jpg) |
| **Display settings** | **Theater mode** |
| ![Settings sheet, Display tab](docs/screenshots/settings.jpg) | ![Theater mode: one large screen, dimmed scenery](docs/screenshots/theater.jpg) |
| **Sim racing widgets in Le Mans Ultimate: radar, lap times, fuel, tyres, damage** | **Relative and standings by the A-pillar** |
| ![Le Mans Ultimate cockpit with the radar over the track and lap times, fuel / energy, tyres and damage widgets by the dashboard](docs/screenshots/racing.jpg) | ![Le Mans Ultimate cockpit with the relative widget above the A-pillar](docs/screenshots/racing-relative.jpg) |
| **The damage widget in each theme** | **A widget with its own theme** |
| ![The damage widget in the Standard, Detailed, Large and Minimal themes after a crash: damaged body parts, suspension, a puncture and the lost rear wing](docs/screenshots/damage-widget.jpg) | ![The Damage widget's page: As global or one of the four themes, each pictured with the widget](docs/screenshots/widget-theme.jpg) |
| **OBS's undocked chat beside the screens, added from the Windows sheet** | **A window's settings: over games, where it stays, opacity** |
| ![OBS's chat window in VR to the left of the screens, with its bar and corner handles, and the Windows sheet's Add a window tab](docs/screenshots/windows.jpg) | ![A window's page in the Windows sheet: over games, in place or with your head, opacity, reset position, show on desktop, remove](docs/screenshots/window-settings.jpg) |
| **System widgets arranged from the System plugin's page** | **A widget's settings** |
| ![System widgets around the System plugin's page: frame time, summary, FPS, clock, GPU, stability, memory, CPU, session and headset](docs/screenshots/system-widgets.jpg) | ![Inputs widget settings: stays, opacity, locked, pedals, steering, clutch](docs/screenshots/widget-settings.jpg) |

## Install

**Requirements:** Windows 10 or 11 (64-bit), Pimax Play installed with the headset set up.

1. Download `PVRBetterOverlay-<version>.zip` from [Releases](../../releases) and extract it anywhere.
2. Double-click **`install.cmd`** and allow the administrator prompt (Pimax's folder is protected).
3. Put the headset on. The overlay restarts by itself within a few seconds.

What the installer does:

- copies `pi_overlay.exe` to `%LOCALAPPDATA%\PVRBetterOverlay\app` and makes Pimax's
  `Runtime\pi_overlay.exe` a link to it, so updates need no administrator rights later;
- keeps Pimax's original overlay as `pi_overlay.pimax.exe` next to it, **and** archives every distinct
  Pimax original it sees (by SHA-256) in `%ProgramData%\PVRBetterOverlay\originals`, which is never
  cleaned up automatically. It refuses to touch any file it doesn't recognize as either PVRBetterOverlay
  or Pimax's overlay;
- asks whether to register a small scheduled task, **PVRBetterOverlay Repair** (runs as SYSTEM at startup,
  at logon and every 10 minutes): if a Pimax Play update puts Pimax's own overlay back, the task archives
  that new original and links PVRBetterOverlay in again. Its log is
  `%ProgramData%\PVRBetterOverlay\maintenance.log`. Settings > Overlay > **Stay installed** pauses it from
  the headset; a task installed with 0.7.0 or earlier keeps repairing until `install.cmd` from a newer release
  has run once (its script is admin-only), which only matters for turning it off. Answering *n* at install
  leaves the task out altogether.

**Updating:** the overlay checks GitHub for new releases in the background (shortly after it starts, then
every 6 hours; turn it off in Settings > Updates). When one is out, the Settings button gets a blue dot and
Settings > Updates shows what's new with **Update now** and **Skip this version**. Updating downloads the
new `pi_overlay.exe`, checks its SHA-256 and version, swaps it in and restarts the overlay (a few seconds).
If the new version fails to start three times in a row, the previous one comes back by itself. Installing a
newer release zip with `install.cmd` works too; settings are kept.

Installed with 0.1.x? Run `install.cmd` from this release once; in-headset updates work from then on.

## Uninstall

Double-click **`uninstall.cmd`** (from the release folder, or the copy in `%ProgramData%\PVRBetterOverlay`)
and allow the administrator prompt. It puts Pimax's original overlay back (from `pi_overlay.pimax.exe`, or
from the archive if that's gone), restarts it, and removes the repair task and the app folder. The archive
of Pimax's originals is kept; `uninstall.ps1 -Purge` removes it too. To remove settings and logs, delete
`%LOCALAPPDATA%\PVRBetterOverlay`.

Prefer PowerShell? `install.ps1` / `uninstall.ps1` in an administrator PowerShell do the same thing.

## Controls

| Input | Action |
|---|---|
| Home (short press) | show / hide the screens (with no game running the environment stays; in a game everything hides) |
| Home (hold) | recenter everything: the game, SteamVR and the screens (in a game the overlay stays hidden) |
| Point + trigger | move the Windows cursor, left click / drag |
| B / Y | right click |
| Stick | scroll (vertical and horizontal) |
| Grip + stick up / down | scale all screens together |
| Grip + stick left / right | move the screens closer / farther |
| Grip + trigger on a window on a monitor | pull it out into VR as a window of its own, held by that hand (an undocked panel comes alone) |
| Grip + trigger on a window in VR | move it (like holding its bar) |
| Volume up / down on the headset | headset volume, 5% a press (held: keeps going); a meter shows it until 3 s after the last change |
| Both volume buttons (hands-free mode) | press: click where you look; hold 1 s: show / hide the overlay (a press shows it while it's hidden); hold 2 s: hold down until let go |
| Your shortcuts (Settings > Shortcuts) | whatever you bound them to, over games too |

The hand that last pulled its trigger drives the cursor. Moving the physical mouse hands the cursor back
to it (the laser dims); the controller takes over again when you turn it more than ~4° or click with it.

Clicks forgive a moving hand: a click lands where the laser pointed before the trigger pull turned the
controller, and the cursor holds still while the trigger is down until the hand turns past ~1.5° (~5° in the
first quarter second, so a quick tap is always a click). Past that it's a drag from where you pressed, dropped
where the laser pointed before you let go. A second click right after the first (0.35 s) and within ~0.8° of it
lands on the same spot, so double clicks work; a slower one only if the laser hardly moved (~0.2°), so you can
correct a near miss at once. The overlay's own buttons use the same aim from before the pull and the release.
The screens come back automatically when a game exits.

In hands-free mode a dot shows where you look while the controllers lie still (for 5 s, or right away once the
volume buttons are used); picking a controller up gives it the pointer back. The gaze moves the Windows
cursor only while it clicks or drags, so the physical mouse keeps working meanwhile. The volume buttons still
change the volume when pressed one at a time (a press waits 0.15 s for the other one first); pressed
together they're one button and leave the volume alone.

### Lighthouse tracking

The overlay follows whatever tracking the Pimax runtime uses, so with base stations set up in Pimax Play it
needs no setup of its own. At startup it asks the runtime whether base stations track the headset. If they do,
it recognizes the controllers when they're first tracked, and recenters once when the headset's position is
found; with inside-out tracking none of this runs. The differences between the controllers:

| | Index controllers | Vive wands |
|---|---|---|
| Right click | B | menu button |
| Stick | stick | press the trackpad's edge |
| Stick click (latch a key) | stick click | press the trackpad's center |
| Grip | squeeze firmly (just holding it doesn't count) | grip button |
| Home | system button | system button |

The controllers' models come from SteamVR; without them only the lasers show. If the laser points too high or
low, change `pointer_pitch_deg`; if the controllers aren't recognized, set `controller_type` to `index` or
`vive`, which also turns Lighthouse support on whatever the runtime says (both under
[Configuration](#configuration)). In bug reports, include `overlay.log` from a run of `--probe` with the
controllers on.

**Toolbar** (below the screens): **Games** · **Theater** · **Passthrough** · **Keyboard** | **Screenshot** ·
**Record** | **Calibrate** · **Windows** · **Widgets** · **Settings**, and a clock with the controllers'
batteries under it (as Pimax Play reports them, while it runs).

- **Games** slides up the library: point + trigger on a cover launches it, the stick scrolls.
- **Theater**: only the primary screen, bigger and farther away (its own size and distance).
- **Keyboard** opens a keyboard below the toolbar:
  - point at a key and pull the trigger to press it; it stays down while the trigger is held (letters,
    arrows and Backspace repeat);
  - **click the stick** on a key to latch it down, click it again (stick or trigger) to let go. Latch Ctrl
    and Shift, then press Esc for Ctrl+Shift+Esc; or hold Ctrl with one trigger and press C with the other
    hand;
  - **slide off a modifier** for a one-off: pull the trigger on Shift, move to a letter and let go, and you
    get one capital letter with Shift released afterwards (Ctrl / Alt / Win work the same way);
  - **swipe typing** (off by default: Settings > Overlay): hold the trigger on a word's first letter, draw through
    the others and let go on the last. Spaces between words are added for you, Shift gives a capital. The other
    words it could be show in place of F1 to F12: pick one to replace the word, or press Backspace to delete it
    whole. The keyboard remembers which word you chose over which. Type a word it doesn't know key by key,
    then Space, and it offers to add it. It works
    while the input language is English or Ukrainian. While it's on, a letter types when the trigger is let go
    (held for half a second, it repeats as usual), so switch it off to hold letter keys in a game;
  - the **globe key** next to Space shows the current input language (ENG, UKR, ...) and switches to the
    next one, like Win+Space;
  - latched keys are let go when the keyboard closes (**Hide** key or the toolbar button) or the overlay
    hides, so nothing stays stuck in Windows. Keys go to the focused window, like a real keyboard.
    While an administrator window (Task Manager, an elevated terminal) is in front, Windows blocks both
    the keys and the controller cursor (UIPI). Clicking or scrolling anywhere else with the laser hands the
    foreground to the window there first, so everything works again; the administrator window itself can't
    be used from VR (the overlay runs without administrator rights), and a notice above the toolbar says so.
    If Windows won't switch away either (right after typing in that window), click another window with the
    physical mouse or press Alt+Tab.
- **Passthrough**: the camera view behind the screens. In a game it replaces the game's view while the
  overlay is shown; hiding the overlay brings the game back.
- **Screenshot** and **Record** follow Pimax Play's capture settings, shared with Play's Capture page and
  editable in Settings > **Recording**: resolution (Auto, 1080p, 1440p, 4K), aspect ratio, eye, 30 / 60 FPS,
  bitrate, microphone, the "Pimax EVO" watermark, and the screenshot's eye and format (PNG / JPEG). Files go
  to Play's folders (by default `Videos\PimaxEVO\Recordings` and `Videos\PimaxEVO\VRScreenshot`).
  Recordings, instant replays and screenshots started from Pimax Play itself get the same treatment for
  windows, screens and widgets as the overlay's own (see the mirror workaround below).
- **Calibrate**: opens Pimax's room setup (PVRGuardian). Its first screen has **Quick mode** (stand / sit,
  area size, touch the floor) and Custom mode.
- **Windows**: desktop windows shown in VR on their own. *Add a window* lists the windows open on the PC, also an
  app's undocked panels (like OBS's chat, marked *panel*); picking one puts it beside the screens (a minimized
  one is restored first). *In VR* lists the ones added, each with
  its pin switch, and a window's page (also the gear on its bar) has:
  - **Over games**: a pinned window also shows while the overlay is hidden, over games (it can't be clicked
    then; press Home to use it);
  - **Stays**: *In place* (relative to where you last recentered, like the screens) or *With your head*;
  - **Opacity**, **Reset position**, **Show on desktop** (restores it and brings it to the front) and **Remove
    from VR** (the app keeps running).

  A window minimized on the PC can't be captured (Windows stops drawing it), so in VR it keeps its last
  picture, dimmed, with *Minimized on the PC*; the **Restore** button on its bar brings it back on the
  desktop without taking the focus. A window that's only covered by others keeps updating.

  While the overlay is shown, a window in VR works like a screen: the laser moves the Windows cursor over it,
  the trigger clicks, B right-clicks and the stick scrolls; it's brought to the front on the desktop first,
  since another window may cover it there (a window that hangs off the screens is moved onto them, or the
  cursor couldn't reach that part). Pointing at a window shows its **bar** underneath: hold the trigger on its
  title to move the window (while holding, the stick changes its size up / down and distance left / right),
  pin, settings, remove; **drag a corner** to resize it. Windows always show over the screens, and the laser
  takes them there too, even when one was pushed farther away than the screens. In a game, clicking a window takes the keyboard from
  the game, so the game gets it back when you hide the overlay with Home. Windows that close keep their spot
  and come back when their app opens them again (same exe and window class; the title too, unless it's the
  app's only window; a panel always needs its title, so OBS's chat never takes OBS's main window).
- **Plugins** lists the plugins (Le Mans Ultimate, System, imported ones) with a switch each, and **Import**.
  A plugin's page shows its widgets in place of the screens so you can arrange them: point at one and hold
  the trigger to move it; while holding, the stick changes its size (up / down) and distance (left /
  right). Turn your wrist while holding it to tilt it
  (it clicks into place when it's level or upright). Drag a corner to resize it; **Reset size** on a resized widget puts the default size back.
  Its tabs switch widgets on and off and set each one up (in place or with your head, opacity, lock, options), pick
  the look (theme, panel or transparent, gaze dimming), manage the plugin's presets (and the game each is
  for), its settings, and remove an imported one. Widgets show while the overlay is hidden, in a game or
  not; racing ones only while you're on track. Details in [docs/plugins.md](docs/plugins.md).
- **Settings** (tabs on the left):
  - *Display*: size and distance sliders (theater has its own), curved / flat, environment and its
    background (clouds or your own picture), recenter, room setup, 12 / 24-hour clock.
  - *Overlay*: **hands-free mode**, and **Screens to you**: each time the overlay shows, the screens (with
    the toolbar) come to where you look. That's not a recenter: widgets and windows stay where they are. Also the keyboard's
    **swipe typing**.
  - *Shortcuts*: each action with a **Keyboard** column and an **Alternative** one (a key, or a wheel, button
    box or gamepad button). Point at a field and press what it should be; the X clears it. Esc cancels. An
    input does one thing: binding it again takes it from the action it was on. A wheel that isn't plugged in
    keeps its shortcuts (shown dimmed) until it's back. The game in front still gets the key or button.
    Keys other programs send (a Stream Deck, for example) work too; the overlay's virtual keyboard doesn't set
    off shortcuts.
    Plugins have their own shortcuts, on the Shortcuts tab of a plugin's page.
  - *Headset*: the headset's speaker **volume** and mute, like in Pimax's overlay (the headset's own audio
    device, whichever device is the Windows default); brightness and **local dimming** (on headsets that
    have it, with the trial status).
  - *Quality*: the active **Pimax EVO profile** and render quality, **Quad Views** (Off / Performance /
    Balanced / Quality / Extreme), **Center Rendering** (Off / Performance / Balanced / Quality) and Smart
    Smoothing, the same settings as in Pimax EVO. Changing one marks the profile *changed*: **Save** keeps
    it in the profile, **Revert** goes back. Tap the profile to switch (it asks first if there are unsaved
    changes); **New** makes a profile from the current settings, named on the virtual keyboard or after a
    game; the trash icon deletes one (not Default or the active profile, as in EVO). EVO's built-in Default profile can't be overwritten, so Save there makes a new one, as in EVO.
    With Pimax Play (no profiles) the same controls change Pimax's global settings.
  - *A game's settings* (the gear on its tile in Games): render quality preset or custom scale, Quad Views,
    Center Rendering (for one game these two exclude each other, as in EVO), Smart Smoothing, half frame
    rate, Reset, Play. Pimax applies them when it starts the game (Pimax EVO, Pimax Play or Games here). A
    game without settings of its own shows the global ones until something is changed.
  - *Audio*: the Windows default output / input. The first change remembers what was set before, and
    **Restore previous** puts it back.
  - *Updates*: the running version, update status and what's new, **Update now** / **Skip this version** /
    **Check now**, and automatic checks on or off.
  - *Tips*: how the keyboard, controllers, home button, shortcuts and hands-free mode work.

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
| `background_image` | — | your picture in this folder (set from the headset); `background_on` = 0 shows the clouds instead |
| `clock` | auto | the toolbar's clock: `12`, `24`, or `auto` = as Windows shows the time |
| `theater_width_m` / `theater_distance_m` | 3.2 / 2.4 | theater screen size and distance |
| `pointer_pitch_deg` | 0 | tilt the laser if pointing feels off |
| `controller_type` | auto | `crystal`, `index` or `vive` to override what the Pimax runtime reports; `index` and `vive` also mean base stations (needs an overlay restart) |
| `pointer_smoothing` | 0.5 | 0 = raw, higher = steadier cursor |
| `audio_restore_*` | — | the Windows audio defaults to restore (only present after a change from the overlay) |
| `update_check` | 1 | check GitHub for new releases in the background |
| `update_skipped` | — | the release version "Skip this version" was pressed for |
| `hands_free` | 0 | hands-free mode (gaze and the headset's volume buttons) |
| `screens_to_view` | 0 | the screens come to where you look each time the overlay shows |
| `auto_repair` | 1 | the repair task puts PVRBetterOverlay back after Pimax Play updates (0 = it leaves Pimax's overlay) |
| `shortcut_*` / `shortcut_*_alt` | — | the shortcuts (set them in Settings > Shortcuts) |

Recording and screenshot settings aren't here: they're Pimax Play's (`%APPDATA%\PimaxClient\config.json`).

The windows shown in VR (which ones, where, pinned, opacity) are in `windows.json` in the same folder.
Widget presets, plugins and racing data (best laps, fuel per lap) are in the same folder, under
`widgets`, `plugins` and `sim`; see [docs/plugins.md](docs/plugins.md#files).

The screen-off timeout is Pimax's own setting (`screen_off_timeout_second` in
`%LOCALAPPDATA%\Pimax\runtime\profile.json`, 0 disables it).

## Good to know

- **Recording and screenshots use Pimax's `PimaxToolkit.exe`**, which reports usage to Pimax (it ignores
  the `--no-analytics` flag passed to it), just like when Pimax Play uses it. Block `PimaxToolkit.exe`
  outbound in Windows Firewall if you don't want that. Nothing else talks to the network except
  downloading game covers and the update check (`api.github.com`, every 6 hours; Settings > Updates turns
  it off).
- Text is slightly softer **while recording** (see the mirror workaround below); normal use is unaffected.
- **Recordings can't be sharper than Pimax's mirror**: the undistorted view PimaxToolkit records is 2880x1440
  (1440x1440 per eye, of which about 1198x1440 is picture), whatever Pimax Play or the overlay ask for. 16:9
  crops 1198x672 of it, so 1440p and 4K are scaled up from that, and so are Pimax Play's own recordings;
  *Original* keeps the most picture (1198x1440).
- **Pimax Play reads its capture settings when it starts**: a change made in Settings > Recording applies to
  the overlay's recordings at once and to Pimax Play's after it restarts. Changing a capture setting in Pimax
  Play while it runs writes back all of its own (the overlay shows those from then on).
- Not replicated from Pimax's overlay: the rest of its in-headset Pimax settings menu (FOV, color, IPD and
  the like; the common settings are in Settings > Headset / Quality), the gamepad-emulation mode,
  Pimax notifications, and the play-area boundary for native PVR / OpenXR apps (SteamVR games still get
  SteamVR's chaperone).
- Keyboard shortcuts may not reach the overlay while an administrator window (or a game run as
  administrator) is in front: Windows can keep its keys from programs with fewer rights. Wheel and gamepad
  buttons are read from the devices themselves. `pi_overlay.exe --watch-input 30`
  logs every key and button the Shortcuts tab would see for 30 s (in `overlay.log`), to check a wheel.
- Controller batteries come from Pimax Play's log, so they show only while Pimax Play runs (it normally does).
- CPU temperature needs a monitoring program: Windows can't read it without a kernel driver, and the overlay
  installs none. Run Core Temp, MSI Afterburner (tick CPU temperature in its monitoring settings) or Libre
  Hardware Monitor (Options > Remote web server > Run), and the CPU widget picks it up.

## Building from source

Needs Visual Studio 2022 with *Desktop development with C++* (includes CMake and the Windows SDK).

```powershell
git clone --recurse-submodules https://github.com/Gipssik/PVRBetterOverlay.git
cd PVRBetterOverlay
scripts\deploy.ps1          # build + tests, copies the exe to bin\ (no admin)
scripts\install.ps1         # once, as administrator: archives Pimax's overlay and links bin\pi_overlay.exe in
                            # (-NoRepairTask: without the scheduled task that re-links after Pimax Play updates;
                            #  install.cmd asks instead)
scripts\deploy.ps1          # later iterations: rebuild and hot-restart the overlay
scripts\uninstall.ps1       # as administrator: restore Pimax's overlay
scripts\package.ps1         # release zip in dist\ (CI does this for tags)
```

Pushing a `v*` tag that matches the version in `CMakeLists.txt` makes CI build a draft release with the zip,
`pi_overlay.exe` and `pi_overlay.exe.sha256`; the last two are what installed overlays download, so keep them
attached. Installed overlays only see the release once it's published.

The scripts never overwrite what they don't recognize: `deploy.ps1` only replaces a PVRBetterOverlay build in
`bin\` (and refuses if `bin\` leads into Pimax's folder) and never touches Pimax's folder; it warns when
Pimax's slot runs Pimax's own overlay or another PVRBetterOverlay copy.

Diagnostics that don't need the headset on:

```powershell
build\Release\pi_overlay.exe --test-capture <dir>          # BMP per monitor + logged layout
build\Release\pi_overlay.exe --test-windows <dir> [title] # windows that can be added (logged) + BMP of a few
build\Release\pi_overlay.exe --probe                       # connect to the runtime, log what it reports
build\Release\pi_overlay.exe --test-system                 # log CPU / RAM / GPU samples and controller batteries
build\Release\pi_overlay.exe --preview-environment <dir>   # render the environment to env_*.bmp
build\Release\pi_overlay.exe --preview-panel <dir>         # render the toolbar and sheets to *.bmp
build\Release\pi_overlay.exe --preview-widgets <dir>       # every widget with demo data, per look: widgets_*.bmp
build\Release\pi_overlay.exe --test-plugin <folder> <dir>  # run a plugin, save a frame of each widget
build\Release\pi_overlay.exe --install-plugin <zip|folder> # install a plugin (switched off)
build\Release\pi_overlay.exe --games <file>                # Pimax's game library and EVO profiles (changes nothing)
build\Release\pi_overlay.exe --service-probe <file>        # raw Pimax service values the settings use (read-only)
build\Release\pi_overlay.exe --quality-test <file>         # live EVO profile round trip with a throwaway profile
build\Release\pi_overlay.exe --extract-frames <mp4> <dir>  # frames from a recording
build\Release\pi_overlay.exe --capture-settings [seconds] # Pimax Play's capture settings, the record command,
                                                          # and whether Play is capturing (logged, read-only)
build\Release\pi_overlay.exe --check-update                # ask GitHub for the latest release (logged)
build\Release\pi_overlay.exe --update-now                  # install it (release installs only)
```

**Developer commands** drive the running overlay without wearing the headset (that's how the screenshots
above were taken): write commands, one per line, to `%LOCALAPPDATA%\PVRBetterOverlay\command.request`.

```
awake on            keep the display from turning off     controllers off    hide controllers and lasers
recenter full       face the screens squarely             layout 1.7 1.45    primary width / distance (saved)
sheet games         games | settings | widgets | windows | picker | none     tab headset        display | overlay | shortcuts | headset | quality | audio | updates | tips
quality-view new    main | profiles | new                 game-settings 3    a game's settings page (tile index)
theater on          on | off                              show on            on | off
screenshot          right-eye PNG                         record-test        silent 5 s recording
passthrough         toggle                                keyboard on        on | off
update-check        check GitHub now                      volume [0-100|mute|unmute]   headset volume (logged)
plugin system look  a plugin's page: racing | system | <id>, tab widgets | look | presets | settings | about
plugins             the Plugins sheet's list              widget-page 2      a widget's page (row index)
widget radar on     a widget on / off (id or plugin/id)   widget-style large transparent   standard | detailed | large | minimal
sheet windows       the Windows sheet                     windows-tab open   added | open
window-add Discord  add the first window titled like it   window-page 0      a window's page (row index)
window-pin 0 on     pin / unpin a window (row index)
preset Default      switch the open plugin's preset       preset-new         name a new preset
shortcuts-demo on   sample shortcuts in the tab (unsaved) hud-ring 1 0.5     hands-free rings (inner outer | off)
hud-volume 60       the volume indicator (0-100 | mute | off)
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

**Widgets** are quad layers too, one per widget (head-locked ones with `pvrLayerFlag_HeadLocked`), drawn
with Direct2D only when their data changes. The runtime takes 16 layers per client; widgets past that
share one eye-buffer layer. The System widgets read the frame rate, Smart Smoothing and GPU load from
`pi_server` twice a second and Pimax's settings every 30 s, and only while one of them is shown; a thread of
their own samples the CPU and RAM (Windows performance counters) and an NVIDIA GPU (NVML from the driver)
once a second. Racing data comes from Le Mans Ultimate's built-in shared memory (`LMU_Data`,
read-only, about 100 times a second; the radar takes every car's position from telemetry and moves it on
along its velocity between samples), with the struct layout and the relative / radar math from
[TinyPedal](https://github.com/TinyPedal/TinyPedal)'s `pyLMUSharedMemory`. External plugins run in a job
object and hand over frames through named shared memory with a sequence counter
([docs/plugins.md](docs/plugins.md)).

**Windows in VR** are captured one by one (`GraphicsCaptureItem` for the window, so they show while covered or
on another monitor) and drawn with Direct2D into their own quad layers, with the window's rounded corners
cut out (the capture's alpha is ignored: GDI windows leave it at zero) and its opacity. A window that changes
size keeps its swapchain until the new size has held for 0.3 s, so resizing it on the desktop doesn't remake
swapchains every frame. For input they are screen targets like the monitors, mapped to the window's visible
bounds (`DWMWA_EXTENDED_FRAME_BOUNDS`); before a click or scroll the overlay brings the window to the front
(`SetForegroundWindow`, then `AttachThreadInput`, then a lone Alt tap, the usual ways to get Windows' permission)
and, in a game, remembers the game's window to give the focus back when the overlay hides. While recording or taking a
screenshot they go into the eye-buffer layer with the screens and widgets (Pimax's capture misplaces quad
layers), from a mipmapped copy so big windows drawn small don't shimmer.

### Built on Pimax's own tools

- **Games** come from Pimax's service (`PiPlayService.dll`: `PiService_GetAppList`), the library Pimax Play
  shows, and launch through `PiService_StartApp`, what Pimax Play's Play button calls, so the per-game
  profile applies. If the service isn't reachable, the game starts from its Steam URL / exe (without the
  profile; the log says so). Covers are cached in `%LOCALAPPDATA%\PVRBetterOverlay\covers`.
- **Pimax settings and profiles** use the same service calls as Pimax EVO (`PiService_Get/Set*Config`,
  `PiService_Profile*`) and follow EVO's rules, read from its UI code: which keys a profile applies and
  with which types, merging over the Default profile, skipping refresh rate and FOV for a profile made on
  another headset, and the Default profile's unsaved-changes patch. Before its first change in a session
  the overlay copies `%APPDATA%\Pimax\ConfigProfile` and `AppConfig` to
  `%LOCALAPPDATA%\PVRBetterOverlay\pimax-backup` (the last 10 are kept), and it logs every write.
  Reading a game's settings through the service saves a full copy of the global settings for a game that
  has none, so such games are shown with the global values and only written when changed.
- **Recording** runs `Runtime\PimaxToolkit.exe record undistorted --output-dir <dir> --eye right
  --video-aspect 16:9 --fps 60 --bitrate 20000k [--width 3840 --height 2160] [--no-mic] [--watermark 1]`, the
  recorder behind Pimax Play's capture feature, with the same arguments Play builds from its settings
  (`videoRes`, `videoAspect`, `videoEyeMode`, `videoRecordFps`, `videoRecordBitrate`, `videoIncludeMicAudio`,
  `videoRecordWatermark`, `evoRecordStoragePath` in `%APPDATA%\PimaxClient\config.json`). Settings >
  Recording writes those keys back in place (only the changed value; the file is replaced in one step, as
  Play's own store does). Play's open Capture page shows a change the next time it's opened. Stopping sends
  `PimaxToolkit record stop` and waits for the MP4 to be finalized.
- **Screenshots**: this toolkit build has no `screenshot` command (Pimax Play's code calls one that isn't
  there), so the overlay runs `PimaxToolkit mirror undistorted <temp> 1` (one side-by-side 2880x1440
  frame) and keeps the eye Play's `screenshotViewport` says, as `screenshotFormat` (PNG or JPEG), in
  `evoScreenshotStoragePath`.
- **Pimax mirror bug workaround:** the runtime's undistorted mirror (what the toolkit captures) draws
  rotated quad layers in the wrong place. While recording or taking a screenshot, the overlay draws the
  screens and panels into its own full-resolution eye buffer ("record mode") instead, which the mirror
  handles correctly.
- **Passthrough** sends `pvr_setIntConfig("toggle_vst", …)`, the same command as Pimax's overlay (values
  alternate because repeats are dropped) and reads the state back from `show_vst`. `pi_vst.exe` provides
  the camera view, but the runtime only composites it where a client submits a texture-less
  `pvrLayerType_VST` layer, so the overlay puts one at the bottom of its layer stack while passthrough is on (over a game only while
  the screens are shown, since the layer covers the game).
- **Headset volume**: the runtime reports the headset's Windows playback device
  (`pvrTrackedDeviceProp_Audio_PlaybackDeviceId_String`: the DisplayPort audio device, or AirLink's); the slider
  is that device's `IAudioEndpointVolume`, the same thing Windows' own volume slider changes for it. Pimax's
  overlay does the same on headsets without hardware volume (`support_hmd_volume_adjust` = 0, as on the
  Crystal Light). The headset's volume buttons don't change anything by themselves there: Pimax's overlay
  reads them (`hmd_buttons`: power 1, volume up 2, volume down 4) and turns that device's volume, so this
  overlay does too. On a headset with its own volume (`support_hmd_volume_adjust` = 1) it leaves them alone.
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

- **Keyboard** keys go out with `SendInput`, with both the virtual key and the scan code (games reading raw
  input look at the scan code). Labels come from `ToUnicodeEx` with the foreground window's keyboard layout.
- **Swipe typing** compares the laser's path with the line through each word's letters and weighs in how common
  the word is, also after the word before it (`src/swipedecoder.cpp`). It runs locally on its own thread, with the word lists in `data/swipe`
  built into the exe. What you type is neither stored nor logged, except the words you add and the pairs of words
  you corrected: they're in `%LOCALAPPDATA%\PVRBetterOverlay\swipe_words.txt`, which you can edit or delete
  while the overlay isn't running. Words go out as Unicode characters
  (`KEYEVENTF_UNICODE`), so games that read raw keys don't see them.
- **Updates**: `GET api.github.com/repos/Gipssik/PVRBetterOverlay/releases/latest` (WinHTTP). Installing
  downloads the release's `pi_overlay.exe` and `.sha256`, checks the hash and the exe's version resource,
  renames the running exe aside (Windows allows that), moves the new one in and exits; `pi_server` restarts
  its overlay app whenever it exits. `update.pending.ini` counts the new version's starts: once it has run
  for 20 s the previous exe is deleted; after three failed starts it's moved back. Only folders with the
  installer's `PVRBetterOverlay.release` marker update themselves (not a dev `bin\`).
- **Recognizing Pimax's overlay**: it has no version resource or signature, so the scripts identify it as a
  Windows exe that isn't ours and talks to the PVR runtime as its overlay (`libPVRClient`, `show_overlay`).

### Lessons learned

- **Never query controller battery through the runtime** (`pvr_getTrackedDeviceIntProperty(...,
  BatteryPercent_int)`): every call stalled `pi_server`'s camera / IMU pipeline for up to ~10 s (server
  log: `HeadsetPutHmdImuData consume`, `timestamp jump`, `frameDone CLAMPED`), which lagged tracking and
  the whole PC. The service snapshot (`PiService_GetHmdInfo`) has no controller data. Pimax Play gets the
  values over its own channel and logs them (`HMDData Changed` in `%APPDATA%\PimaxClient\logs\main.log`)
  whenever one changes; the toolbar reads that file and nothing else.
- **`pvrPerfStats` has no frames for the overlay's session** (`FrameStatsCount` is 0), so dropped frames and
  latency aren't available. The System widgets use what Pimax's own overlay reads: `client_fps`,
  `asw_active` / `asw_available` and `gpu_utilization` (`pvr_getIntConfig` / `pvr_getFloatConfig`).
- **Replacing the overlay means owning its side jobs.** Headset sleep turned out to be one of them; it
  silently stopped working until the server logs showed that `display_blank` was never sent anymore.

## License

[GPL-3.0](LICENSE). The racing widgets and Le Mans Ultimate telemetry are ported from
[TinyPedal](https://github.com/TinyPedal/TinyPedal) (GPL-3.0) and its pyLMUSharedMemory module (MIT). The
plugin SDK header (`sdk/include/pvrbo_plugin.h`) and the example plugin are public domain, so plugins can
use any license. The swipe typing word lists are under CC BY-SA 4.0, see
[data/swipe/README.md](data/swipe/README.md). The PVR SDK headers in `external/PVR` are a third-party submodule under their own
terms. "Pimax", "Pimax Play" and "Crystal Light" are trademarks of Pimax; this project only works
alongside their software and doesn't ship any of it.
