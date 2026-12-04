# GTAVI-FPP

First person for GTA VI. The game has a first-person view at eye level (the
one the phone-camera glitch leaves on) but never lets you pick it; this mod
switches it on and off with one button.

| Switch | |
| --- | --- |
| Keyboard | **V** |
| Pad | **D-pad Right** |

The game starts in third person. In the first seconds after you get control
of the character the game has not set up its camera yet; switching works as
soon as it has.

## Install

Two versions; use **one** of them, not both.

### With VILoader

For players who use [VILoader](https://github.com/Qubovskyy/VILoader) (other
mods, the F7 menu).

1. Install VILoader.
2. Copy `fp_camera.dll` and `fp_camera.ini` to `mods\` next to the game's
   executable.

The F7 menu lists it as `fp_camera`; the log is `mods\viloader.log`.

### Without a loader

1. Copy `standalone\xinput1_4.dll` and `standalone\fp_camera.ini` next to the
   game's executable.

`xinput1_4.dll` passes every XInput call on to the real one in
`C:\Windows\System32`, so pads keep working. Its log is `GTAVI-FPP.log` next to
it. To remove the mod, delete the DLL.

## Settings (fp_camera.ini)

```ini
enabled = off         ; on = first person already when the game starts
toggle_key = 86       ; keyboard key that switches it (virtual-key code: 86 = V, 117 = F6)
pad_toggle = on       ; D-pad Right switches it too
```

## Build

From a "x64 Native Tools Command Prompt for VS" (Visual Studio 2022 or later):

```
build.bat
```

gives `build\fp_camera.dll` (VILoader) and `build\standalone\xinput1_4.dll`
(no loader), each with its `fp_camera.ini`.

## How it works

The follow camera has view modes, and mode 2 is first person. The current mode
is a field of a camera settings record the game keeps in a hash table. The mod
finds the game's own first-person check by a byte pattern (no fixed
addresses), reads from it where that table is, and while it is on keeps the
mode at 2; off puts the game's mode back. All memory reads are crash-safe, so
an early start or another game build only means the mod does nothing.

- `src/fp_camera.cpp`: the mod, written against the VILoader API
  (`include/viloader.h`, `viloader.hpp`).
- `standalone/standalone.cpp`: the loader-free version: the XInput proxy, and
  the few VILoader functions the mod uses (pattern scan, safe reads and writes,
  keys and pad, settings, log).

Tested with the 1.0.2.1 build.

## Rules

Single-player only. Use it only with a game you own.
