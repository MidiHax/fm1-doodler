# Doodler

A generative MIDI sequencer for the **M-VAVE FM-1**: custom firmware with 16 tracks, each running a PAD, DRONE or MOTIF engine that follows one shared harmony. It sends MIDI only; the one sound it makes is the metronome click.

![Doodler's Perform page](html/img/screens/perform.png)

- **[Help guide](html/index.html)**: how every page and control works, with screens captured from the device.
- **[Cheat sheet (PDF)](html/cheatsheet.pdf)**: one printable page with the keys, the pages and the MIDI map.
- **[Flash the firmware](html/flash.html)**: install it from desktop Chrome or Edge over USB (serve `html/` over https or `python -m http.server`).

## Firmware

<!-- firmware: written by tools/make_site.py --firmware -->
**Version 0.1.0** (build `a10555140fc2e87a`, 2026-11-28 21:10 UTC)

- [`html/firmware/Doodler.fwsc`](html/firmware/Doodler.fwsc): the firmware package, 492,084 bytes, for [`html/flash.html`](html/flash.html) or your own flasher.
- SHA-256: `f626438b0df2d17262b0488d94400eca5d52e26bcda3a38b84d5146be11735fe`
- Update identity `FM-1_8000014`, FM1 Open SDK family 7. Details in [`manifest.json`](html/firmware/manifest.json).
<!-- /firmware -->

## Status

**Status:** all 8 phases of the build plan (version 0.1.0).
- All three engines (PAD, DRONE and MOTIF) run on any of the 16 tracks and follow the shared harmony, in time: under 0.5 ms late at worst with every track playing and every mod slot on.
- Presets P01–P16, user patterns and rhythms (25–64) with their editors, saved to Flash, with SysEx backup and restore (`tools/preset_sysex.py`).
- Modulation: 4 LFOs, 4 fixed modulators and a 16-slot mod matrix reaching harmony, noise, track settings and CCs. Perlin-noise patterns, swing, humanize, probability, offset and accent masks.
- A chord sequencer: 8 sequences of four 8-step sections and a 16-slot song, armed from the ARM key.
- MIDI input: a control channel (notes for the chord, the Appendix F CC map, Program Change, MIDI mod sources), a transpose channel, thru and Harmony out.
- An external clock from TRS, USB or Bluetooth, and the metronome click.

- Built the same way as [FM1-MidiProc](https://github.com/MidiHax/fm1-midi-processor), and reuses its build system, flasher, screen layer and MIDI I/O.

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
