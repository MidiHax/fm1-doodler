"""Doodler preset and library SysEx (design Appendix H.5) over USB MIDI.

  python tools/preset_sysex.py --backup doodler.syx   everything: P01-P16, patterns, rhythms, chord seqs
  python tools/preset_sysex.py --restore doodler.syx  send a backup back
  python tools/preset_sysex.py --test                 round trips (writes P16, user item 64, chord seq 8)
  python tools/preset_sysex.py --verify               after a reboot: --test's writes are still there
  python tools/preset_sysex.py --mod-test [SECONDS]   Phase 5: play a heavily modulated preset (edit
                                                      buffer only) and check the MIDI and the timing
  python tools/preset_sysex.py --song-test            Phase 6: arm a song and check every chord change
                                                      (edit buffer and chord seq 8, both put back)
  python tools/preset_sysex.py --midi-test            Phase 7: control and transpose channels, Harmony
                                                      out, and an external clock from this computer
                                                      (edit buffer only, put back)

Needs python-rtmidi, and no other program holding the FM-1's MIDI port.
"""
import argparse, json, os, sys, time

try:
    import rtmidi
except ImportError:
    sys.exit('needs python-rtmidi: pip install python-rtmidi')

MODEL = 0x12
PRESET_BODY, PATTERNS_BODY, RHYTHMS_BODY, SEQS_BODY = 1232, 721, 1361, 1665
OBJECTS = 19  # an everything dump: 16 presets, 3 libraries
STATE = os.path.join(os.path.dirname(os.path.abspath(__file__)), '.preset_sysex_test.json')


def pack(body):
    out = []
    for g in range(0, len(body), 7):
        chunk = body[g:g + 7]
        out.append(sum(((b >> 7) & 1) << i for i, b in enumerate(chunk)))
        out.extend(b & 0x7f for b in chunk)
    return out


def unpack(data):
    out = []
    for g in range(0, len(data), 8):
        chunk = data[g:g + 8]
        top = chunk[0]
        out.extend(b | (((top >> i) & 1) << 7) for i, b in enumerate(chunk[1:]))
    return bytes(out)


def checksum(data):
    return (128 - sum(data) % 128) % 128


def packets(device, command, obj, body):
    count = max(1, (len(body) + 97) // 98)
    for i in range(count):
        d = [obj, i, count] + pack(body[i * 98:(i + 1) * 98])
        yield [0xF0, 0x7D, device, MODEL, command] + d + [checksum(d), 0xF7]


class Device:
    def __init__(self, device_id=0):
        self.id = device_id
        self.out = rtmidi.MidiOut()
        self.inp = rtmidi.MidiIn()
        name = lambda ports: next((i for i, p in enumerate(ports) if 'USB-Midi' in p or 'FM-1' in p), None)
        o, i = name(self.out.get_ports()), name(self.inp.get_ports())
        if o is None or i is None:
            sys.exit('FM-1 MIDI ports not found')
        self.out.open_port(o)
        self.inp.open_port(i)
        self.inp.ignore_types(sysex=False, timing=True, active_sense=True)
        self.got = []
        self.inp.set_callback(lambda e, d: self.got.append(e[0]) if e[0] and e[0][0] == 0xF0 else None)
        time.sleep(0.5)  # the first message after opening the port can be lost

    def send(self, m, gap=0.002):
        self.out.send_message(m)
        if gap:
            time.sleep(gap)

    def request(self, command, obj=None, expect=1, timeout=5.0):
        """Ask for dump `command` and collect `expect` whole objects: {(cmd, obj): body}."""
        self.got.clear()
        self.send([0xF0, 0x7D, self.id, MODEL, 0x10 + command] + ([obj] if obj is not None else []) + [0xF7])
        objects, parts, end = {}, {}, time.time() + timeout
        while time.time() < end and len(objects) < expect:
            while self.got:
                m = self.got.pop(0)
                if len(m) < 10 or m[1:4] != [0x7D, self.id, MODEL]:
                    continue
                d = m[5:-1]
                o, i, n = d[0], d[1], d[2]
                if checksum(d[:-1]) != d[-1]:
                    raise RuntimeError(f'bad checksum in object {o} packet {i}')
                key = (m[4], o)
                parts.setdefault(key, {})[i] = unpack(d[3:-1])
                if len(parts[key]) == n:
                    objects[key] = b''.join(parts[key][k] for k in range(n))
            time.sleep(0.01)
        return objects

    def flash_write_ms(self):
        """Duration of the device's last Flash write (timing diagnostics, last value)."""
        self.got.clear()
        self.send([0xF0, 0x7D, 0x44, 0x44, 0x01, 0xF7])
        end = time.time() + 2
        while time.time() < end:
            for m in list(self.got):
                if m[1:5] == [0x7D, 0x44, 0x44, 0x01]:
                    v = m[5:-1][21 * 5:22 * 5]  # value 21
                    return sum(b << (7 * i) for i, b in enumerate(v))
            time.sleep(0.01)
        return None

    def timing(self):
        """The scheduler's statistics (diagnostic SysEx 01): lateness of every event sent."""
        self.got.clear()
        self.send([0xF0, 0x7D, 0x44, 0x44, 0x01, 0xF7])
        end = time.time() + 2
        while time.time() < end:
            for m in list(self.got):
                if m[1:5] == [0x7D, 0x44, 0x44, 0x01]:
                    v = m[5:-1]
                    n = [sum(b << (7 * i) for i, b in enumerate(v[k:k + 5])) for k in range(0, len(v), 5)]
                    keys = ['mode', 'bpm10', 'running', 'stress', 'count', 'mean_us', 'p50_us', 'p95_us', 'p99_us',
                            'max_us', 'over_5ms', 'elapsed_ms', 'iterations', 'isr', 't4_khz', 'dropped']
                    return dict(zip(keys, n))
            time.sleep(0.01)
        return None

    def dump(self, command, obj, body, gap=0.002):
        for m in packets(self.id, command, obj, body):
            self.send(m, gap)


def check(ok, what):
    print(('  ok    ' if ok else '  FAIL  ') + what)
    return ok


def test(dev):
    good = True
    print('Requests')
    p00 = dev.request(0, 0).get((0, 0))
    good &= check(p00 is not None and len(p00) == PRESET_BODY and p00[1:13] == b'P00 INIT    ', 'P00: 1,232 bytes, named "P00 INIT"')
    if not p00:
        return False
    edit = dev.request(0, 0x7F).get((0, 0x7F))
    good &= check(edit is not None and len(edit) == PRESET_BODY, 'edit buffer')

    print('Preset dump to P16, then read back')
    body = bytearray(p00)
    body[1:13] = b'ROUNDTRIP 16'
    body[22:24] = (1337).to_bytes(2, 'little')       # 133.7 BPM
    body[48 + 64 * 2 + 34] = 2                       # track 3 octave 2
    body[48 + 64 * 0 + 1] |= 1                       # track 1 armed
    dev.dump(0, 16, bytes(body), gap=0)              # a burst, as fast as the port takes it
    time.sleep(0.6)                                  # Flash write after 100 ms of quiet
    back = dev.request(0, 16).get((0, 16))
    good &= check(back == bytes(body), 'P16 reads back byte for byte')
    ms = dev.flash_write_ms()
    print(f'        Flash write of one preset sector (erase + write): {ms} ms')

    print('Library dumps, then read back')
    pats = dev.request(2, expect=1).get((2, 0))
    rhys = dev.request(3, expect=1).get((3, 0))
    good &= check(pats is not None and len(pats) == PATTERNS_BODY, 'pattern library: 721 bytes')
    good &= check(rhys is not None and len(rhys) == RHYTHMS_BODY, 'rhythm library: 1,361 bytes')
    if not (pats and rhys):
        return False
    pats, rhys = bytearray(pats), bytearray(rhys)
    e = 1 + 39 * 18                                  # pattern 64
    pats[e:e + 18] = bytes([1, 5, 1, 3, 5, 7, 9] + [1] * 11)
    e = 1 + 39 * 34                                  # rhythm 64: EUCLID 5 of 13, rotate 2
    rhys[e:e + 34] = bytes([1, 13, 5, 2, 110] + [0] * 29)
    dev.dump(2, 0, bytes(pats))
    dev.dump(3, 0, bytes(rhys))
    time.sleep(0.8)
    good &= check(dev.request(2).get((2, 0)) == bytes(pats), 'pattern 64 changed, library reads back')
    good &= check(dev.request(3).get((3, 0)) == bytes(rhys), 'rhythm 64 changed, library reads back')
    seqs = dev.request(4, expect=1).get((4, 0))
    good &= check(seqs is not None and len(seqs) == SEQS_BODY, 'chord sequence library: 1,665 bytes')
    if not seqs:
        return False
    seqs = bytearray(seqs)
    e = 1 + 7 * 208                                  # sequence 8: renamed; section D step 8 = 64 eighths of a C# Lydian vii 9TH
    seqs[e:e + 8] = b'TEST-8  '
    seqs[e + 8 + 31 * 5:e + 8 + 32 * 5] = bytes([64, 1, 3, 6, 5])
    dev.dump(4, 0, bytes(seqs))
    time.sleep(0.8)
    good &= check(dev.request(4).get((4, 0)) == bytes(seqs), 'chord sequence 8 changed, library reads back')
    bad = bytearray(seqs)
    bad[e + 8] = 65                                  # a step of 65 eighths: refused
    dev.dump(4, 0, bytes(bad))
    time.sleep(0.8)
    good &= check(dev.request(4).get((4, 0)) == bytes(seqs), 'out-of-range chord sequence refused')

    print('Edit buffer (audition, no Flash)')
    aud = bytearray(p00)
    aud[1:13] = b'AUDITION    '
    dev.dump(0, 0x7F, bytes(aud))
    time.sleep(0.2)
    good &= check(dev.request(0, 0x7F).get((0, 0x7F)) == bytes(aud), 'edit buffer replaced')
    dev.dump(0, 0x7F, bytes(edit))                   # put the previous one back
    time.sleep(0.2)

    print('Refusals')
    bad = bytearray(p00)
    bad[22:24] = (5000).to_bytes(2, 'little')        # 500 BPM: out of range
    dev.dump(0, 15, bytes(bad))
    dev.dump(0, 0, bytes(p00))                       # P00 is read-only
    time.sleep(0.6)
    p15 = dev.request(0, 15).get((0, 15))
    good &= check(p15 is not None and p15[22:24] != (5000).to_bytes(2, 'little'), 'out-of-range preset refused')
    good &= check(dev.request(0, 0).get((0, 0)) == p00, 'P00 unchanged')

    print('Everything')
    t = time.time()
    everything = dev.request(5, expect=OBJECTS, timeout=15)
    good &= check(len(everything) == OBJECTS, f'{OBJECTS} objects (16 presets, 3 libraries) in {time.time() - t:.1f} s')
    good &= check(everything.get((5, 16)) == bytes(body) and everything.get((5, 0x20)) == bytes(pats) and
                  everything.get((5, 0x22)) == bytes(seqs), 'contents match the dumps above')
    json.dump({'p16': bytes(body).hex(), 'patterns': bytes(pats).hex(), 'rhythms': bytes(rhys).hex(),
               'seqs': bytes(seqs).hex()}, open(STATE, 'w'))
    return good


# Phase 5: a modulated preset in the edit buffer (mirrors the host test's
# p00_mod_16bars): offsets from design Appendix H.1/H.2.
ALL = 0x7F
MOD_SLOTS = [  # source, destination, amount, track, CC
    (0, 7, 40, 0, 0),     # LFO1 > T01 position
    (5, 11, 30, ALL, 0),  # SWELL > velocity, every track
    (2, 13, 10, 4, 0),    # LFO3 > T05 pattern
    (1, 12, 100, 5, 0),   # LFO2 > T06 play (gate)
    (1, 12, 100, 1, 0),   # LFO2 > T02 play (gate on a DRONE)
    (0, 25, 100, 6, 74),  # LFO1 > CC 74 on T07's channel
    (4, 4, 50, 0, 0),     # DRIFT > noise X
    (6, 2, 50, 0, 0),     # STEPS > degree
    (3, 18, 30, ALL, 0),  # LFO4 > gate, every track
    (0, 21, 50, 8, 0),    # LFO1 > T09 offset
    (2, 17, 30, 9, 0),    # LFO3 > T10 clock divide
    (1, 9, 100, 0, 0),    # LFO2 > T01 spread
    (2, 8, 30, 0, 0),     # LFO3 > T01 range
    (7, 24, 60, 3, 0),    # RISE > T04 cadence
    (2, 10, 50, 0, 0),    # LFO3 > T01 strum
    (1, 20, 80, 11, 0),   # LFO2 > T12 probability
]


def modulated(p00):
    b = bytearray(p00)
    b[1:13] = b'MOD TEST    '
    b[24] = 66                                       # swing 66 %, 1/16
    for i in range(16):
        b[48 + 64 * i + 1] |= 1                      # every track plays
    t = lambda i, k: 48 + 64 * i + k
    b[t(3, 0)] = 1                                   # T04 DRONE, cadence 1-4, straight
    b[t(3, 24 + 3)] = 5
    b[t(3, 1)] &= ~4
    b[t(0, 6)], b[t(2, 6)], b[t(10, 6)] = 30, 50, 40  # humanize
    b[t(2, 32 + 10)] = 1                             # T03 accent HUMAN
    b[t(12, 32 + 13)] = 60                           # T13 probability 60
    b[t(13, 32 + 12)] = 3                            # T14 offset 3/16
    b[t(14, 32 + 10)] = 3                            # T15 accent DOWN
    b[t(15, 32 + 10)], b[t(15, 32 + 11)] = 10, 40    # T16 accent PAIRS, velocity low 40
    b[1200 + 3 * 8 + 2:1200 + 3 * 8 + 4] = (20).to_bytes(2, 'little')  # LFO 4: 2.0 s
    for i, (src, dst, amt, trk, cc) in enumerate(MOD_SLOTS):
        b[1072 + 8 * i:1072 + 8 * i + 8] = bytes([src, dst, amt, trk, 1, cc, 0, 0])
    return bytes(b)


def mod_test(dev, seconds):
    good = True
    p00 = dev.request(0, 0).get((0, 0))
    edit = dev.request(0, 0x7F).get((0, 0x7F))
    if not (p00 and edit):
        return check(False, 'P00 and the edit buffer')
    body = modulated(p00)
    dev.dump(0, 0x7F, body)
    time.sleep(0.3)
    good &= check(dev.request(0, 0x7F).get((0, 0x7F)) == body, 'modulated preset accepted; edit buffer reads back')
    events = []
    dev.inp.set_callback(lambda e, d: events.append((time.perf_counter(), e[0])) if e[0] else None)
    dev.send([0xF0, 0x7D, 0x44, 0x44, 0x02, 0xF7])        # reset the timing statistics
    dev.send([0xF0, 0x7D, 0x44, 0x44, 0x05, 0x01, 0xF7])  # START
    time.sleep(seconds)
    dev.send([0xF0, 0x7D, 0x44, 0x44, 0x05, 0x00, 0xF7])  # STOP
    time.sleep(0.5)
    dev.inp.set_callback(lambda e, d: dev.got.append(e[0]) if e[0] and e[0][0] == 0xF0 else None)
    on, off, cc, vel, sounding = {}, {}, [], {}, {}
    times = {}
    for when, m in events:
        s, ch = m[0] & 0xF0, m[0] & 15
        if s == 0x90 and m[2]:
            times.setdefault(ch, []).append(when)
        if s == 0x90 and m[2]:
            on[ch] = on.get(ch, 0) + 1
            vel.setdefault(ch, set()).add(m[2])
            sounding[(ch, m[1])] = sounding.get((ch, m[1]), 0) + 1
        elif s == 0x80 or s == 0x90:
            off[ch] = off.get(ch, 0) + 1
            if sounding.get((ch, m[1])):
                sounding[(ch, m[1])] -= 1
        elif s == 0xB0:
            cc.append((ch, m[1], m[2]))
    left = sum(sounding.values())
    total = sum(on.values())
    good &= check(total > 500, f'{total} note-ons on {len(on)} channels in {seconds:.0f} s')
    good &= check(left == 0, f'every note ended after STOP ({left} left sounding)')
    good &= check(all(on.get(c, 0) == off.get(c, 0) for c in range(16)),
                  'note-ons and note-offs balance on every channel')
    sweep = [v for ch, n, v in cc if ch == 6 and n == 74]
    good &= check(len(sweep) > 20 and min(sweep, default=127) < 20 and max(sweep, default=0) > 107,
                  f'CC 74 on channel 7 sweeps: {len(sweep)} values, {min(sweep, default=0)}..{max(sweep, default=0)}')
    good &= check(len(vel.get(14, ())) >= 3, f'T15 accent DOWN under SWELL: {len(vel.get(14, ()))} velocities')
    good &= check(len(vel.get(15, ())) >= 3, f'T16 accent PAIRS: {len(vel.get(15, ()))} velocities')
    # Swing 66 % on 1/16: T05 (1/16) lands at 0 or 165 ms of each 250 ms
    # pair, measured from T04, a straight drone on the eighths.
    ref = times.get(3, [None])[0]
    if ref is not None and times.get(4):
        ph = [((t - ref) * 1000) % 250 for t in times[4]]
        near = lambda x, c: min(abs(x - c), 250 - abs(x - c)) < 15
        swung = sum(near(x, 0) or near(x, 165) for x in ph)
        straight = sum(near(x, 125) for x in ph)
        good &= check(swung > 0.9 * len(ph) and straight == 0,
                      f'swing: {swung} of {len(ph)} T05 notes at 0 or 165 ms of the pair, {straight} at 125 ms')
    print('        note-ons per channel: ' + ' '.join(f'{c + 1}:{on.get(c, 0)}' for c in range(16)))
    stats = dev.timing()
    if stats:
        good &= check(stats['p95_us'] < 1000 and stats['max_us'] < 2000,
                      f"timing: p95 {stats['p95_us']} us, max {stats['max_us']} us, {stats['count']} events, "
                      f"{stats['dropped']} dropped")
    dev.dump(0, 0x7F, edit)                          # put the previous edit buffer back
    time.sleep(0.3)
    return good


# Phase 6: a song through a PAD (track 1, strum, quantize and retrigger OFF,
# so every chord lands on its own tick and only changes send notes).
# Sequence 8: A = I (1 bar), IV, V (half a bar each); B = ii with key D
# (1 bar). Song A x1, B x1: 3 bars, then A again, now in D (its key is KEEP).
KEEP = 0x7F


def song_library(seqs):
    b = bytearray(seqs)
    e = 1 + 7 * 208
    b[e:e + 208] = bytes(208)
    b[e:e + 8] = b'SONGTEST'
    for k in range(32):
        b[e + 8 + 5 * k:e + 13 + 5 * k] = bytes([0, KEEP, KEEP, 0, 0])
    steps = {0: (8, KEEP, KEEP, 0, 0), 1: (4, KEEP, KEEP, 3, 0), 2: (4, KEEP, KEEP, 4, 0), 8: (8, 2, KEEP, 1, 0)}
    for k, v in steps.items():
        b[e + 8 + 5 * k:e + 13 + 5 * k] = bytes(v)
    b[e + 168] = 2                                   # song length
    for k in range(16):
        b[e + 169 + 2 * k:e + 171 + 2 * k] = bytes([0, 1])
    b[e + 171] = 1                                   # slot 2: section B
    return bytes(b)


def song_test(dev):
    good = True
    p00 = dev.request(0, 0).get((0, 0))
    edit = dev.request(0, 0x7F).get((0, 0x7F))
    seqs = dev.request(4).get((4, 0))
    if not (p00 and edit and seqs):
        return check(False, 'P00, the edit buffer and the chord sequences')
    dev.dump(4, 0, song_library(seqs))
    body = bytearray(p00)
    body[1:13] = b'SONG TEST   '
    body[46] = 8                                     # the preset plays sequence 8
    for i in range(16):
        body[48 + 64 * i + 1] &= ~1                  # every track paused...
    body[48 + 1] |= 1                                # ...but track 1 (PAD)
    body[48 + 19] = body[48 + 20] = body[48 + 21] = 0  # strum, quantize, retrigger OFF
    body[48 + 17] = 3                                # range 3: one note per chord tone
    dev.dump(0, 0x7F, bytes(body))
    time.sleep(1.0)
    good &= check(dev.request(4).get((4, 0)) == song_library(seqs), 'song library accepted')
    events = []
    dev.inp.set_callback(lambda e, d: events.append((time.perf_counter(), e[0])) if e[0] else None)
    dev.send([0xF0, 0x7D, 0x44, 0x44, 0x02, 0xF7])        # reset the timing statistics
    dev.send([0xF0, 0x7D, 0x44, 0x44, 0x08, 0xF7])        # ARM (stopped: starts with PLAY)
    dev.send([0xF0, 0x7D, 0x44, 0x44, 0x05, 0x01, 0xF7])  # START
    time.sleep(13.0)                                      # into the third lap's I (12-14 s)
    dev.send([0xF0, 0x7D, 0x44, 0x44, 0x08, 0xF7])        # disarm: ends with the step, at 14 s
    time.sleep(3.0)
    dev.send([0xF0, 0x7D, 0x44, 0x44, 0x05, 0x00, 0xF7])  # STOP
    time.sleep(0.5)
    dev.inp.set_callback(lambda e, d: dev.got.append(e[0]) if e[0] and e[0][0] == 0xF0 else None)
    ons = [(t, m[1]) for t, m in events if (m[0] & 0xF0) == 0x90 and (m[0] & 15) == 0 and m[2]]
    if not ons:
        return check(False, 'track 1 played')
    t0 = ons[0][0]
    # (start s, end s, chord pitch classes) at 120 BPM: a bar is 2 s.
    triad = lambda root: {root % 12, (root + 4) % 12, (root + 7) % 12}
    minor = lambda root: {root % 12, (root + 3) % 12, (root + 7) % 12}
    plan = [(0, 2, triad(0), 'C'), (2, 3, triad(5), 'F'), (3, 4, triad(7), 'G'), (4, 6, minor(4), 'Em: ii in D'),
            (6, 8, triad(2), 'D (KEEP)'), (8, 9, triad(7), 'G'), (9, 10, triad(9), 'A'), (10, 12, minor(4), 'Em'),
            (12, 14, triad(2), 'D')]
    for a, b, pcs, name in plan:
        inside = [n for t, n in ons if a + 0.06 <= t - t0 < b - 0.06]
        joined = {n % 12 for t, n in ons if abs(t - t0 - a) < 0.06}
        good &= check(not inside and joined and joined <= pcs,
                      f'{a:4.1f} s {name:13} new notes {sorted(joined)} within {sorted(pcs)}')
    late = [(round(t - t0, 2), n) for t, n in ons if t - t0 > 14.06]
    good &= check(not late, f'disarmed at 13 s: the song ends with the step at 14 s, the chord stays '
                            f'({len(late)} later note-ons)')
    stats = dev.timing()
    if stats:
        good &= check(stats['p95_us'] < 1000 and stats['max_us'] < 2000,
                      f"timing: p95 {stats['p95_us']} us, max {stats['max_us']} us, {stats['dropped']} dropped")
    dev.dump(0, 0x7F, edit)                          # put the edit buffer and library back
    dev.dump(4, 0, seqs)
    time.sleep(1.0)
    good &= check(dev.request(4).get((4, 0)) == seqs, 'chord sequence library put back')
    return good


# Phase 7: the computer plays a DAW. It sends the control channel's notes
# and CCs, a transpose channel, and MIDI clock over USB, and checks what the
# Doodler does. Everything happens in the edit buffer, put back afterwards.
DIAG = [0xF0, 0x7D, 0x44, 0x44]
DIAG_KEYS = ['mode', 'bpm10', 'running', 'stress', 'count', 'mean_us', 'p50_us', 'p95_us', 'p99_us', 'max_us',
             'over_5ms', 'elapsed_ms', 'iterations', 'isr', 't4_khz', 'dropped', 'send_mean_us', 'send_max_us',
             'gen_mean_us', 'gen_max_us', 'burst_max', 'write_ms', 'tick', 'playing']


def diag(dev):
    dev.got.clear()
    dev.send(DIAG + [0x01, 0xF7])
    end = time.time() + 2
    while time.time() < end:
        for m in list(dev.got):
            if m[1:5] == [0x7D, 0x44, 0x44, 0x01]:
                v = m[5:-1]
                n = [sum(b << (7 * i) for i, b in enumerate(v[k:k + 5])) for k in range(0, len(v), 5)]
                d = dict(zip(DIAG_KEYS, n))
                d['clicks'] = d.get('playing', 0) >> 16
                d['playing'] = d.get('playing', 0) & 0xFFFF
                return d
        time.sleep(0.01)
    return {}


def cc_value(i, n):
    return (i * 128 + 64) // n


def clock_body(p00, source=2, follow=0):
    """P00 with only track 7 (MOTIF, rhythm BUSY: every 1/16) playing, on clock `source`."""
    b = bytearray(p00)
    b[1:13] = b'MIDI TEST   '
    b[26], b[27], b[28], b[29] = source, follow, 0, 0     # clock source, ticks w/o START, clock out, start out
    b[32], b[33], b[37] = 15, 0xFF, 0                      # control ch 16, no transpose, no harmony out
    for i in range(16):
        b[48 + 64 * i + 1] &= ~1
    b[48 + 64 * 6 + 1] |= 1                                # track 7
    return bytes(b)


class Clock:
    """Sends F8 at a tempo with a busy wait, keeping each send's time."""
    def __init__(self, dev):
        self.dev, self.sent = dev, []

    def run(self, bpm, seconds, first=None):
        period = 60.0 / bpm / 24
        t = first or time.perf_counter()
        end = t + seconds
        while t < end:
            while time.perf_counter() < t:
                pass
            self.sent.append(time.perf_counter())
            self.dev.out.send_message([0xF8])
            t += period
        return t


def input_wait(dev):
    """Diagnostic 0A: wake-up fix found, messages, mean and max us from arrival to handling, over 2 ms,
    mean and max control iteration us, per mille of the time the control task is busy."""
    dev.got.clear()
    dev.send(DIAG + [0x0A, 0xF7])
    end = time.time() + 2
    while time.time() < end:
        for m in list(dev.got):
            if m[1:5] == [0x7D, 0x44, 0x44, 0x0A]:
                v = m[5:-1]
                return [sum(b << (7 * i) for i, b in enumerate(v[k:k + 5])) for k in range(0, len(v), 5)]
        time.sleep(0.01)
    return []


def midi_test(dev):
    good = True
    switch = sys.getswitchinterval()
    sys.setswitchinterval(0.0001)  # the clock below busy-waits: let the MIDI-in thread take its timestamps
    p00 = dev.request(0, 0).get((0, 0))
    edit = dev.request(0, 0x7F).get((0, 0x7F))
    if not (p00 and edit):
        return check(False, 'P00 and the edit buffer')
    events = []
    dev.inp.set_callback(lambda e, d: (events.append((time.perf_counter(), e[0])) if e[0][0] != 0xF0
                                       else dev.got.append(e[0])) if e[0] else None)
    ccs = lambda: [m for t, m in events if m[0] == 0xBF]
    try:
        print('Control channel (16) and Harmony out')
        b = bytearray(clock_body(p00, source=0))
        b[37] = 1                                          # harmony out on
        b[14:20] = bytes([0, 0, 0, 0, 0, 4])               # C major, I, triad, BAR quantize
        b[33] = 0                                          # transpose channel 1
        dev.dump(0, 0x7F, bytes(b))
        time.sleep(0.5)
        good &= check(sorted((m[1], m[2]) for m in ccs()) == [(20, 5), (21, 4), (22, 9), (23, 8)],
                      f'harmony out on load: key, mode, type, degree {sorted((m[1], m[2]) for m in ccs())}')
        events.clear()
        dev.send([0xBF, 22, cc_value(4, 7)])               # CC 22: degree V (stopped: lands at once)
        time.sleep(0.2)
        good &= check([m[1:] for m in ccs()] == [[22, cc_value(4, 7)]], f'CC 22 = V, answered {ccs()}')
        events.clear()
        dev.send([0x9F, 64, 100]); dev.send([0x8F, 64, 0])  # E: iii
        time.sleep(0.2)
        good &= check([m[1:] for m in ccs()] == [[22, cc_value(2, 7)]], 'note E (WHT+BLK) = degree iii')
        # Stopped, there are no quantize points: an armed type, key or mode lands at once, and
        # Harmony out sends it with the degree playing.
        events.clear()
        dev.send([0x9F, 63, 100]); dev.send([0x8F, 63, 0])  # D#: 7TH
        dev.send([0x9F, 60, 100]); dev.send([0x8F, 60, 0])  # C: I
        time.sleep(0.2)
        good &= check([m[1:] for m in ccs()] == [[23, cc_value(1, 8)], [22, cc_value(2, 7)], [22, 9]],
                      f'D# then C = I7 {[m[1:] for m in ccs()]}')
        events.clear()
        dev.send([0xBF, 20, cc_value(5, 12)])               # key F
        dev.send([0xBF, 21, cc_value(5, 16)])               # mode MINOR
        dev.send([0xBF, 22, cc_value(0, 7)])                # degree I (unchanged: nothing to send)
        time.sleep(0.2)
        good &= check([m[1:] for m in ccs()] == [[20, cc_value(5, 12)], [22, 9], [21, cc_value(5, 16)], [22, 9]],
                      f'CC 20, 21, 22 = F minor {[m[1:] for m in ccs()]}')
        print('Transpose channel (1): C major into F minor')
        events.clear()
        for n in (60, 62, 64, 61):
            dev.send([0x90, n, 90])
        for n in (60, 62, 64, 61):
            dev.send([0x80, n, 0])
        time.sleep(0.2)
        notes = [(m[0], m[1]) for t, m in events if m[0] & 0xF0 in (0x80, 0x90)]
        want = [(0x90, 65), (0x90, 67), (0x90, 68), (0x90, 66), (0x80, 65), (0x80, 67), (0x80, 68), (0x80, 66)]
        good &= check(notes == want, f'C D E C# -> F G Ab F#, then their note-offs: {notes}')
        print('Tempo, transport and track CCs')
        dev.send([0xBF, 14, 1000 >> 7]); dev.send([0xBF, 46, 1000 & 127])
        time.sleep(0.1)
        good &= check(diag(dev).get('bpm10') == 1000, 'CC 14/46: 100.0 BPM')
        dev.send([0xBF, 102, 127])                          # track 1 plays
        dev.send([0xBF, 108, 0])                            # track 7 pauses
        time.sleep(0.1)
        good &= check(diag(dev).get('playing') == 1, 'CC 102 plays track 1, CC 108 pauses track 7')
        dev.send([0xBF, 118, 127])
        time.sleep(0.1)
        good &= check(diag(dev).get('playing') == 0xFFFF, 'CC 118: every track plays')
        dev.send([0xBF, 28, 127])
        time.sleep(0.3)
        d = diag(dev)
        good &= check(d.get('running') == 1, 'CC 28 = 127 starts')
        dev.send([0xBF, 28, 0])
        time.sleep(0.2)
        good &= check(diag(dev).get('running') == 0, 'CC 28 = 0 stops')
        dev.send([0xC0 | 15, 0])                            # Program Change 0: P00
        time.sleep(0.5)
        e = dev.request(0, 0x7F).get((0, 0x7F))
        good &= check(e is not None and e[1:13] == p00[1:13], 'Program Change 0 loads P00')

        print('External clock (USB), 120 BPM, track 7 on every 1/16')
        dev.dump(0, 0x7F, clock_body(p00))
        time.sleep(0.5)
        clock = Clock(dev)
        events.clear()
        clock.run(120, 1.0)
        good &= check(not [1 for t, m in events if m[0] & 0xF0 == 0x90], 'WAIT FOR START: ticks alone play nothing')
        dev.send(DIAG + [0x02, 0xF7], gap=0)               # reset the timing and input statistics
        dev.send(DIAG + [0x09, 0x01, 0xF7], gap=0)         # metronome on (not saved)
        events.clear()
        clock.sent.clear()
        dev.out.send_message([0xFA])
        t = clock.run(120, 4.0, time.perf_counter() + 0.005)
        d = diag(dev)
        good &= check(d.get('running') == 1 and abs(d.get('bpm10', 0) - 1200) <= 2,
                      f"running, measured {d.get('bpm10', 0) / 10:.1f} BPM")
        ons = [t for t, m in events if m[0] & 0xF0 == 0x90 and m[2]]
        sent = clock.sent
        lat = []
        off_grid = 0
        for when in ons:
            j = max(i for i, s in enumerate(sent) if s <= when + 0.0005) if sent[0] <= when + 0.0005 else 0
            if j % 6:
                off_grid += 1
            lat.append((when - sent[j]) * 1000)
        lat.sort()
        good &= check(len(ons) >= 30 and not off_grid,
                      f'{len(ons)} note-ons, every one on a 1/16 ({off_grid} off the grid)')
        if lat:
            p95 = lat[int(len(lat) * 0.95) - 1]
            good &= check(p95 < 4.0, f'F8 sent to note-on back, round trip: min {lat[0]:.2f} ms, '
                                     f'p95 {p95:.2f} ms, max {lat[-1]:.2f} ms')
        good &= check(d.get('p95_us', 9999) < 1000 and d.get('max_us', 9999) < 2000,
                      f"device lateness: p95 {d.get('p95_us')} us, max {d.get('max_us')} us, "
                      f"{d.get('dropped')} dropped")
        w = input_wait(dev)
        if w:
            good &= check(w[0] == 1 and w[2] < 200 and w[3] < 2000,
                          f'input handled {w[2]} us (mean), {w[3]} us (max) after arriving, {w[1]} messages; '
                          f'control task busy {w[7] / 10:.1f} %, iterations {w[5]} us (mean), {w[6]} us (max)')
        beats = len(sent) // 24
        good &= check(abs(d.get('clicks', 0) - beats) <= 1, f"metronome: {d.get('clicks')} clicks in {beats} beats")
        print('Tempo change to 90 BPM')
        events.clear()
        t = clock.run(90, 4.0, t)
        ons = [t2 for t2, m in events if m[0] & 0xF0 == 0x90 and m[2]]
        d = diag(dev)
        good &= check(abs(d.get('bpm10', 0) - 900) <= 2 and 22 <= len(ons) <= 26,
                      f"measured {d.get('bpm10', 0) / 10:.1f} BPM, {len(ons)} note-ons in 4 s (24 expected)")
        print('STOP, CONTINUE, a second STOP, PLAY')
        dev.out.send_message([0xFC])
        time.sleep(0.05)
        events.clear()
        tick = diag(dev).get('tick')
        clock.run(90, 0.5)
        d = diag(dev)
        good &= check(d.get('running') == 0 and d.get('tick') == tick and
                      not [1 for t2, m in events if m[0] & 0xF0 == 0x90 and m[2]],
                      f'STOP: stopped at tick {tick}, and ticks alone don\'t move it')
        dev.out.send_message([0xFB])
        clock.run(90, 1.0)
        d = diag(dev)
        good &= check(d.get('running') == 1 and 0 < d.get('tick', 0) - tick <= 4 * 40,
                      f"CONTINUE from tick {tick}: now {d.get('tick')}")
        dev.out.send_message([0xFC])
        time.sleep(0.05)
        good &= check(diag(dev).get('playing') == 0x40, 'one STOP: track 7 still armed')
        dev.out.send_message([0xFC])
        time.sleep(0.05)
        good &= check(diag(dev).get('playing') == 0, 'a second STOP disarms every track')
        dev.send(DIAG + [0x05, 0x01, 0xF7])                # PLAY
        time.sleep(0.05)
        good &= check(diag(dev).get('playing') == 0x40, 'PLAY arms track 7 again')
        print('Song Position Pointer: bar 3 (32 sixteenths), CONTINUE')
        dev.out.send_message([0xF2, 32, 0])
        dev.out.send_message([0xFB])
        clock.sent.clear()
        clock.run(120, 1.0)
        d = diag(dev)
        expect = 32 * 24 + 4 * len(clock.sent)
        good &= check(abs(d.get('tick', 0) - expect) <= 4, f"tick {d.get('tick')} (expected {expect})")
        dev.out.send_message([0xFC])
        print('FOLLOW TICKS')
        dev.dump(0, 0x7F, clock_body(p00, follow=1))
        time.sleep(0.5)
        dev.out.send_message([0xF2, 0, 0])                 # back to the top (tracks wait for a bar line)
        events.clear()
        clock.run(120, 1.5)
        running = diag(dev).get('running')
        ons = [1 for t2, m in events if m[0] & 0xF0 == 0x90 and m[2]]
        time.sleep(0.8)
        good &= check(running == 1 and len(ons) > 6 and diag(dev).get('running') == 0,
                      f'ticks alone play ({len(ons)} note-ons), and it stops 0.5 s after they stop')
    finally:
        sys.setswitchinterval(switch)
        dev.send(DIAG + [0x09, 0x00, 0xF7])
        dev.out.send_message([0xFC])
        dev.inp.set_callback(lambda e, d: dev.got.append(e[0]) if e[0] and e[0][0] == 0xF0 else None)
        dev.dump(0, 0x7F, edit)                          # put the edit buffer back
        time.sleep(0.5)
    good &= check(dev.request(0, 0x7F).get((0, 0x7F)) == edit, 'edit buffer put back')
    return good


def verify(dev):
    try:
        s = json.load(open(STATE))
    except OSError:
        sys.exit('run --test first')
    good = check(dev.request(0, 16).get((0, 16)) == bytes.fromhex(s['p16']), 'P16 survived the reboot')
    good &= check(dev.request(2).get((2, 0)) == bytes.fromhex(s['patterns']), 'pattern library survived')
    good &= check(dev.request(3).get((3, 0)) == bytes.fromhex(s['rhythms']), 'rhythm library survived')
    if 'seqs' in s:
        good &= check(dev.request(4).get((4, 0)) == bytes.fromhex(s['seqs']), 'chord sequence library survived')
    return good


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--device', type=int, default=0, help='Device ID (SysEx page), default 0')
    g = ap.add_mutually_exclusive_group(required=True)
    g.add_argument('--backup', metavar='FILE')
    g.add_argument('--restore', metavar='FILE')
    g.add_argument('--test', action='store_true')
    g.add_argument('--verify', action='store_true')
    g.add_argument('--mod-test', type=float, nargs='?', const=30.0, metavar='SECONDS')
    g.add_argument('--song-test', action='store_true')
    g.add_argument('--midi-test', action='store_true')
    a = ap.parse_args()
    dev = Device(a.device)
    if a.backup:
        objects = dev.request(5, expect=OBJECTS, timeout=20)
        if len(objects) < OBJECTS:
            sys.exit(f'only {len(objects)} of {OBJECTS} objects arrived')
        with open(a.backup, 'wb') as f:
            for (cmd, obj), body in sorted(objects.items(), key=lambda kv: kv[0][1]):
                for m in packets(a.device, cmd, obj, body):
                    f.write(bytes(m))
        print(f'saved {len(objects)} objects to {a.backup}')
    elif a.restore:
        data = open(a.restore, 'rb').read()
        msgs, start = [], None
        for i, b in enumerate(data):
            if b == 0xF0:
                start = i
            elif b == 0xF7 and start is not None:
                msgs.append(list(data[start:i + 1]))
                start = None
        for m in msgs:
            m[2] = a.device
            dev.send(m)
        print(f'sent {len(msgs)} packets; the FM-1 writes them to Flash once stopped')
    elif a.test:
        sys.exit(0 if test(dev) else 1)
    elif a.mod_test:
        sys.exit(0 if mod_test(dev, a.mod_test) else 1)
    elif a.song_test:
        sys.exit(0 if song_test(dev) else 1)
    elif a.midi_test:
        sys.exit(0 if midi_test(dev) else 1)
    else:
        sys.exit(0 if verify(dev) else 1)


if __name__ == '__main__':
    main()
