# Doodler firmware

Custom firmware for the M-VAVE FM-1, based on the official [FM1 Open V14](https://github.com/m-vave/fm1_open) source and SDK, and on FM1-MidiProc's app layer.

## Current state: Phase 8 (version 0.1.0)

- A 2 s splash screen, then the **Perform page (HOME)**:
  - the header: BPM (an external clock's as measured), RUN/STOP or EXT, and `M` in mute mode,
  - the harmony row: key, mode, numeral and chord (`C MAJ vii° B°`), amber while a change is pending,
  - the preset (`P03*`: `*` = unsaved changes), the song's position (`SEQ1 A3/8`) while one is armed or plays, bar.beat, and the 16 tracks with their engine and state,
  - the knob footer for the selected track's engine (§9.4), with modulated values in pink while running.
- **Track pages (EDIT):** the selected track's engine and all its settings (NZ pool and lane, accent masks, velocity low, offset, probability), with modulated values in pink; press EDIT again for its output (channel, port, velocity, humanize, swing, mod, transpose, note range).
- **Noise page (ARP, third):** X, Zoom, Ruff, Persistence, the selected NZ track's Lane and Pool, and every NZ track's pattern as a bar strip.
- **LFOs and Mod Matrix (LFO):** four LFOs with a one-cycle preview; the 16 slots, edited with SELECT, ALGORITHM (on/off) and KNOB 1–4 (source, destination, track, amount).
- **Pattern and Rhythm Editors (ARP):** user patterns and rhythms 25–64 are edited in place (heard at once) and saved to Flash with REC; factory ones 1–24 can be copied into a user slot. A USED BY line lists the presets that use the item.
- **Harmony page (ENV):** key, mode, type, invert and quantize.
- **Chord Sequencer and Song (SEQ):** the preset's chord sequence (KNOB 1). The Chord Sequencer edits a section's 8 steps (length, key, mode, degree, type; KNOB 2 picks the section); the Song edits its 16 slots (section, repeats), length and name. Edits are heard at once; REC twice saves the library.
- **Clock page (GLO):** BPM, beats per bar, swing amount and grid, clock source (INTERNAL, TRS, USB, BLE), ticks without START (WAIT/FOLLOW), clock and start/stop out ports, the external clock as received, and the scheduler's timing statistics.
- **Metronome page (GLO, second):** click on/off (also REC), time base, beats per bar, click and first-beat frequencies, the MASTER level.
- **MIDI In page (FX):** control and transpose channels, keyboard mode, Program Change, thru and Harmony out, the last message received and the MIDI mod sources.
- **SAVE pages:** Presets (P00–P16: PLAY loads, REC twice saves, KNOB 1–2 edit the name), Libraries (save or revert the user patterns, rhythms and chord sequences) and SysEx (Device ID, answering requests, sending dumps, counters).
- **Keys and buttons on every page (§9.1–9.2):**
  - White keys play and pause tracks; SEL + white key toggles a track's Mod.
  - Black keys I–VII set the degree; with SEL held, the chord type.
  - ARM arms the chord sequence: it starts at the next bar or with PLAY, and pressed again ends with the step (blinking while armed or ending, lit while the song plays).
  - RSY restarts every playing motif at the next downbeat (it blinks until then).
  - MOD switches MOD ALL: off freezes every mod slot (lit while modulation runs).
  - TAP sets the tempo (not with an external clock); SEL + TAP switches the white keys to mute mode.
  - PLAY starts and stops; with an external clock it arms and disarms every track (on the SAVE pages it loads, reverts or sends instead). SEL + PLAY is PANIC.
  - The PRESETS encoder selects a track. KNOB 1–4 edit the footer's four settings.
- **Sequencing:**
  - The last preset loaded or saved is loaded at power-up (P00 the first time; every track in it starts paused).
  - Any track can run any engine. PAD voices the chord (Appendix B: six spreads, strum, quantize, retrigger, Chord Invert). DRONE holds or plays a cadence (Appendix C). MOTIF plays factory and user patterns and rhythms.
  - Perlin-noise patterns (NZ: tracks 11 and 12 in P00), swing (on note times; MIDI clock is never swung), humanize, probability, offset and the eight accent masks.
  - Modulation (§7): LFO 1–4, MOD 1–4 and 16 slots, worked out every tick. The engines read the modulated copy of each track; the preset's values never change. Play modulation silences a track; CC slots send on the track's channel when the value changes.
  - The song (§4.2): steps land on their own tick; KEEP keeps the key or mode in effect; the song loops; STOP re-arms it; a degree key overrides the chord until the next step.
  - MIDI clock (F8) and Start/Stop/Continue go to the preset's clock-out and start-out ports, never back to an external clock's input.
  - External clock (§8.1): each F8 is split into 4 sequencer ticks at the measured interval; START, STOP (a second one disarms every track), CONTINUE, Song Position Pointer, WAIT or FOLLOW for ticks without START.
  - The metronome (§8.4) clicks on the audio output at the sample of its tick, with either clock.
- **Storage (Appendix H):** presets, user libraries and settings in the user Flash partition, CRC-checked, the libraries and settings in A/B copies. A Flash write takes 27 ms; those caused by SysEx wait until the transport stops.
- **SysEx (H.5):** preset, library and everything dumps and requests. `python ../tools/preset_sysex.py --backup FILE` / `--restore FILE` from a computer.
- **MIDI input (§10):** the control channel (keyboard modes, the Appendix F CCs, Program Change, velocity, mod wheel, bend and aftertouch as mod sources), the transpose channel, thru from TRS and Bluetooth to USB, and Harmony out.

## Layout

| Path | Purpose |
|---|---|
| `app/dd_core.h` | **The musical model, with no SDK calls**, built on the PC by `../tools/host_tests/run.bat` as well as for the FM-1 |
| `app/harmony.c` | Scales, chord building and names, note pools, quantized changes (§4.1) |
| `app/factory.c` | Factory patterns and rhythms 1–24, and P00 (Appendix G) |
| `app/motif.c` | MOTIF engine (§5.4) |
| `app/pad.c` | PAD engine and voicings (§5.2, Appendix B), and the held-note set PAD and DRONE share |
| `app/drone.c` | DRONE engine and cadences (§5.3, Appendix C) |
| `app/lfo.c` | LFO shapes, synced and free rates, probability, reset (§7.1) |
| `app/modmatrix.c` | Mod slots, MOD 1–4, the modulated tracks and harmony offsets, CC slots (§7.2, Appendix E) |
| `app/noise.c` | Perlin noise patterns (§5.4.2) and the swing warp (§8.2) |
| `app/library.c` | User patterns and rhythms 25–64 and their library bodies (H.3) |
| `app/chordseq.c` | Chord sequences 1–8, their library body (H.3), and song playback and ARM (§4.2) |
| `app/midiin.c` | The control channel, the transpose channel, thru and Harmony out (§10, §6.3, Appendix F) |
| `app/preset.c` | The preset body: encode, and decode with every field checked (H.1, H.2) |
| `app/storage.c` | Flash records: CRC, presets one per sector, A/B copies (H.4); the Flash is passed in, so the PC tests simulate it |
| `app/sysex.c` | Dump packets, 7-bit packing, receiving and sending (H.5) |
| `app/seq.c` | One sequencer tick: modulation, the song, harmony quantize, then every playing engine; engine changes, pause/resume, RSY, Play gating, PAD/DRONE humanize |
| `app/sched.c` | Time-ordered event queue (§8.2) |
| `app/router.c` | Output router and note tracker (§6) |
| `app/doodler.h` | Firmware declarations (includes `dd_core.h`) |
| `app/transport.c` | Internal and external clock on TIMER4, ISR wake-ups, 5 ms lookahead, dispatch, the metronome's timing, timing statistics, diagnostic SysEx (`F0 7D 44 44 ...`: statistics, START/STOP, tempo, track play, the ARM key, metronome on/off, input waiting, screen capture) |
| `app/input.c` | Received MIDI: system messages to the clock, channel messages to `midiin.c`; Harmony out and Program Change from the main loop |
| `app/store.c` | The edit buffer, load and save, libraries, settings and SysEx on the FM-1; Flash writes held until STOP |
| `app/keys.c` | Keys and transport buttons on every page |
| `app/pages_perform.c`, `pages_track.c`, `pages_editors.c`, `pages_mod.c`, `pages_harmony.c`, `pages_clock.c` (Clock, Metronome), `pages_midi.c`, `pages_song.c`, `pages_store.c` | Pages |
| `app/midi_router.c` | Input queue from the routing task to the control task (each message stamped with TIMER4 on arrival), and the USB/BLE output queue. A run of messages for one port goes to the SDK in one call. Build.ps1 compiles it without LTO by file name. |
| `app/transfer.c` | SysEx input: our messages are queued from the routing task to the control task. Build.ps1 compiles it without LTO by file name. |
| `app/screen.c` | 20x15 text grid on the 240x240 LCD, panel input, page framework, splash. Build.ps1 compiles it without LTO by file name. |
| `app/sdk_hooks.c` | Inert hooks that the engine library requires: project, samples and the DX7 library |
| `app/audio_output.c` | Output mix: synth audio discarded, USB and Bluetooth audio pass through, metronome click |
| `app/board/` | Board drivers for the LCD, panel scanner and I2S audio. Unchanged from upstream, except that `device.c`'s panel-scan interrupt also calls `dd_timer_isr()` (timing wake-ups). |
| `app/synth/engine.h` | Required by Build.ps1's ABI check. Keep it. |
| `sdk/` | M-VAVE binary SDK. **Do not edit.** Build.ps1 checks every file against `sdk/manifest.json`. |

## Tests

- `../tools/host_tests/run.bat`: the core on the PC (harmony, factory content, the three engines, sequencer, queue, router, preset and library bodies, Flash records on a simulated Flash with power cuts and corruption, a SysEx loopback of every dump, LFO shapes and rates, noise, swing, accent masks, humanize, probability, offset, the mod matrix, chord sequence bodies, song playback with every ARM transition, and MIDI input: every control-channel CC, the keyboard modes, Program Change, the MIDI mod sources, thru, the transpose channel and Harmony out read back by a second Doodler). It needs the Visual Studio C++ Build Tools.
  - It also plays P00 with every track for 16 bars, through the queue and router, with chord changes, a pause, a mute, an engine change and a resync. It checks that no note is left sounding or started twice, and compares the MIDI with `../tools/host_tests/golden/p00_16bars.txt`. A second run (`p00_mod_16bars.txt`) adds all 16 mod slots, swing, humanize, probability, offset, accent masks, MOD ALL and Mod OFF. A missing golden file is written from the run; delete it to accept a deliberate change, and check the new one.
- `python ../tools/timing_test.py --tracks`: on the device, the lateness of every clock tick and note against its due time.
- `python ../tools/preset_sysex.py --test`, then `--verify` after a restart: on the device, every SysEx dump and request round trip, refusals, and that what was written survives a reboot. It writes P16, user pattern and rhythm 64, and chord sequence 8.
- `python ../tools/preset_sysex.py --mod-test [SECONDS]`: plays the host test's modulated preset from the edit buffer (nothing is written to Flash) and checks the MIDI: notes balanced and none left sounding, the CC sweep, accent velocities, swing timing, and the scheduler's lateness.
- `python ../tools/preset_sysex.py --song-test`: arms a two-section song through a PAD (edit buffer, and chord sequence 8, both put back afterwards) and checks every chord change in the MIDI, KEEP carrying the key into the next lap, disarming at the end of the step, and the timing.
- `python ../tools/make_site.py`: refreshes the help site in `../html/`: captures every page from the FM-1 while a demo preset plays (diagnostics 0B and 0C; the edit buffer is put back), copies the firmware package and its manifest for `flash.html`, and prints `cheatsheet.html` to PDF with a headless Edge or Chrome. `--screens`, `--firmware`, `--pdf` do one part.
- `python ../tools/preset_sysex.py --midi-test`: the PC plays the DAW (edit buffer only, put back afterwards). It sends control-channel notes and CCs and checks Harmony out's answers, a transpose channel, the tempo, track and transport CCs, and Program Change. Then it sends MIDI clock: WAIT FOR START, 120 BPM (every note on its 1/16, the round trip, the device's lateness, input waiting, metronome clicks), a change to 90 BPM, STOP, CONTINUE, a second STOP, PLAY, a Song Position Pointer, and FOLLOW TICKS. Its Program Change loads P00, so the FM-1 starts on P00 next time.

The lowercase letters and music symbols in `app/screen.c` are generated by `python ../tools/font_glyphs.py` from row pictures (`--preview` prints them).

### Constraints from the SDK

These are the same as for FM1-MidiProc:

- `sdk/lib/libfm1_engine.a` is linked whole. It still contains the DX7 engine and sequencer. This firmware never sends them MIDI and mutes their output.
- The library calls these app hooks: `groove_screen_*`, `groove_midi_*`, `groove_project_*`, `groove_samples_*`, `groove_transfer_*`, `groove_fm_*` and `fm1_audio_*`. They must all exist.
- `fm1_app_midi_received` runs on the routing task. `fm1_midi_send_port`, the screen, Flash and the controls are control-task only.
- Firmware-update SysEx is handled by the SDK before `fm1_app_sysex`, so this firmware can't block re-flashing.
- `dd_end_of_iteration()` must stay the last call of `groove_screen_control` (see "Control wake-ups" in `midi_router.c`).
- The user Flash partition holds Doodler's records (Appendix H.4). The first save erases whatever the stock firmware left in those sectors.

## Build

Requires Windows x64, PowerShell and **JieLi Windows toolchain 2.5.3**, which provides PI32v2 clang 4.0.1. Download the [2.5.3 installer](https://jl-update.oss-cn-shenzhen.aliyuncs.com/2.5.3.exe) and follow the [installation guide](https://doc.zh-jieli.com/Tools/zh-cn/dev_tools/dev_env/jl_toolchain.html). Then:

~~~powershell
$env:FM1_PI32_TOOLCHAIN = 'C:\JL\pi32'
.\build.bat
~~~

The build produces:

- **`build\dx7\generated\FM1_OFFICIAL_OPEN.fwsc`**: the firmware. Build.ps1 also checks the linked image (`build\dx7\firmware-report.json`).
- **`build\updater\Doodler-Updater.html`**: a local flashing page made by `tools\Make-Updater.ps1`. It's the SDK's own updater with this firmware embedded, plus the stock V15 image for rollback.

## Flash

**Quick path (the device already runs Open-based firmware, such as FM1-MidiProc):** from the project root, run `python tools\fm1_flash.py --build`. It builds, then flashes over USB MIDI. Run `python tools\fm1_flash.py --info` to see the installed build. It needs `python-rtmidi`, and no other program may hold the FM-1's MIDI port. If an update is interrupted, run the script again: it resumes from the loader.

**First install, or from stock firmware:**

1. Back up any projects, voices and samples you want to keep, using the [M-VAVE workbench](https://open.m-vave.com/fm1-workbench).
2. Close any other app that uses the FM-1's MIDI ports.
3. Open `build\updater\Doodler-Updater.html` in Chrome or Edge. Pick **English** at the top right, and allow MIDI/SysEx access.
4. Stay on the **Device update** tab. Connect the device, tick the backup confirmation and start the update. If the page asks for **Force flash**, tick it and continue.
5. Keep USB connected until the page reports success.

**Rollback:** use **Restore original V15** on the same page.

## License

APP: [GPLv3 with the FM1 SDK linking exception](LICENSE.md). The SDK is a binary with separate terms. See [THIRD_PARTY.md](THIRD_PARTY.md).
