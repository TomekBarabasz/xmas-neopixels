"""Converts data/font_5x7.png into a tiny binary font that is trivial to read
(also from C++ on the esp32).

File format (little endian, no padding):
    2B  magic 'FN'
    1B  glyph width  (5)
    1B  glyph height (7)
    1B  first char code (32)
    1B  number of glyphs
    then <number of glyphs> * <width> bytes : one byte per glyph COLUMN,
    bit 0 = top row, bit 6 = bottom row

Also builds data/font_bold.bin (same format, 7 columns per glyph) from data/font_bold.txt.

usage: python make_font.py              (rebuild both fonts)
       python make_font.py in.png out.bin
"""
import sys, struct
from pathlib import Path
import pygame

CELL_W, CELL_H = 7, 9       # glyph cell in the png (5x7 glyph + 1px margin around)
GLYPH_W, GLYPH_H = 5, 7
CHARS_PER_ROW = 18
FIRST, COUNT = 32, 95       # ' ' .. '~'

def convert(src, dst):
    img = pygame.image.load(str(src))
    data = bytearray()
    for i in range(COUNT):
        x0 = 1 + CELL_W * (i % CHARS_PER_ROW)
        y0 = 1 + CELL_H * (i // CHARS_PER_ROW)
        for x in range(GLYPH_W):
            col = 0
            for y in range(GLYPH_H):
                if img.get_at((x0 + x, y0 + y))[0] > 128:
                    col |= 1 << y
            data.append(col)
    with open(dst, 'wb') as f:
        f.write(b'FN' + struct.pack('<BBBB', GLYPH_W, GLYPH_H, FIRST, COUNT))
        f.write(data)
    print(f'{dst}: {COUNT} glyphs {GLYPH_W}x{GLYPH_H}, {6 + len(data)} bytes')

BOLD_W = 7
BOLD_FIRST, BOLD_COUNT = 32, 64     # ' ' .. '_'  (upper case only)

def convertBold(txt, thin_bin, dst):
    """bold font : glyphs drawn in a text file, missing ones made from the thin font.
    Glyphs are left aligned in a 7 column cell; the renderer skips empty columns."""
    glyphs = {}
    lines = [l.rstrip('\n') for l in open(txt, encoding='utf-8')]
    i = 0
    while i < len(lines):
        if lines[i].startswith('char '):
            rows = lines[i + 1:i + 1 + GLYPH_H]
            glyphs[lines[i][5]] = [sum(1 << y for y in range(GLYPH_H) if x < len(rows[y]) and rows[y][x] == 'X')
                                   for x in range(BOLD_W)]
            i += GLYPH_H
        i += 1
    thin = open(thin_bin, 'rb').read()
    data = bytearray()
    for code in range(BOLD_FIRST, BOLD_FIRST + BOLD_COUNT):
        g = glyphs.get(chr(code))
        if g is None:
            o = 6 + (code - thin[4]) * GLYPH_W
            t = [c for c in thin[o:o + GLYPH_W]]
            while t and t[0] == 0: t.pop(0)
            g = [a | b for a, b in zip(t + [0], [0] + t)]      # every column twice as wide
            g = (g + [0] * BOLD_W)[:BOLD_W]
        data.extend(g)
    with open(dst, 'wb') as f:
        f.write(b'FN' + struct.pack('<BBBB', BOLD_W, GLYPH_H, BOLD_FIRST, BOLD_COUNT))
        f.write(data)
    print(f'{dst}: {BOLD_COUNT} glyphs {BOLD_W}x{GLYPH_H}, {6 + len(data)} bytes ({len(glyphs)} hand drawn)')

if __name__ == '__main__':
    root = Path(__file__).resolve().parent.parent / 'data'
    if len(sys.argv) > 1:
        convert(Path(sys.argv[1]), Path(sys.argv[2]))
    else:
        convert(root / 'font_5x7.png', root / 'font_5x7.bin')
        convertBold(root / 'font_bold.txt', root / 'font_5x7.bin', root / 'font_bold.bin')
