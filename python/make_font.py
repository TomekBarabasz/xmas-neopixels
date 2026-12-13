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

usage: python make_font.py [in.png] [out.bin]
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

if __name__ == '__main__':
    root = Path(__file__).resolve().parent.parent / 'data'
    src = Path(sys.argv[1]) if len(sys.argv) > 1 else root / 'font_5x7.png'
    dst = Path(sys.argv[2]) if len(sys.argv) > 2 else root / 'font_5x7.bin'
    convert(src, dst)
