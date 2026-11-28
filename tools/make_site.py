#!/usr/bin/env python3
"""Refresh the generated parts of the help site in html/.

    python tools/make_site.py              screens, firmware and the cheat sheet PDF
    python tools/make_site.py --screens    only the screen pictures (needs the FM-1 on USB)
    python tools/make_site.py --firmware   only the firmware package and its manifest
    python tools/make_site.py --pdf        only html/cheatsheet.pdf (needs Edge or Chrome)

Screens: the pictures are read from the FM-1 itself. A demo preset is put in
the edit buffer and played; each page is opened with diagnostic 0B and its
15 rows are read with 0C (cells, colours, row lines, bars and 4x text, see
screen.c's ui_capture_row). They are drawn here exactly as screen.c draws
them, with the font tables read from src/app/screen.c, and saved as 480 x 480
PNGs in html/img/screens/. The edit buffer is put back afterwards; nothing
is written to Flash.

Firmware: copies src/build/dx7/generated/FM1_OFFICIAL_OPEN.fwsc to
html/firmware/Doodler.fwsc and writes html/firmware/manifest.json, which
html/flash.html loads, and the README's firmware section (between the
<!-- firmware --> markers). Run src/build.bat first.

Cheat sheet: prints html/cheatsheet.html to html/cheatsheet.pdf with a
headless Edge or Chrome (Letter, landscape, no header or footer).

Standard library only, plus python-rtmidi for --screens.
"""
import argparse
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import time
import zlib
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
README = ROOT / 'README.md'
SITE = ROOT / 'html'
BUILD = ROOT / 'src/build/dx7'
SCREEN_C = ROOT / 'src/app/screen.c'
SITE_URL = 'https://midihax.github.io/fm1-doodler/html/'  # GitHub Pages

# ---- The firmware's font, read from screen.c --------------------------------


def c_table(source, name):
    m = re.search(r'static const uint8_t ' + re.escape(name) + r'\[[^\]]*\]\[\d+\]\s*=\s*\{(.*?)\};', source, re.S)
    if not m:
        sys.exit(f'{name} not found in screen.c')
    body = re.sub(r'/\*.*?\*/', '', m.group(1), flags=re.S)
    rows = re.findall(r'\{([^{}]*)\}', body)
    return [[int(v, 0) for v in r.replace(' ', '').split(',') if v] for r in rows]


class Font:
    def __init__(self):
        src = SCREEN_C.read_text(encoding='utf-8')
        self.digits_upper = c_table(src, 'font')
        self.punct = {r[0]: r[1:] for r in c_table(src, 'punctuation')}
        self.lower = c_table(src, 'lowercase')
        self.symbols = c_table(src, 'symbols')
        assert len(self.digits_upper) == 36 and len(self.lower) == 26 and len(self.symbols) == 4

    def glyph(self, code):
        """screen.c's glyph(): five columns, bit 0 at the top."""
        c = chr(code)
        if '0' <= c <= '9':
            return self.digits_upper[code - 48]
        if 'a' <= c <= 'z':
            return self.lower[code - 97]
        if 1 <= code <= 4:
            return self.symbols[code - 1]
        if 5 <= code <= 11:  # UI_BAR(1..7): filled from the bottom row up
            level = code - 4
            return [((1 << level) - 1) << (7 - level)] * 5
        if 'A' <= c <= 'Z':
            return self.digits_upper[10 + code - 65]
        return self.punct.get(code, [0] * 5)


def rgb(v):
    r, g, b = (v >> 11) & 31, (v >> 5) & 63, v & 31
    return ((r * 527 + 23) >> 6, (g * 259 + 33) >> 6, (b * 527 + 23) >> 6)


# ---- Drawing: screen.c's render_row and render_big ---------------------------
W = H = 240
CELL_W, CELL_H, SCALE, GLYPH_TOP = 12, 16, 2, 1
BAR_TOP, BAR_BOTTOM = 5, 10
BIG_CHARS, BIG_SCALE, BIG_CELL_W, BIG_GLYPH_TOP = 10, 4, 24, 2
ZOOM = 2


def draw(rows, font):
    px = [(0, 0, 0)] * (W * H)
    for r in range(15):
        row = rows[r]
        y0 = r * CELL_H
        top = r if row['big'] else (r - 1 if r and rows[r - 1]['big'] else None)
        if top is not None:
            half = r - top
            fg, bg = rgb(rows[top]['big_ink']), rgb(rows[top]['row_paper'])
            for column in range(BIG_CHARS):
                shape = font.glyph(rows[top]['big_text'][column])
                for y in range(CELL_H):
                    yy = half * CELL_H + y
                    bit = (yy - BIG_GLYPH_TOP) // BIG_SCALE if yy >= BIG_GLYPH_TOP else 7
                    for x in range(BIG_CELL_W):
                        col = x // BIG_SCALE
                        on = bit < 7 and col < 5 and shape[col] & (1 << bit)
                        px[(y0 + y) * W + column * BIG_CELL_W + x] = fg if on else bg
            continue
        for column in range(20):
            shape = font.glyph(row['cells'][column])
            fg, bg = rgb(row['ink'][column]), rgb(row['paper'][column])
            for y in range(CELL_H):
                base = (y0 + y) * W + column * CELL_W
                if y == CELL_H - 1 and row['line']:
                    for x in range(CELL_W):
                        px[base + x] = rgb(row['row_line'])
                    continue
                if BAR_TOP <= y <= BAR_BOTTOM and row['bar']:
                    for x in range(CELL_W):
                        px[base + x] = rgb(row['bar_color'] if column * CELL_W + x < row['bar_width']
                                           else row['bar_track'])
                    continue
                bit = (y - GLYPH_TOP) // SCALE if y >= GLYPH_TOP else 7
                for x in range(CELL_W):
                    col = x // SCALE
                    px[base + x] = fg if bit < 7 and col < 5 and shape[col] & (1 << bit) else bg
    return px


def png(px):
    raw = b''.join(b'\0' + b''.join(bytes(px[y * W + x]) * ZOOM for x in range(W))
                   for y in range(H) for _ in range(ZOOM))

    def chunk(kind, data):
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', W * ZOOM, H * ZOOM, 8, 2, 0, 0, 0))
            + chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))


# ---- Capture from the FM-1 ---------------------------------------------------
DIAG = [0xF0, 0x7D, 0x44, 0x44]
PAGES = ['perform', 'track', 'track-output', 'pattern-editor', 'rhythm-editor', 'noise', 'lfos', 'mod-matrix',
         'presets', 'libraries', 'sysex', 'harmony', 'clock', 'metronome', 'chord-sequencer', 'song', 'midi-in']
# (picture, page, selected track 1-16)
SHOTS = [('perform', 'perform', 1), ('track', 'track', 3), ('track-output', 'track-output', 3),
         ('track-pad', 'track', 1), ('pattern-editor', 'pattern-editor', 3), ('rhythm-editor', 'rhythm-editor', 3),
         ('noise', 'noise', 11), ('lfos', 'lfos', 1), ('mod-matrix', 'mod-matrix', 1), ('harmony', 'harmony', 1),
         ('chord-sequencer', 'chord-sequencer', 1), ('song', 'song', 1), ('clock', 'clock', 1),
         ('metronome', 'metronome', 1), ('midi-in', 'midi-in', 1), ('presets', 'presets', 1),
         ('libraries', 'libraries', 1), ('sysex', 'sysex', 1)]


def demo_body(p00):
    """P00 in D Dorian with seven tracks playing and four mod slots on."""
    b = bytearray(p00)
    b[1:13] = b'DEMO        '
    b[14:18] = bytes([2, 1, 0, 1])                   # D, DORIAN, I, 7TH
    for t in (0, 1, 2, 3, 4, 6, 10):                 # PAD, DRONE, motifs, an NZ motif
        b[48 + 64 * t + 1] |= 1
    for s in (0, 2, 4, 10):                          # LFO 1 -> that track's Position
        b[1072 + 8 * s + 4] = 1
    return bytes(b)


def read_row(dev, r):
    dev.got.clear()
    dev.send(DIAG + [0x0C, r, 0xF7], gap=0)
    parts, end = {}, time.time() + 2
    while time.time() < end and len(parts) < 2:
        for m in list(dev.got):
            if m[1:5] == [0x7D, 0x44, 0x44, 0x0C] and m[5] == r:
                parts[m[6]] = m[7:-1]
        time.sleep(0.005)
    if len(parts) < 2:
        sys.exit(f'row {r}: no answer (is the firmware Phase 8 or later?)')
    a, b = parts[0], parts[1]
    v = lambda d, i, n: sum(d[i + k] << (7 * k) for k in range(n))
    row = {'cells': a[:20], 'ink': [v(a, 20 + 3 * c, 3) for c in range(20)],
           'paper': [v(b, 3 * c, 3) for c in range(20)]}
    k = 60
    row['row_paper'], row['row_line'], flags = v(b, k, 3), v(b, k + 3, 3), b[k + 6]
    row['line'], row['bar'], row['big'] = bool(flags & 1), bool(flags & 2), bool(flags & 4)
    row['bar_width'], row['bar_color'], row['bar_track'] = v(b, k + 7, 2), v(b, k + 9, 3), v(b, k + 12, 3)
    row['big_ink'], row['big_text'] = v(b, k + 15, 3), b[k + 18:k + 28]
    return row


def make_screens():
    sys.path.insert(0, str(ROOT / 'tools'))
    import preset_sysex as ps
    font = Font()
    dev = ps.Device(0)
    p00 = dev.request(0, 0).get((0, 0))
    edit = dev.request(0, 0x7F).get((0, 0x7F))
    if not (p00 and edit):
        sys.exit('no answer from the FM-1')
    out = SITE / 'img/screens'
    out.mkdir(parents=True, exist_ok=True)
    try:
        dev.dump(0, 0x7F, demo_body(p00))
        time.sleep(0.5)
        dev.send(DIAG + [0x05, 0x01, 0xF7])          # START
        time.sleep(0.3)
        dev.send(DIAG + [0x08, 0xF7])                # ARM: the song starts at the next bar
        time.sleep(6)
        for name, page, track in SHOTS:
            dev.send(DIAG + [0x0B, PAGES.index(page), track - 1, 0xF7])
            time.sleep(0.6)                          # opened, drawn and refreshed
            rows = [read_row(dev, r) for r in range(15)]
            path = out / f'{name}.png'
            path.write_bytes(png(draw(rows, font)))
            print(f'  {path.relative_to(ROOT)}')
    finally:
        dev.send(DIAG + [0x05, 0x00, 0xF7])          # STOP
        dev.send(DIAG + [0x0B, 0, 0, 0xF7])          # back to Perform, track 1
        dev.dump(0, 0x7F, edit)
        time.sleep(0.5)


# ---- Firmware ------------------------------------------------------------------
def make_firmware():
    package = BUILD / 'generated/FM1_OFFICIAL_OPEN.fwsc'
    identity = BUILD / 'build-identity.json'
    report = BUILD / 'firmware-report.json'
    for f in (package, identity, report):
        if not f.exists():
            sys.exit(f'Missing {f}. Run src/build.bat first.')
    if not json.loads(report.read_text(encoding='utf-8-sig')).get('passed'):
        sys.exit('firmware-report.json says the build failed its checks.')
    ident = json.loads(identity.read_text(encoding='utf-8-sig'))
    version_h = (ROOT / 'src/app/version.h').read_text(encoding='utf-8')
    product = re.search(r'#define FM1_UPDATE_PRODUCT "([^"]+)"', version_h).group(1)
    version = re.search(r'#define DOODLER_VERSION "([^"]+)"', version_h).group(1)
    raw = package.read_bytes()
    out = SITE / 'firmware'
    out.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(package, out / 'Doodler.fwsc')
    manifest = {
        'schema': 1,
        'name': 'Doodler',
        'version': version,
        'file': 'Doodler.fwsc',
        'product': product,
        'release_version': ident['release_version'],
        'build_id': ident['build_id'],
        'family': 7,
        'bytes': len(raw),
        'sha256': hashlib.sha256(raw).hexdigest(),
        'built': datetime.fromtimestamp(package.stat().st_mtime, timezone.utc).strftime('%Y-%m-%d %H:%M UTC'),
    }
    (out / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n', encoding='utf-8')
    print(f'  html/firmware/Doodler.fwsc  {len(raw)} bytes  version {version}  build {ident["build_id"][:16]}')
    update_readme(manifest)


def update_readme(m):
    """Rewrite the README's firmware section from the manifest."""
    text = README.read_text(encoding='utf-8')
    block = (
        '<!-- firmware: written by tools/make_site.py --firmware -->\n'
        f'**Version {m["version"]}** (build `{m["build_id"][:16]}`, {m["built"]})\n'
        '\n'
        f'- [`html/firmware/{m["file"]}`](html/firmware/{m["file"]}): the firmware package, '
        f'{m["bytes"]:,} bytes, for the [flash page]({SITE_URL}flash.html) or your own flasher.\n'
        f'- SHA-256: `{m["sha256"]}`\n'
        f'- Update identity `{m["product"]}`, FM1 Open SDK family {m["family"]}. '
        f'Details in [`manifest.json`](html/firmware/manifest.json).\n'
        '<!-- /firmware -->')
    new, n = re.subn(r'<!-- firmware[^>]*-->.*?<!-- /firmware -->', lambda _: block, text, flags=re.S)
    if n != 1:
        print('  README.md: firmware markers not found, not updated')
        return
    if new != text:
        README.write_text(new, encoding='utf-8')
    print('  README.md firmware section updated')


# ---- Cheat sheet PDF -------------------------------------------------------------
def make_pdf():
    candidates = [os.path.expandvars(p) for p in (
        r'%ProgramFiles(x86)%\Microsoft\Edge\Application\msedge.exe',
        r'%ProgramFiles%\Microsoft\Edge\Application\msedge.exe',
        r'%ProgramFiles%\Google\Chrome\Application\chrome.exe',
        r'%LocalAppData%\Google\Chrome\Application\chrome.exe')] + ['msedge', 'google-chrome', 'chromium']
    browser = next((c for c in candidates if shutil.which(c) or Path(c).exists()), None)
    if not browser:
        sys.exit('Edge or Chrome not found: print html/cheatsheet.html to PDF by hand '
                 '(Letter, landscape, no headers and footers).')
    src, pdf = SITE / 'cheatsheet.html', SITE / 'cheatsheet.pdf'
    subprocess.run([browser, '--headless=new', '--disable-gpu', '--no-pdf-header-footer',
                    f'--print-to-pdf={pdf}', src.as_uri()], check=True, capture_output=True, timeout=120)
    print(f'  {pdf.relative_to(ROOT)}  {pdf.stat().st_size:,} bytes')


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--screens', action='store_true', help='only capture the screen pictures from the FM-1')
    ap.add_argument('--firmware', action='store_true', help='only copy the firmware and write its manifest')
    ap.add_argument('--pdf', action='store_true', help='only print the cheat sheet to PDF')
    args = ap.parse_args()
    every = not (args.screens or args.firmware or args.pdf)
    if every or args.screens:
        print('Screens:')
        make_screens()
    if every or args.firmware:
        print('Firmware:')
        make_firmware()
    if every or args.pdf:
        print('Cheat sheet:')
        make_pdf()
    (SITE / '.nojekyll').touch()
    return 0


if __name__ == '__main__':
    sys.exit(main())
