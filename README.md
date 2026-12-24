# UzeTracker SDL

A port of [UzeTracker](https://github.com/danboid/UzeTracker), the ProTracker style
music tracker for the [Uzebox](https://uzebox.org), to the Simple DirectMedia Layer (SDL)
library.

<img src="images/uzetracker.png" alt="UzeTracker SDL playing Orbit Seven" />

* The editor, sequencer and exporter are the console version's own code, so keys, effects
  and files behave the same.
* Utilizes the same .uzt song files as the Uzebox version.
* The Uzebox sound engine emulation code is based upon
  [UzeSynth](https://github.com/danboid/UzeSynth-DPF).
* Extra features for the SDL port: **WAV export**, MIDI ports through [RtMidi](https://github.com/thestk/rtmidi)
  (in and out), long file names and folders, a selectable interface size, and conversions
  from the command line.

## Building

You need CMake 3.16, a C++17 compiler and the SDL 2 or 3 development libraries and headers.

**Linux** (Debian/Ubuntu; use `libsdl3-dev` where it exists):

```sh
sudo apt install build-essential cmake libsdl2-dev libasound2-dev
cmake -S . -B build
cmake --build build -j
./build/uzetracker songs/ORBIT.UZT
```

**macOS**: `brew install cmake sdl3`, then the same two `cmake` commands. The result is
`build/UzeTracker.app`.

**Windows**, cross-compiled from Linux into a single `.exe` that needs no DLLs:

```sh
sudo apt install mingw-w64 cmake git
cmake -S . -B build-win -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64-x86_64.cmake -DUZT_FETCH_SDL=ON
cmake --build build-win -j
```

**MS-DOS / FreeDOS**, cross-compiled with [DJGPP](https://github.com/andrewwutw/build-djgpp/releases)
(its `bin` folder must be in the `PATH`):

```sh
cmake -S . -B build-dos -DCMAKE_TOOLCHAIN_FILE=cmake/i586-pc-msdosdjgpp.cmake -DUZT_FETCH_SDL=ON
cmake --build build-dos -j
dos/package.sh build-dos UZETRACK
```

SDL's DOS support is not in a stable release yet, so this downloads a fixed development version
of SDL 3 (3.5.3).

MSYS2's MinGW-w64 on Windows should work with the plain commands too.

| CMake option | |
|---|---|
| `-DUZT_SDL=3` / `2` / `AUTO` | Which SDL to use. AUTO takes SDL 3 if it is installed |
| `-DUZT_FETCH_SDL=ON` | Download SDL and link it statically |
| `-DUZT_MIDI=OFF` | Build without MIDI ports (no ALSA needed) |
| `-DUZT_JACK=ON` | Linux: also support JACK MIDI |

`ctest --test-dir build` runs the tests: every song in `songs/` is saved, exported and
rendered, the exported `.inc` is played by a separate implementation of the kernel's song
player, and all samples must equal the WAV's. ORBIT's export must also equal the one made
by UzeTracker on the console.

## Keys

All of [UzeTracker's keys](https://github.com/danboid/UzeTracker#keys-protracker-23) work.
The most important ones, and those that are new:

| Key | |
|---|---|
| Space | Stop / edit mode |
| Right Alt / Right Ctrl / Right Shift | Play song / play pattern / record |
| Alt+D / Alt+S | Disk Op / patch editor |
| Ctrl+S | Save the song |
| **Alt+M** | Setup: MIDI ports, mixer, WAV format, interface size |
| **Alt+=** / **Alt+-** | Larger / smaller interface |
| **F11** | Full screen |
| **Alt+Q** | Quit |
| **Alt+N** (or click the song's name) | Rename the song (in the patch editor: the patch, as before) |

* Without a Right Ctrl key, use Right Cmd (Mac) or the Menu key.
* The music keys go by position, shortcuts and hex digits by the letter on the key, so
  QWERTZ and AZERTY keyboards work.
* The mouse works as on the console, plus the wheel. Files can be dropped on the window.
* Some Linux desktops keep Alt+F7, Alt+F8 or similar for themselves. Turn those shortcuts off
  in the desktop's settings if you use "play from stored row".

## Disk Op

As on the console, with folders (Backspace = parent folder) and these additions:

| Key | |
|---|---|
| **W** | Export the song as `NAME.wav` |
| X | Export as `NAME.inc` for games |
| S / P | Save song / patches |

After the WAV's name you are asked whether to **play into the loop and fade out** (8 seconds),
for listening. Answer No to end exactly where the song loops. That file also carries loop
points (a `smpl` chunk) for players and samplers that read them. Muted channels stay silent, so
single channels can be exported. The format is set in Setup: 44100 or 48000 Hz 16 bit, or the
console's own 15734 Hz 8 bit samples.

At start-up `PATCHES.INC` is loaded from the start folder. If there is none, a built-in copy of
UzeTracker's default bank is used.

Files for a real Uzebox: names of up to 8 characters stay readable on its FAT16 card, and a
console with 128 KB of SPI RAM loads songs of up to 80 patterns. Saving a longer song says so.

## MIDI

* **In**: all ports are opened by default, and devices may be plugged in at any time. Notes
  play the current patch and are written in edit or record mode. Program change selects a patch.
* On DOS the port is an MPU-401, see below.
* **Out**: off by default. Choose a port in Setup to send what the tracker plays, in the Uzebox
  layout: channels 1-3 wave, channel 4 noise with the patch number as the note.
* **MIDI file import** is in Disk Op, as on the console.

## Interface size

Choose 100% (640x480) to 800%, or automatic, in Setup, with Alt+= / Alt+-, or with
`--scale 150`. Sizes that don't fit the display are skipped. The window can also be dragged to
any size. In-between sizes such as 150% stay sharp.

## MS-DOS

`UZETRACK.EXE` is a 32 bit program and needs `CWSDPMI.EXE` next to it.

* 486DX or better (Pentium recommended), 8 MB of memory, VESA 1.2 graphics with 640x480 in 256
  colours. The mouse needs a driver such as CTMOUSE.
* Sound Blaster 2.0, Pro or 16, found through the `BLASTER` variable. The audio rate is 20000 Hz,
  which all of them can time exactly.
* If playback stutters, try `UZETRACK --raw`. WAV export of a one minute song takes about half a
  minute on a Pentium.
* File names have 8 characters, unless a long file name driver such as DOSLFN is loaded. The
  settings are in `UZETRACK.INI` next to the program.
* **MIDI in and out** through an MPU-401 port in UART mode. `BLASTER` must name it (`P330`). A Sound
  Blaster 16 or AWE (`T6` or higher) needs nothing else. For other cards give the IRQ once with
  `UZETRACK --mpu 330,9`. It is remembered; `--mpu off` switches MIDI off. The port is never searched
  for, because some SCSI controllers use the same address.
* There is no interface size to choose. Everything else is the same.

## Small and old machines

Everything fits a 640x480 screen: 80x30 characters, with 20 pattern rows (the console shows 15).

```sh
uzetracker --fullscreen --scale 100 --software --8bit --raw --rate 22050
```

`--8bit` opens an 8 bit mono sound device, `--raw` skips the resampling filter, and `--software`
draws without a GPU. Only changed screen rows are redrawn and uploaded. Without any sound device the tracker still
runs. The machine does need an SDL 2 port and a C++17 compiler.

## Command line

```sh
uzetracker --export-wav tune.wav --fade tune.uzt     # no window
uzetracker --export-inc tune.inc tune.uzt
uzetracker --save tune.uzt tune.mid PATCHES.INC      # import with a patch bank
```

`uzetracker --help` lists everything.

## Differences from the console version

* No joypad pointer.
* The sequencer runs in step with the audio, not the display.
* **Mixer** in Setup: UzeTracker on the console uses the kernel's inline mixer, which is the
  default here. Games using the kernel's default VSYNC mixer have slightly different noise.
* An imported MIDI file is a new, unnamed song, so Ctrl+S can't overwrite the previous one.

## Source

| | |
|---|---|
| `src/core` | UzeTracker's sources, adapted. `diskop.c` is largely new and `setup.c` is new |
| `src/engine` | From UzeSynth, unmodified except for an alignment macro for DOS: voices, mixer, `.inc` parser |
| `src/platform` | SDL window/keyboard/audio, sound output and WAV, RtMidi, files, MPU-401 for DOS |
| `dos` | DOS readme and packaging, CWSDPMI r7 (its own licence, see `CWSDPMI.DOC`) |
| `third_party/rtmidi` | RtMidi 6.0.0 (its own MIT-style licence) |

GPL v3 or later, like UzeTracker, UzeSynth and the Uzebox kernel.
