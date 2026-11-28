#!/usr/bin/env python3
"""Measure Doodler's output timing (design §8.3, spike S1).

Runs the FM-1's internal clock (F8 at 24 PPQN, over USB), optionally with
every track playing (--tracks), with and without screen stress, and prints
two views of the timing:

- Device: how late each event (clock tick or note) left the FM-1 compared
  with its due time, measured on the FM-1 with its 24 MHz timer. This is the figure the
  design's target applies to: p95 under 1 ms, max under 2 ms.
- Host: the spacing of F8 messages as they arrive on this computer. It
  includes USB and the host's MIDI stack, so it is only a sanity check.

    python tools/timing_test.py                    clock only, 20 s per run
    python tools/timing_test.py --tracks           every track playing too
    python tools/timing_test.py --seconds 60 --bpm 120 --no-stress

Since Phase 2 the firmware always wakes in ISR mode. --modes only matters
with the spike S1 firmware (analysis/spike-s1.md).

Close other programs using the FM-1's port. Needs python-rtmidi.
"""
import argparse
import statistics
import sys
import threading
import time

import rtmidi

MODES = ['TICK', 'ISR', 'LEAD', 'SPIN']
HEADER = [0xF0, 0x7D, 0x44, 0x44]
FIELDS = ['mode', 'bpm10', 'running', 'stress', 'count', 'mean_us', 'p50_us', 'p95_us',
          'p99_us', 'max_us', 'over_5ms', 'elapsed_ms', 'iterations', 'isr', 't4_khz', 'dropped',
          'send_mean_us', 'send_max_us', 'gen_mean_us', 'gen_max_us', 'burst_max', 'flash_write_ms']


def open_port(cls, name):
    port = cls()
    names = port.get_ports()
    index = next((i for i, p in enumerate(names) if name.lower() in p.lower()), None)
    if index is None:
        sys.exit(f'No port matching "{name}": {names}')
    port.open_port(index)
    return port, names[index]


def percentile(values, p):
    ordered = sorted(values)
    if not ordered:
        return 0.0
    k = (len(ordered) - 1) * p / 100.0
    lo = int(k)
    hi = min(lo + 1, len(ordered) - 1)
    return ordered[lo] + (ordered[hi] - ordered[lo]) * (k - lo)


class Device:
    def __init__(self, port):
        self.out, self.out_name = open_port(rtmidi.MidiOut, port)
        self.inp, self.in_name = open_port(rtmidi.MidiIn, port)
        self.inp.ignore_types(sysex=False, timing=False, active_sense=True)
        self.lock = threading.Lock()
        self.ticks = []       # host arrival times of F8, seconds
        self.notes = 0        # note-ons received
        self.reply = None
        self.inp.set_callback(self._on_message)
        # The FM-1 drops output until USB reports a listener, so the first
        # message after opening the port can be lost. Give it a moment.
        time.sleep(0.5)

    def _on_message(self, event, _data):
        now = time.perf_counter()
        message, _delta = event
        if message[0] == 0xF8:
            with self.lock:
                self.ticks.append(now)
        elif message[0] & 0xF0 == 0x90 and len(message) == 3 and message[2]:
            self.notes += 1
        elif message[:5] == HEADER + [0x01]:
            self.reply = message

    def command(self, cmd, *data):
        self.out.send_message(HEADER + [cmd] + list(data) + [0xF7])
        time.sleep(0.05)

    def read(self, tries=3):
        for _ in range(tries):
            self.reply = None
            self.command(0x01)
            deadline = time.perf_counter() + 1.0
            while self.reply is None and time.perf_counter() < deadline:
                time.sleep(0.01)
            if self.reply is not None:
                break
        if self.reply is None:
            return None
        body = self.reply[5:-1]
        values = []
        for i in range(0, len(body) - 4, 5):
            values.append(sum(body[i + k] << (7 * k) for k in range(5)))
        return dict(zip(FIELDS, values))

    def close(self):
        self.inp.cancel_callback()
        self.inp.close_port()
        self.out.close_port()


def run(dev, mode, stress, bpm10, seconds, tracks):
    dev.command(0x05, 0)                       # stop
    time.sleep(0.2)
    dev.command(0x03, MODES.index(mode))
    dev.command(0x07, 0x7F, 1 if tracks else 0)
    dev.command(0x04, bpm10 & 0x7F, (bpm10 >> 7) & 0x7F, (bpm10 >> 14) & 0x7F)
    dev.command(0x06, 1 if stress else 0)
    with dev.lock:
        dev.ticks.clear()
        dev.notes = 0
    dev.command(0x02)                          # reset stats
    dev.command(0x05, 1)                       # start
    time.sleep(seconds)
    d = dev.read()
    dev.command(0x05, 0)
    dev.command(0x06, 0)
    dev.command(0x07, 0x7F, 0)
    with dev.lock:
        ticks = list(dev.ticks)
        notes = dev.notes
    intervals = [(b - a) * 1000.0 for a, b in zip(ticks, ticks[1:])]
    nominal = 60000.0 / (bpm10 / 10.0) / 24.0
    devs = [abs(i - nominal) for i in intervals]
    host = {
        'ticks': len(ticks),
        'notes': notes,
        'bpm': (60000.0 / (statistics.mean(intervals) * 24.0)) if intervals else 0.0,
        'p95_dev_ms': percentile(devs, 95),
        'max_dev_ms': max(devs) if devs else 0.0,
    }
    return d, host


def main():
    ap = argparse.ArgumentParser(description='Spike S1: Doodler internal clock timing.')
    ap.add_argument('--port', default='USB-Midi', help='MIDI port name (substring)')
    ap.add_argument('--seconds', type=float, default=20.0, help='seconds per run')
    ap.add_argument('--bpm', type=float, default=120.0)
    ap.add_argument('--modes', default='ISR', help='spike firmware only: comma list of ' + ','.join(MODES))
    ap.add_argument('--tracks', action='store_true', help='play every track as well as the clock')
    ap.add_argument('--no-stress', action='store_true', help='skip the screen-stress runs')
    args = ap.parse_args()
    modes = [m.strip().upper() for m in args.modes.split(',') if m.strip()]
    for m in modes:
        if m not in MODES:
            sys.exit(f'Unknown mode {m}')
    bpm10 = int(round(args.bpm * 10))

    dev = Device(args.port)
    print(f'Ports: out "{dev.out_name}", in "{dev.in_name}". {args.seconds:g} s per run at {bpm10 / 10:g} BPM.')
    if dev.read() is None:
        dev.close()
        sys.exit('The FM-1 did not answer the timing diagnostics. Is the spike firmware installed?')

    rows = []
    try:
        for stress in ([False] if args.no_stress else [False, True]):
            for mode in modes:
                label = f'{mode}{" +stress" if stress else ""}'
                print(f'  {label:14} ...', end='', flush=True)
                d, h = run(dev, mode, stress, bpm10, args.seconds, args.tracks)
                if d is None:
                    print(' no reply (the FM-1 may have restarted)')
                    rows.append((label, None, h))
                    time.sleep(3)
                    continue
                print(f' {d["count"]} events, {h["notes"]} notes seen on the host, {d.get("dropped", 0)} dropped')
                rows.append((label, d, h))
    finally:
        try:
            dev.command(0x05, 0)
            dev.command(0x03, 0)
            dev.command(0x06, 0)
        finally:
            dev.close()

    print()
    print('Device: lateness of each event against its due time, in microseconds.')
    print('Host: deviation of F8 spacing from nominal, in ms (includes USB and Windows).')
    print()
    print(f'{"Run":14} {"events":>6} {"mean":>6} {"p50":>6} {"p95":>6} {"p99":>6} {"max":>6} {">5ms":>5} '
          f'{"iter/s":>7} {"isr/s":>7} {"T4 MHz":>7} | {"host p95":>8} {"host max":>8} {"BPM":>7}  verdict')
    for label, d, h in rows:
        if d is None:
            print(f'{label:14} {"(no reply)":>6}')
            continue
        secs = max(d['elapsed_ms'], 1) / 1000.0
        ok = d['p95_us'] < 1000 and d['max_us'] < 2000
        print(f'{label:14} {d["count"]:6} {d["mean_us"]:6} {d["p50_us"]:6} {d["p95_us"]:6} {d["p99_us"]:6} '
              f'{d["max_us"]:6} {d["over_5ms"]:5} {d["iterations"] / secs:7.0f} {d["isr"] / secs:7.0f} '
              f'{d["t4_khz"] / 1000:7.3f} | {h["p95_dev_ms"]:8.2f} {h["max_dev_ms"]:8.2f} {h["bpm"]:7.2f}  '
              f'{"PASS" if ok else "fail"}')
    print()
    for label, d, h in rows:
        if d and 'send_mean_us' in d:
            print(f'{label:14} per dispatch (one burst): mean {d["send_mean_us"]} us, max {d["send_max_us"]} us; '
                  f'per sequencer tick: mean {d["gen_mean_us"]} us, max {d["gen_max_us"]} us; '
                  f'largest burst {d["burst_max"]} events')
    print()
    print('Target (design §8.3): device p95 < 1000 us and max < 2000 us.')
    print('Percentiles are histogram upper bounds (50 us buckets).')


if __name__ == '__main__':
    main()
