"""Renders an animation off-screen (no window needed) to a GIF or to a PNG contact sheet.
Lamps are drawn as small glowing dots, optionally misaligned (-j) like on the real wall,
which gives a more honest picture than the sharp squares of the workbench.

    python render_preview.py config.json -a face -o face.gif -t 20
    python render_preview.py config.json -a "scroll,text=HELLO" -o scroll.png -sheet 8 -t 8

GIF output needs Pillow (pip install pillow), PNG works with pygame only.
"""
import os, argparse
from pathlib import Path
from random import Random
os.environ.setdefault('SDL_VIDEODRIVER', 'dummy')
import pygame
from utils import loadConfigFile
from workbench import createAnimation

def lampPositions(config, pitch_v, jitter):
    rnd = Random(1)
    pitch_h = pitch_v * (config.pixel_size + config.pixel_spacing_h) / (config.pixel_size + config.pixel_spacing_v)
    longest = max(s[1] for s in config.strips)
    pos = {}
    for c, (start, n, step) in enumerate(config.strips):
        idxs = range(start, start + n) if step == 1 else range(start + n - 1, start - 1, -1)
        for j, idx in enumerate(idxs):
            y = j * (longest - 1) / (n - 1)
            pos[idx] = (int((c + 0.7) * pitch_h + rnd.uniform(-jitter, jitter)),
                        int((y + 1) * pitch_v + rnd.uniform(-jitter, jitter)))
    size = int((len(config.strips) + 0.4) * pitch_h), int((longest + 1) * pitch_v)
    return pos, size

def drawFrame(surface, pos, colors, radius):
    surface.fill((0, 0, 0))
    glow = pygame.Surface(surface.get_size())
    for idx, (x, y) in pos.items():
        r, g, b = colors[idx]
        if r + g + b == 0: continue
        pygame.draw.circle(glow, (r // 4, g // 4, b // 4), (x, y), radius * 2)
    surface.blit(glow, (0, 0))
    for idx, (x, y) in pos.items():
        if sum(colors[idx]) > 0:
            pygame.draw.circle(surface, colors[idx], (x, y), radius)

def main(args):
    config = loadConfigFile(args.config)
    animation = createAnimation(args.animation, config)
    if animation is None: return
    pos, size = lampPositions(config, args.pitch, args.jitter)
    radius = max(2, args.pitch // 4)
    dt = 1 / args.fps
    nframes = int(args.time * args.fps)
    for _ in range(int(args.skip * args.fps)):
        animation.step(dt)
    out = Path(args.output)
    if out.suffix.lower() == '.gif':
        from PIL import Image
        frames = []
        surface = pygame.Surface(size)
        for _ in range(nframes):
            drawFrame(surface, pos, animation.step(dt), radius)
            frames.append(Image.frombytes('RGB', size, pygame.image.tostring(surface, 'RGB')))
        frames[0].save(out, save_all=True, append_images=frames[1:], duration=int(1000 * dt), loop=0, optimize=True)
    else:
        n = args.sheet
        sheet = pygame.Surface((size[0] * n + 4 * (n - 1), size[1]))
        sheet.fill((60, 60, 60))
        surface = pygame.Surface(size)
        every = max(1, nframes // n)
        for f in range(every * n):
            colors = animation.step(dt)
            if f % every == every - 1:
                drawFrame(surface, pos, colors, radius)
                sheet.blit(surface, ((size[0] + 4) * (f // every), 0))
        pygame.image.save(sheet, str(out))
    print('saved', out)

if __name__ == '__main__':
    parser = argparse.ArgumentParser(description="off-screen animation renderer")
    parser.add_argument("config", type=Path, help='workbench config file')
    parser.add_argument("-animation", "-a", type=str, required=True, help="animation name and params")
    parser.add_argument("-output", "-o", type=str, default='preview.gif', help=".gif or .png (contact sheet)")
    parser.add_argument("-time", "-t", type=float, default=10, help="seconds to render")
    parser.add_argument("-skip", type=float, default=0, help="seconds to skip at the beginning")
    parser.add_argument("-fps", type=int, default=25)
    parser.add_argument("-sheet", type=int, default=6, help="number of frames in the png contact sheet")
    parser.add_argument("-pitch", type=int, default=12, help="vertical distance between lamps in screen pixels")
    parser.add_argument("-jitter", "-j", type=float, default=1.5, help="random misalignment of lamps in screen pixels")
    main(parser.parse_args())
