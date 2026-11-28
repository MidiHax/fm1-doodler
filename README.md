# Doodler

A generative MIDI sequencer for the **M-VAVE FM-1**: custom firmware with 16 tracks, each running a PAD, DRONE or MOTIF engine that follows one shared harmony. It sends MIDI only; the one sound it makes is the metronome click.

![Doodler's Perform page](html/img/screens/perform.png)

- **[Help guide](https://midihax.github.io/fm1-doodler/html/)**: how every page and control works, with screens captured from the device.
- **[Cheat sheet (PDF)](https://midihax.github.io/fm1-doodler/html/cheatsheet.pdf)**: one printable page with the keys, the pages and the MIDI map.
- **[Flash the firmware](https://midihax.github.io/fm1-doodler/html/flash.html)**: install it from desktop Chrome or Edge over USB. No software to install.

## Firmware

<!-- firmware: written by tools/make_site.py --firmware -->
**Version 0.1.0** (build `a10555140fc2e87a`, 2026-11-28 21:10 UTC)

- [`html/firmware/Doodler.fwsc`](html/firmware/Doodler.fwsc): the firmware package, 492,084 bytes, for the [flash page](https://midihax.github.io/fm1-doodler/html/flash.html) or your own flasher.
- SHA-256: `f626438b0df2d17262b0488d94400eca5d52e26bcda3a38b84d5146be11735fe`
- Update identity `FM-1_8000014`, FM1 Open SDK family 7. Details in [`manifest.json`](html/firmware/manifest.json).
<!-- /firmware -->

Built the same way as [FM1-MidiProc](https://github.com/MidiHax/fm1-midi-processor), and reuses its build system, flasher, screen layer and MIDI I/O.

## Repository

| Folder | Contents |
|---|---|
| `src/` | Firmware, built on the [FM1 Open SDK](https://github.com/m-vave/fm1_open). See [`src/README.md`](src/README.md). |
| `tools/` | USB flasher (`fm1_flash.py`), preset backup/restore and SysEx, modulation, song and MIDI/clock tests (`preset_sysex.py`), timing test (`timing_test.py`), host tests (`host_tests/run.bat`) |
| `html/` | The help site, cheat sheet and flash page; `tools/make_site.py` captures the screen pictures from the FM-1, packages the firmware and prints the PDF |

## Build and flash

Needs the JieLi PI32 toolchain 2.5.3 and `python-rtmidi`:

```
set FM1_PI32_TOOLCHAIN=C:\JL\pi32
python tools\fm1_flash.py --build
```

`--build` builds the firmware and flashes it to a connected FM-1. For a first install from stock firmware, use the updater page instead: see [`src/README.md`](src/README.md).

Doodler is unofficial firmware. It isn't made or supported by M-VAVE. Use it at your own risk.
