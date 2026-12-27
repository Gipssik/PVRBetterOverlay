# Widgets and plugins

Widgets are small panels that float in VR over your games: a delta bar, the relative, fuel, a radar...
They come from **plugins**:

- **Le Mans Ultimate** is built in: ten racing widgets for that game (see below), drawn by the overlay itself.
- **System** is built in too: frame rate, the headset, the PC's hardware, a clock (see below).
- **External plugins** are programs you install. The overlay starts them, and they draw their widgets
  into shared memory. Any language works: anything that can open a named file mapping and write pixels.

Widgets show while the overlay is hidden: in a game, or with just the environment around you. Racing
widgets show only while you're on track. While a plugin's page is open in the **Plugins** sheet, its
enabled widgets show (racing ones with demo data if no game is running), so you can arrange them.

## Using widgets

Open **Plugins** on the toolbar: a card per plugin, with a switch to turn it on or off. Tap a card to open
the plugin's page. The screens step aside and that plugin's widgets appear, so you can arrange them.

- **Move one**: point at it and hold the trigger. While you hold it, push the stick up or down to change
  its size, and left or right to move it nearer or farther. It keeps facing you.
- **Resize one**: point at one of its corners (the bracket lights up) and drag it with the trigger; the
  widget grows or shrinks around its center and shows its width in cm. A resized widget shows
  **Reset size** at its top while you arrange: point at it and pull the trigger for the default size.

A plugin's page has these tabs:

- **Widgets**: a preview of each widget, with a switch. Tap a preview to set the widget up:
  - *Theme* (Le Mans Ultimate and System): the cards at the top show this widget in each theme. **As global**
    follows the plugin's theme from the Look tab; any other card gives the widget that theme for good, whatever
    the plugin's is. The background (panel or transparent) stays the plugin's.
  - *Stays*: **in place** (the default), **in the game** or **with your head**. An in-place widget stays where you put it
    (in a cockpit, by your desk...) relative to the center: where you looked when you last held **Home** (or
    put the headset on). Hold Home to recenter, and the widgets come back in front with it. A head widget follows your view
    (an FPS counter in a corner, for example).
    An in-the-game widget stays at its spot in the cockpit, however you recenter and wherever your head was at
    that moment: see [Widgets that stay in the cockpit](#widgets-that-stay-in-the-cockpit).
  - *Opacity*: 100 / 85 / 70 / 50%.
  - *Locked*: it can't be grabbed while you arrange the others.
  - The widget's own options (rows in the relative, units in the tyres, ...).
  - *Reset position* puts it back at its default spot in front of the center (its size stays).
- **Shortcuts** (plugins that have some): a key, wheel or gamepad button for what the plugin can do, set like in
  Settings > Shortcuts. They work while the plugin is on. An input does one thing: binding it here takes it from
  wherever it was.
- **Look** (plugins whose widgets the overlay draws: Le Mans Ultimate and System):
  - *Theme*: how much the widgets show and how big they are.
    - **Standard**: the usual numbers and details.
    - **Detailed**: everything there is (the frame time graph's average and worst, power against its limit,
      fuel used on the last lap, pit stops in the standings, each tyre's three temperatures...), in
      smaller type.
    - **Large**: only the key numbers, in big type with room around them.
    - **Minimal**: just the numbers, no headings, as small as it gets.

    A widget can be larger or smaller in another theme; it stays where it is.
  - *Background*: **Panel** (a dark panel behind each widget) or **Transparent** (no panel; text and shapes
    get a soft dark halo). The radar never gets a panel: a soft shade, or nothing at all when transparent.
  - *Gaze dimming*: widgets you aren't looking at fade to 40%.
- **Presets**: a preset is a full arrangement of this plugin's widgets: which are on, where they are, how
  they look, the plugin's settings. Each plugin has its own presets. Changes save automatically.
  - *For a game*: link the preset to the game in front. Next time that game comes to the front, the
    overlay switches the plugin to this preset.
  - **New** copies the current preset under a name you type on the virtual keyboard. The trash icon
    deletes a preset; one always stays.
- **Settings**: the plugin's own settings, if it has any (see `settings` in plugin.json below).
- **About**: what the plugin is, its version, author and folder; **Remove** for imported ones.

**Import** on the Plugins sheet installs a plugin from your Downloads folder (a `.zip` or a folder with a
`plugin.json`); **Rescan** there picks up one you copied in by hand. Imported plugins start switched off.

> Plugins are programs that run on your PC with your rights while they're switched on. Install only
> plugins you trust.

### Widgets that stay in the cockpit

An **in place** widget is placed from where your head was when you recentered. The game's cockpit isn't: your
head is never in quite the same spot, so in-place widgets land a little differently each time. Set *Stays* to
**in the game** (a widget's page, or *All widgets stay* on the Look tab for the whole plugin) and they are
placed from the game's own seat position instead:

1. Sit in the car, recenter, open the overlay and put the widgets where you want them (the first time they may
   be off by a few cm, as they were placed from your head until now).
2. Recenter by holding **Home** or with the *Recenter* shortcut. Both move the game and the overlay together,
   so the widgets keep their spot in the cockpit exactly. They don't change the height.
3. If you use LMU's own recenter button too (*VR : Re-Center head position* in the game), set the same button in
   Plugins > Le Mans Ultimate > **Shortcuts**, *The game's recenter button*. The game doesn't tell other programs
   that it recentered, so the overlay does the same math when it sees the button (only while LMU is in front and
   the plugin is on). Hold your head still while pressing. Don't leave that button on the overlay's own
   *Recenter* shortcut: the game and the overlay would both recenter.

With OpenComposite (OpenVR games running on OpenXR) the game's own recentering misses your head by a few cm if
you were turned away from the previous center; the overlay follows that too, and a second press fixes it.

This needs a game that runs on Pimax's runtime (OpenXR or OpenComposite), not through SteamVR. If the overlay
restarts during a game after the game recentered itself, press the button again. While no game is in front,
these widgets are placed like in-place ones.

### The Le Mans Ultimate widgets

The racing widgets follow [TinyPedal](https://github.com/TinyPedal/TinyPedal) (GPL-3.0): the same telemetry
from Le Mans Ultimate's built-in shared memory (`LMU_Data`), the same formulas for gaps and the radar,
ported to C++ and drawn in VR.

| Widget | Shows |
|---|---|
| Delta | time against your best lap of this session, as a number and a gain / loss bar |
| Lap times | current, last, your best, the session's fastest (your class or everyone, with the driver), and an estimate of this lap |
| Relative | the cars nearest on track, with gaps signed like the game's (- ahead of you, + behind), laps up / down in red / blue |
| Standings | your class in full, the leaders of the other classes, gaps and intervals, pit status |
| Fuel | fuel and virtual energy: per lap, laps left, how much to add to finish |
| Tyres | surface temperatures (left / middle / right), pressures, wear, brake temperatures |
| Inputs | throttle, brake and clutch as bars or as a 5 s trace, steering as a bar or a wheel turned like yours; faint = your pedal, solid = what reaches the car after ABS / TC / the pit limiter |
| Gear & revs | shift lights, gear, speed, TC / ABS / brake bias / motor map |
| Radar | cars around you seen from above (telemetry positions, redrawn every frame), with a warning on the side where one is alongside |
| Damage | the car from above, its dented panels (yellow / red), a lost rear wing, wheels by suspension damage; aero, body and suspension damage in % |

The delta starts over with every session (practice, qualifying, race): it compares with your best valid lap
of the session. Fuel use per lap is remembered per track and class in `%LOCALAPPDATA%\PVRBetterOverlay\sim`;
a lap counts only if it was valid and didn't go through the pits.

Aero and suspension damage come from the game's local REST API (`http://localhost:6397`, the data of its
repair screen), polled once a second while you drive; without it the Damage widget shows dents only.

### The System widgets

| Widget | Shows |
|---|---|
| FPS | frames per second and frame time; green at the headset's refresh rate, yellow around half, red below; "SS" while Smart Smoothing runs |
| Frame time graph | the last 10 / 30 / 60 s of frame time against the headset's frame budget; Smart Smoothing as a violet strip |
| Frame rate stability | average, 1% low and lowest frame rate over the last 30 s or minute, the share of time at full rate and with Smart Smoothing |
| Headset | refresh rate, Smart Smoothing (on / off / running), render quality, Quad Views, Center Rendering, the Pimax EVO profile |
| GPU | load, video memory, temperature, clock, power and fan of the headset's graphics card |
| CPU | load, the busiest thread (games often wait on one), the clock, temperature and power; optionally a bar per thread |
| Power | what the CPU and the graphics card draw together, each on its own, and the energy used since the headset was put on (the rest of the PC can't be measured from software) |
| Memory | RAM in use and the game's own share |
| Summary | one line: FPS, GPU load and temperature, CPU, RAM; optionally "GPU-bound" / "CPU-bound" when the game misses the refresh rate |
| Clock | the time (24 h / 12 h, with seconds), optionally the date |
| Session time | how long you've been in the headset (since it last woke from idle) and in this game; an optional break reminder |

The frame rate is the one `pi_server` measures for the app in front (what Pimax's own overlay shows); with no
game it's the overlay's own. Smart Smoothing and the GPU load (on GPUs other than NVIDIA) come from
`pi_server` too. CPU and memory come from the Windows performance counters, an NVIDIA GPU's details from NVML
(part of the driver); other GPUs show load and video memory only. CPU power comes from
Windows 11's energy counters. CPU temperature comes from MSI Afterburner, Core Temp or Libre Hardware Monitor,
whichever is running: Windows can't read it without a kernel driver. Nothing is sampled while no System widget is shown.

## Writing a plugin

A plugin is a folder:

```
my-plugin/
  plugin.json     what it is, how to start it, which widgets it has
  ...             your program and its files
```

Installed plugins live in `%LOCALAPPDATA%\PVRBetterOverlay\plugins\<id>\`. To share one, zip the folder.
The zip may hold the folder itself or just its contents.

`sdk/examples/clock-python` is a complete example in plain Python, with no packages to install. The
protocol header for C and C++ is `sdk/include/pvrbo_plugin.h`.

### plugin.json

```json
{
  "id": "example.clock",
  "name": "Clock (example)",
  "version": "1.0",
  "author": "You",
  "description": "A digital clock",
  "protocol": 1,
  "run": { "exe": "pythonw.exe", "args": ["clock.py"] },
  "settings": [
    { "id": "format", "label": "Format", "choices": ["24 h", "12 h"], "default": 0 }
  ],
  "widgets": [
    { "id": "clock", "name": "Clock", "description": "The time", "width": 480, "height": 160,
      "widthMeters": 0.16, "onlyWhileDriving": false,
      "options": [ { "id": "seconds", "label": "Seconds", "choices": ["Hide", "Show"] } ] }
  ]
}
```

| Field | Required | Meaning |
|---|---|---|
| `id` | yes | 1-64 characters: `a-z A-Z 0-9 . _ -`. Unique; also the install folder name. `builtin*` is reserved. |
| `name`, `version`, `author`, `description` | no | shown on the Plugins sheet and the plugin's About tab |
| `protocol` | no | `1` (the only version so far) |
| `run.exe` | yes | the program: a path inside the plugin folder (`bin/plugin.exe`), or else a program on `PATH` (`pythonw.exe`, `node.exe`) or a full path. `..` isn't allowed. Whatever it names runs with your rights; `overlay.log` records the full path of the program each time it starts. |
| `run.args` | no | arguments, before the ones the overlay adds |
| `widgets[].id` | yes | unique within the plugin; part of the shared-memory name and of presets |
| `widgets[].name`, `description` | no | shown in the Widgets tab |
| `widgets[].width`, `height` | yes | the image size in pixels, 16-4096 |
| `widgets[].widthMeters` | no | default width in VR (0.05-2, default 0.25). About 0.25 m at 0.8 m away is comfortable for text 30 px high in a 600 px wide image. |
| `widgets[].onlyWhileDriving` | no | show it only while a supported sim is on track (default `false`) |
| `settings` | no | up to 12 settings for the plugin's Settings tab, each a choice between 2-6 buttons: `id` (unique), `label`, `choices` (the button texts), `default` (index, 0 if left out) |
| `shortcuts` | no | up to 6 things the user can bind a key or button to, in the plugin's Shortcuts tab: `id` (unique), `name`, `description` (when to set it and what it does), see *Shortcuts* below |
| `widgets[].options` | no | up to 3 options of the same form, shown on the widget's page |

The overlay keeps the choices in the plugin's presets: switching preset switches them too.

### How the overlay runs it

When the plugin is switched on (and each time the overlay starts with it on), the overlay:

1. creates one shared-memory section per widget, named
   `Local\PVRBetterOverlay.Plugin.<plugin id>.<widget id>`, and fills in its header;
2. starts `run.exe` with the plugin folder as the working directory and these extra arguments:
   `--pvrbo-protocol 1 --pvrbo-plugin <plugin id>`, and the environment variables `PVRBO_PROTOCOL=1`,
   `PVRBO_PLUGIN_ID`, `PVRBO_SECTION_PREFIX` (the section name without the widget id) and
   `PVRBO_SETTINGS_FILE` (see below);
3. puts the process in a job object, so the plugin and any processes it starts end when the overlay
   exits or the plugin is switched off. There's no shutdown message: keep anything that must survive
   saved as you go.

If the program exits by itself, the overlay starts it again after 2 s, then 4 s. After the third time it
gives up and its card on the Plugins sheet says so; switching the plugin off and on tries again. The program has no
window and no console, so write a log file if you need one.

### The shared memory

Each section is a 64-byte header followed by the image:

| Offset | Field | Written by | Meaning |
|---|---|---|---|
| 0 | `magic` | overlay | `0x57425650` once the section is ready |
| 4 | `version` | overlay | `1` |
| 8 | `width` | overlay | pixels, from `plugin.json` |
| 12 | `height` | overlay | |
| 16 | `stride` | overlay | bytes per row: `width * 4` |
| 20 | `host_flags` | overlay | bit 0 `SHOWN`: on screen now; bit 1 `EDITING`: the user is arranging widgets; bit 2 `DRIVING`: a supported sim is on track |
| 24 | `frame_seq` | plugin | frame counter, see below |
| 28 | `settings_seq` | overlay | goes up each time the settings file changes |
| 32-55 | `shortcut_presses[6]` | overlay | how many times each of the plugin's shortcuts was pressed |
| 56-63 | reserved | | zero |

The image is `height` rows of `width` pixels, top row first. Each pixel is 4 bytes: **B, G, R, A** with
**premultiplied alpha** (color already multiplied by alpha), in sRGB. That's what Direct2D, Skia, Cairo,
Qt and GDI+ (`PARGB`) produce. With Pillow, convert RGBA to premultiplied BGRA yourself. Transparent
pixels show the game behind.

**Writing a frame.** `frame_seq` is a sequence lock, so the overlay never shows a half-written image:

1. add 1 to `frame_seq` (it's now odd: writing);
2. write the whole image;
3. add 1 to `frame_seq` (even again: complete).

The overlay copies the image when `frame_seq` is even and has changed since the last copy, and keeps
showing the last complete image until a new one arrives. So write a frame only when something changes,
and skip drawing while `SHOWN` is clear. While `EDITING` is set, show something even without data
(sample values or the widget's name), so the user can see what they're placing.

**Opening the section.** The overlay creates the sections before it starts your program. Open them with
`OpenFileMapping` (or Python's `mmap.mmap(-1, size, tagname=name)`) and wait for `magic` before writing.
If it isn't there yet, retry once a second.

**Settings.** `PVRBO_SETTINGS_FILE` names a JSON file with the active preset's choices. The overlay writes
it before starting the plugin and again on every change, then bumps `settings_seq` in every widget's header:
read the file again when it changes.

```json
{
  "plugin": "example.clock", "preset": "Default", "theme": "standard", "transparent": false,
  "settings": { "format": { "index": 1, "value": "12 h" } },
  "widgets": { "clock": { "enabled": true, "options": { "seconds": { "index": 0, "value": "Hide" } } } }
}
```

`theme` (`standard`, `detailed`, `large`, `minimal`) and `transparent` are the preset's look, in case you
want to match it.

**Shortcuts.** Don't read the keyboard or wheels yourself: list what your plugin can do under `shortcuts` in
`plugin.json`. The user picks a key, or a wheel or gamepad button, for each on the plugin's page, and the overlay
reads them with its own, over games too. On a press it adds 1 to `shortcut_presses[n]` (`n` = the shortcut's place
in the list) in every widget's header. Remember the values you start with, compare them in your loop, and act on
the difference. Watch one widget's header only. Nothing is bound until the user does it, and presses while the
plugin is off are not counted.

```json
"shortcuts": [ { "id": "next_page", "name": "Next page", "description": "Shows the next page of the map" } ]
```

Opacity, fading, gaze dimming and placement are the overlay's job. Your image is shown as it is, faded
as a whole.

### C / C++

```c
#include "pvrbo_plugin.h"

wchar_t name[256];
swprintf(name, 256, L"%lsclock", _wgetenv(L"PVRBO_SECTION_PREFIX"));
HANDLE mapping = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, name);
PvrboFrameHeader* h = (PvrboFrameHeader*)MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, 0);
uint8_t* pixels = (uint8_t*)(h + 1);

if (h->host_flags & PVRBO_SHOWN) {
    InterlockedIncrement((volatile LONG*)&h->frame_seq);   /* odd: writing */
    draw(pixels, h->width, h->height, h->stride);
    InterlockedIncrement((volatile LONG*)&h->frame_seq);   /* even: done */
}
```

### Testing without a headset

```
pi_overlay.exe --test-plugin "C:\path\to\my-plugin" "C:\some\folder"
```

starts the plugin the way the overlay does (with `SHOWN` and `EDITING` set), waits up to 15 s for a frame
from each widget and saves it as `plugin_<widget id>.bmp` over a grey background. It exits with 0 when
every widget delivered a frame. Problems go to `%LOCALAPPDATA%\PVRBetterOverlay\overlay.log`.

```
pi_overlay.exe --install-plugin "C:\path\to\my-plugin.zip"
```

installs a plugin like Plugins > Import does (switched off), from a `.zip` or a folder.

## Files

Everything is in `%LOCALAPPDATA%\PVRBetterOverlay`:

| Path | What |
|---|---|
| `plugins\<id>\` | installed plugins |
| `widgets\widgets.json` | each plugin's active preset and which plugins are on |
| `widgets\presets\<plugin id>\<name>.json` | one file per preset |
| `widgets\settings\<plugin id>.json` | the active preset's choices, for the plugin to read |
| `sim\deltabest\<track - class>.txt` | best lap per track and class, for the delta |
| `sim\usage\<track - class>.txt` | fuel and energy per lap |

A preset file:

```json
{
  "format": 2,
  "name": "GT3 endurance",
  "style": "standard",
  "transparent": false,
  "gazeDim": false,
  "game": "le mans ultimate.exe",
  "positions": "recentered",
  "widgets": {
    "delta": {
      "enabled": true, "anchor": "world",
      "position": [0.0, -0.06, -0.85], "orientation": [0, 0, 0, 1], "width": 0.26,
      "opacity": 1, "locked": false, "options": { "scale": 1 }
    },
    "radar": { "enabled": true, "anchor": "head", "opacity": 0.85, "locked": false, "style": "large", "options": {} }
  },
  "settings": {}
}
```

A widget's own `style` is there only if it doesn't follow the preset's.

`position` (meters) and `orientation` (quaternion x, y, z, w) are relative to the recentered pose for
`"world"` widgets (`"positions": "recentered"`), to the cockpit for `"game"` ones and to the head for `"head"` ones (+x right, +y up, -z
forward). A widget without them appears at its default spot the next time it's shown. Presets from before
`"positions"` existed kept raw tracking coordinates: their in-place widgets go back to their default spots
once (sizes stay).

Presets from before each plugin had its own (one preset for all plugins, widgets keyed `plugin/widget`)
are split per plugin the first time this version starts; the old files move to `widgets\presets\v1\`.
Their themes map to the new ones: Minimal to Standard, Broadcast to Detailed, Instrument to Large, Float to
Standard with a transparent background.
