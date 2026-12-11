# Widgets and plugins

Widgets are small panels that float in VR over your games: a delta bar, the relative, fuel, a radar...
They come from **plugins**:

- **Sim racing** is built in: nine widgets for Le Mans Ultimate (see below), drawn by the overlay itself.
- **External plugins** are programs you install. The overlay starts them, and they draw their widgets
  into shared memory. Any language works: anything that can open a named file mapping and write pixels.

Widgets show while the overlay is hidden, that is while you're in a game. Racing widgets show only while
you're on track. While the **Widgets** sheet is open, every enabled widget shows, with demo data if no
game is running, so you can arrange them.

## Using widgets

Open **Widgets** on the toolbar. The screens step aside and the widgets appear.

- **Move one**: point at it and hold the trigger. While you hold it, push the stick up or down to change
  its size, and left or right to move it nearer or farther. It keeps facing you.
- **Resize one**: point at one of its corners (the bracket lights up) and drag it with the trigger; the
  widget grows or shrinks around its center and shows its width in cm. A resized widget shows
  **Reset size** at its top while you arrange: point at it and pull the trigger for the default size.
- **Widgets tab**: switch widgets on or off. Tap a widget's name to set it up:
  - *Stays*: **in the cockpit** (the default) or **with your head**. A cockpit widget stays where you put it
    relative to the center: where you looked when you last held **Home** (or put the headset on). Hold Home
    in the game to recenter, and the widgets come back in front with it. A head widget follows your view,
    like the FPS counter.
  - *Opacity*: 100 / 85 / 70 / 50%.
  - *Locked*: it can't be grabbed while you arrange the others.
  - The widget's own options (rows in the relative, units in the tyres, ...).
  - *Reset position* puts it back at its default spot in front of the center (its size stays).
- **Presets tab**: a preset is a full arrangement: which widgets are on, where they are, how they look.
  Changes save automatically.
  - *Theme*: **Minimal** (a dark see-through panel, small corners, light type), **Broadcast** (square dark
    panels with an accent strip, condensed type, like TV race graphics), **Instrument** (black framed panels,
    condensed digits, amber accent, like a dash display) or **Float** (no panel, text with a soft dark halo).
    The radar never gets a panel: a soft shade in the first three themes, nothing at all in Float.
  - *Gaze dimming*: widgets you aren't looking at fade to 40%.
  - *For a game*: link the preset to the game in front. Next time that game comes to the front, the
    overlay switches to this preset.
  - **New** copies the current preset under a name you type on the virtual keyboard. The trash icon
    deletes a preset; one always stays.
- **Plugins tab**: switch plugins on or off, remove imported ones, **Import** one from your Downloads
  folder (a `.zip` or a folder with a `plugin.json`), or **Rescan** after copying one in by hand.
  Imported plugins start switched off.

> Plugins are programs that run on your PC with your rights while they're switched on. Install only
> plugins you trust.

### The Sim racing widgets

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
  "widgets": [
    { "id": "clock", "name": "Clock", "description": "The time", "width": 480, "height": 160,
      "widthMeters": 0.16, "onlyWhileDriving": false }
  ]
}
```

| Field | Required | Meaning |
|---|---|---|
| `id` | yes | 1-64 characters: `a-z A-Z 0-9 . _ -`. Unique; also the install folder name. `builtin*` is reserved. |
| `name`, `version`, `author`, `description` | no | shown in the Plugins tab |
| `protocol` | no | `1` (the only version so far) |
| `run.exe` | yes | the program: a path inside the plugin folder (`bin/plugin.exe`), or a program on `PATH` (`pythonw.exe`, `node.exe`). `..` isn't allowed. |
| `run.args` | no | arguments, before the ones the overlay adds |
| `widgets[].id` | yes | unique within the plugin; part of the shared-memory name and of presets |
| `widgets[].name`, `description` | no | shown in the Widgets tab |
| `widgets[].width`, `height` | yes | the image size in pixels, 16-4096 |
| `widgets[].widthMeters` | no | default width in VR (0.05-2, default 0.25). About 0.25 m at 0.8 m away is comfortable for text 30 px high in a 600 px wide image. |
| `widgets[].onlyWhileDriving` | no | show it only while a supported sim is on track (default `false`) |

### How the overlay runs it

When the plugin is switched on (and each time the overlay starts with it on), the overlay:

1. creates one shared-memory section per widget, named
   `Local\PVRBetterOverlay.Plugin.<plugin id>.<widget id>`, and fills in its header;
2. starts `run.exe` with the plugin folder as the working directory and these extra arguments:
   `--pvrbo-protocol 1 --pvrbo-plugin <plugin id>`, and the environment variables `PVRBO_PROTOCOL=1`,
   `PVRBO_PLUGIN_ID` and `PVRBO_SECTION_PREFIX` (the section name without the widget id);
3. puts the process in a job object, so the plugin and any processes it starts end when the overlay
   exits or the plugin is switched off. There's no shutdown message: keep anything that must survive
   saved as you go.

If the program exits by itself, the overlay starts it again after 2 s, then 4 s. After the third time it
gives up and the Plugins tab says so; switching the plugin off and on tries again. The program has no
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
| 28-63 | reserved | | zero |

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
| `widgets\widgets.json` | the active preset and which plugins are on |
| `widgets\presets\<name>.json` | one file per preset |
| `sim\deltabest\<track - class>.txt` | best lap per track and class, for the delta |
| `sim\usage\<track - class>.txt` | fuel and energy per lap |

A preset file:

```json
{
  "name": "GT3 endurance",
  "style": "minimal",
  "gazeDim": false,
  "game": "le mans ultimate.exe",
  "widgets": {
    "builtin.simracing/delta": {
      "enabled": true, "anchor": "world",
      "position": [0.0, -0.06, -0.85], "orientation": [0, 0, 0, 1], "width": 0.26,
      "opacity": 1, "locked": false, "options": { "scale": 1 }
    },
    "example.clock/clock": { "enabled": true, "anchor": "head", "opacity": 0.85, "locked": false, "options": {} }
  }
}
```

`position` (meters) and `orientation` (quaternion x, y, z, w) are relative to the recentered pose for
`"world"` widgets (`"positions": "recentered"`) and to the head for `"head"` ones (+x right, +y up, -z
forward). A widget without them appears at its default spot the next time it's shown. Presets from before
`"positions"` existed kept raw tracking coordinates: their cockpit widgets go back to their default spots
once (sizes stay).
