"""2D animations for the vertical-strip neopixel wall.

Design rules (the wall is only ~16 x 28 lamps and they are not perfectly aligned):
  * prefer big, soft shapes and colour over thin edges,
  * everything is computed in *physical* coordinates (X,Y) so that a circle is a circle
    even though the columns are much further apart than the lamps inside a column,
  * shapes are anti-aliased (coverage 0..1) instead of being snapped to lamps,
  * every animation is time based: step(dt) -> list of (r,g,b), dt in seconds.

All parameters are integers (like in the esp32 protocol) and all have defaults, so
    python workbench.py config.json -a plasma
just works. Percent-like parameters use 100 == 1.0, except speed : 500 == normal speed.
"""
import math, random
from pathlib import Path
from types import SimpleNamespace
from utils import totalPixels, stripIndices, longestStrip

# --------------------------------------------------------------------------------------
# helpers
# --------------------------------------------------------------------------------------
def clamp01(v):
    return 0.0 if v < 0.0 else (1.0 if v > 1.0 else v)

def smooth(t):
    t = clamp01(t)
    return t * t * (3 - 2 * t)

def mix(a, b, t):
    return a + (b - a) * t

def mix3(a, b, t):
    return (a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t)

def hsv(h, s=1.0, v=1.0):
    """h,s,v in 0..1 -> (r,g,b) 0..255 floats"""
    h = (h % 1.0) * 6.0
    i = int(h)
    f = h - i
    v *= 255.0
    p, q, t = v * (1 - s), v * (1 - s * f), v * (1 - s * (1 - f))
    return ((v, t, p), (q, v, p), (p, v, t), (p, q, v), (t, p, v), (v, p, q))[i % 6]

def to_rgb(c, scale=1.0):
    return (min(255, max(0, int(c[0] * scale))),
            min(255, max(0, int(c[1] * scale))),
            min(255, max(0, int(c[2] * scale))))

def make_lut(stops, size=256):
    """stops : [(pos 0..1, (r,g,b)), ...] -> list of <size> colours (like a FastLED palette)"""
    lut = []
    for i in range(size):
        t = i / (size - 1)
        for (p0, c0), (p1, c1) in zip(stops, stops[1:]):
            if t <= p1:
                lut.append(mix3(c0, c1, (t - p0) / (p1 - p0) if p1 > p0 else 0))
                break
        else:
            lut.append(stops[-1][1])
    return lut

def with_defaults(params, defaults):
    p = SimpleNamespace(**defaults)
    if params is not None:
        for k, v in vars(params).items():
            if k not in defaults:
                print(f'warning: unknown parameter "{k}", known: {", ".join(defaults)}')
            setattr(p, k, v)
    return p

class Grid:
    """Maps led indices <-> 2D positions.

    pts : list of (idx, col, row, X, Y)
        col : column number 0..cols-1
        row : 0..rows-1 (float, shorter strips are stretched to the full height), 0 = top
        X,Y : centred physical coordinates, unit = distance between lamps in a column
    """
    def __init__(self, cfg, flip=False):
        strips = cfg.strips
        self.n = totalPixels(strips)
        self.cols = len(strips)
        self.rows = longestStrip(strips)
        self.aspect = (cfg.pixel_size + cfg.pixel_spacing_h) / (cfg.pixel_size + cfg.pixel_spacing_v)
        self.columns = stripIndices(strips)             # led indices, top -> bottom (as drawn by the workbench)
        if bool(getattr(cfg, 'flip_y', False)) != bool(flip):
            self.columns = [list(reversed(c)) for c in self.columns]
        self.hw = (self.cols - 1) / 2 * self.aspect     # half width / half height in physical units
        self.hh = (self.rows - 1) / 2
        self.pts = []
        for c, idxs in enumerate(self.columns):
            k = (self.rows - 1) / (len(idxs) - 1)
            for j, idx in enumerate(idxs):
                row = j * k
                self.pts.append((idx, c, row, (c - (self.cols - 1) / 2) * self.aspect, row - self.hh))

    def black(self):
        return [(0, 0, 0)] * self.n

    def fbuf(self):
        return [[0.0, 0.0, 0.0] for _ in range(self.n)]

    def add(self, buf, col, row, rgb, k=1.0):
        """additive, anti-aliased (vertically) point in column <col> at height <row>"""
        if col < 0 or col >= self.cols: return
        idxs = self.columns[col]
        j = row * (len(idxs) - 1) / (self.rows - 1)
        j0 = math.floor(j)
        f = j - j0
        for jj, w in ((j0, 1 - f), (j0 + 1, f)):
            if 0 <= jj < len(idxs) and w > 0:
                p = buf[idxs[jj]]
                p[0] += rgb[0] * w * k; p[1] += rgb[1] * w * k; p[2] += rgb[2] * w * k

    def add2d(self, buf, x, row, rgb, k=1.0):
        """like add() but also interpolated between two neighbouring columns (x is float)"""
        c0 = math.floor(x)
        f = x - c0
        self.add(buf, c0, row, rgb, k * (1 - f))
        self.add(buf, c0 + 1, row, rgb, k * f)

    @staticmethod
    def fade(buf, dt, per_second):
        """frame-rate independent fade, per_second = fraction left after 1 second"""
        m = per_second ** dt
        for p in buf:
            p[0] *= m; p[1] *= m; p[2] *= m

    @staticmethod
    def out(buf, scale=1.0):
        return [to_rgb(p, scale) for p in buf]

class Anim:
    DEFAULTS = {}
    @classmethod
    def getParams(cls):
        return ','.join(f'{k}={v}' for k, v in cls.DEFAULTS.items())

    def __init__(self, params, cfg):
        self.p = with_defaults(params, self.DEFAULTS)
        self.g = Grid(cfg, getattr(self.p, 'flip', 0))     # flip=1 : upside down
        self.t = 0.0
        self.bri = getattr(self.p, 'brightness', 100) / 100
        self.setup()

    def setup(self):
        pass

PALETTES = [
    # 0 rainbow
    make_lut([(i / 6, hsv(i / 6)) for i in range(7)]),
    # 1 lava : black - red - orange - yellow - red - black
    make_lut([(0, (10, 0, 0)), (.25, (160, 0, 0)), (.5, (255, 90, 0)), (.7, (255, 210, 40)), (.85, (200, 20, 0)), (1, (10, 0, 0))]),
    # 2 ocean
    make_lut([(0, (0, 0, 40)), (.3, (0, 40, 160)), (.55, (0, 180, 200)), (.7, (180, 255, 255)), (.85, (0, 60, 180)), (1, (0, 0, 40))]),
    # 3 xmas : red - white - green
    make_lut([(0, (200, 0, 0)), (.2, (255, 30, 10)), (.33, (255, 230, 200)), (.5, (0, 170, 20)), (.7, (0, 60, 0)), (.85, (255, 190, 60)), (1, (200, 0, 0))]),
    # 4 purple / pink / cyan
    make_lut([(0, (40, 0, 90)), (.3, (200, 0, 160)), (.5, (255, 120, 60)), (.7, (0, 160, 220)), (1, (40, 0, 90))]),
]

# --------------------------------------------------------------------------------------
# plasma
# --------------------------------------------------------------------------------------
class Plasma(Anim):
    """Classic sum-of-sines plasma. Only very low spatial frequencies are used so the
    structures are bigger than the gaps between columns."""
    DEFAULTS = dict(speed=500, scale=100, palette=0, color_speed=100, brightness=100, flip=0)

    def step(self, dt):
        p = self.p
        self.t += dt * p.speed / 500
        t = self.t
        k = 0.15 * p.scale / 100
        lut = PALETTES[p.palette % len(PALETTES)]
        # a point wandering around, source of the circular wave
        cx = math.sin(t * 0.31) * self.g.hw
        cy = math.cos(t * 0.23) * self.g.hh
        ca, sa = math.cos(t * 0.11), math.sin(t * 0.11)
        shift = t * 0.07 * p.color_speed / 100
        sin, sqrt = math.sin, math.sqrt
        px = self.g.black()
        for idx, _, _, X, Y in self.g.pts:
            v = sin(X * k + t * 0.9)
            v += sin((X * ca + Y * sa) * k * 1.3 - t * 0.6)
            v += sin(sqrt((X - cx) ** 2 + (Y - cy) ** 2) * k * 1.5 - t * 1.1)
            v += sin(Y * k * 0.8 + sin(X * k * 0.7 + t * 0.4) * 1.5)
            # v in -4..4 -> ~1.3 turns of the palette
            c = lut[int((v * 0.11 + shift) * 256) & 255]
            px[idx] = to_rgb(c, self.bri)
        return px

# --------------------------------------------------------------------------------------
# lava lamp
# --------------------------------------------------------------------------------------
class Lava(Anim):
    """Lava lamp : metaballs slowly rising and sinking, merging with each other and with
    the pool at the bottom / top. Field value goes through a soft threshold so blobs
    have a glowing rim instead of a hard edge.
    merge : how eagerly neighbouring blobs flow together = from what distance (in 1/100 of
    a lamp row) their surfaces reach for each other. 0 = blobs only overlap, more = thicker
    bridges that last longer. Distant blobs do not affect each other, whatever the value."""
    DEFAULTS = dict(speed=500, n_blobs=6, size=100, palette=0, merge=400, brightness=100, flip=0)
    EDGE = 0.84     # field value at the surface of a blob (where the lut leaves the background)
    COLORS = [
        # background,  rim,          body,          core
        ((25, 0, 30), (200, 10, 0), (255, 90, 0), (255, 200, 40)),    # 0 classic
        ((0, 8, 40), (0, 90, 200), (0, 220, 180), (200, 255, 220)),   # 1 blue / green
        ((30, 0, 0), (170, 0, 110), (255, 40, 160), (255, 190, 230)), # 2 pink
        ((0, 25, 0), (160, 0, 0), (255, 20, 10), (255, 220, 200)),    # 3 xmas
    ]

    def setup(self):
        rnd = random.Random(7)
        g = self.g
        self.blobs = []
        for i in range(self.p.n_blobs):
            self.blobs.append(SimpleNamespace(
                x0=(rnd.random() * 2 - 1) * g.hw * 0.75,
                wx=rnd.uniform(0.05, 0.12), px=rnd.random() * 6.28,
                wy=rnd.uniform(0.10, 0.25), py=rnd.random() * 6.28,
                r=rnd.uniform(3.0, 5.2) * self.p.size / 100))
        bg, rim, body, core = self.COLORS[self.p.palette % len(self.COLORS)]
        self.lut = make_lut([(0, bg), (.42, bg), (.52, rim), (.68, body), (1, core)])

    def step(self, dt):
        self.t += dt * self.p.speed / 500
        t, g = self.t, self.g
        balls = []
        for b in self.blobs:
            s = math.sin(b.wy * t + b.py)
            # sin^3-like profile : blobs linger at top / bottom (cooling / heating up)
            y = g.hh * 1.05 * (1.5 * s - 0.5 * s * s * s)
            x = b.x0 + math.sin(b.wx * t + b.px) * g.hw * 0.25
            # squeeze a little while moving fast
            # radius of the surface : where r^2 / (d^2 + 1) == EDGE
            balls.append((x, y, math.sqrt(max(0.0, b.r * b.r / self.EDGE - 1.0))))
        px = g.black()
        lut = self.lut
        hh = g.hh
        # Blobs are joined with a smooth minimum of the distances to their surfaces : surfaces
        # closer than ~k grow a bridge, the field of a far blob fades out exponentially (summing
        # 1/d^2 fields instead would light up the whole wall when the reach is increased).
        k = max(0.2, self.p.merge / 100.0)
        exp, sqrt, log = math.exp, math.sqrt, math.log
        for idx, _, _, X, Y in g.pts:
            sw = swr = 0.0
            for x, y, R in balls:
                w = exp(-(sqrt((X - x) ** 2 + (Y - y) ** 2) - R) / k)
                sw += w
                swr += w * R
            R = swr / sw                        # radius of the blob(s) that matter here
            d = max(0.0, R - k * log(sw))       # distance to the centre of the merged shape
            # same profile as a single metaball : EDGE at the surface, brighter inside
            f = self.EDGE * (R * R + 1.0) / (d * d + 1.0)
            # pools of lava at the bottom and (smaller) at the top
            wob = math.sin(X * 0.35 + t * 0.5)
            f += max(0.0, (Y - hh + 3.0 + wob) * 0.45)
            f += max(0.0, (-Y - hh + 1.5 - wob) * 0.45)
            px[idx] = to_rgb(lut[min(255, int(f * 128))], self.bri)
        return px

# --------------------------------------------------------------------------------------
# colour blobs
# --------------------------------------------------------------------------------------
class Blobs(Anim):
    """A few small balls, each in its own colour, wandering over a black wall. Balls that come
    close grow a bridge, flow into one shape (the colours blend along the way) and part again.
    radius : 1/100 of a lamp row, every ball gets 80..120 % of it
    merge  : from what distance the surfaces reach for each other (1/100 of a row), 0 = never
    hue_min / hue_max : the balls are spread evenly over this range (degrees)
    hue_speed : degrees per second all colours drift by
    attract : pull towards the common centre, 0 = free flight, more = they meet more often"""
    DEFAULTS = dict(speed=500, n_balls=4, radius=300, merge=200, hue_min=0, hue_max=360, hue_speed=0,
                    attract=10, brightness=100, flip=0)
    EDGE = 1.6      # width of the soft edge of a ball, lamp rows

    def setup(self):
        rnd = random.Random(11)
        g, n = self.g, max(1, self.p.n_balls)
        span = self.p.hue_max - self.p.hue_min
        # a full circle : the last ball must not get the colour of the first one
        step = span / n if abs(span) >= 360 else span / max(1, n - 1)
        self.balls = []
        for i in range(n):
            a = rnd.random() * 2 * math.pi
            v = rnd.uniform(3.0, 5.5)       # lamp rows per second at speed 500
            self.balls.append(SimpleNamespace(
                x=rnd.uniform(-g.hw, g.hw) * 0.8, y=rnd.uniform(-g.hh, g.hh) * 0.8,
                vx=v * math.cos(a), vy=v * math.sin(a), v=v,
                r=self.p.radius / 100 * rnd.uniform(0.8, 1.2),
                hue=(self.p.hue_min + i * step) / 360))

    def move(self, dt):
        g = self.g
        n = len(self.balls)
        cx = sum(b.x for b in self.balls) / n
        cy = sum(b.y for b in self.balls) / n
        pull = self.p.attract / 100 * 0.25
        for b in self.balls:
            b.vx += (cx - b.x) * pull * dt
            b.vy += (cy - b.y) * pull * dt
            # the pull must not change how fast a ball flies, only where to
            k = b.v / (math.hypot(b.vx, b.vy) or 1.0)
            b.vx *= k
            b.vy *= k
            b.x += b.vx * dt
            b.y += b.vy * dt
            # bounce when the edge of the ball reaches the edge of the wall
            mx, my = max(0.0, g.hw - b.r * 0.6), max(0.0, g.hh - b.r * 0.6)
            if b.x > mx:  b.x, b.vx = mx, -abs(b.vx)
            if b.x < -mx: b.x, b.vx = -mx, abs(b.vx)
            if b.y > my:  b.y, b.vy = my, -abs(b.vy)
            if b.y < -my: b.y, b.vy = -my, abs(b.vy)

    def step(self, dt):
        dts = dt * self.p.speed / 500
        self.t += dts
        self.move(min(dts, 0.2))
        drift = self.t * self.p.hue_speed / 360
        balls = [(b.x, b.y, b.r, hsv(b.hue + drift)) for b in self.balls]
        k = max(0.2, self.p.merge / 100.0)
        edge = self.EDGE
        exp, sqrt, log = math.exp, math.sqrt, math.log
        px = self.g.black()
        for idx, _, _, X, Y in self.g.pts:
            sw = r = g_ = b_ = 0.0
            for x, y, R, col in balls:
                d = sqrt((X - x) ** 2 + (Y - y) ** 2) - R
                if d > 12 * k + edge: continue          # too far to matter
                w = exp(-d / k)
                sw += w
                # the colour changes over a much shorter distance than the shape : merged balls
                # keep their own colours, only the seam between them is blended
                w *= w * w
                r += w * col[0]; g_ += w * col[1]; b_ += w * col[2]
            if sw <= 0.0: continue
            # smooth minimum of the distances to the surfaces : < 0 inside the (merged) shape
            D = -k * log(sw)
            v = 0.5 - D / edge
            if v <= 0.0: continue
            v = 1.0 if v >= 1.0 else v * v * (3 - 2 * v)
            # colours blended by the influence of each ball, kept as vivid as a single colour
            m = max(r, g_, b_)
            s = v * 255.0 / m * self.bri
            px[idx] = to_rgb((r * s, g_ * s, b_ * s))
        return px

# --------------------------------------------------------------------------------------
# game of life
# --------------------------------------------------------------------------------------
class Life(Anim):
    """Game of life that never ends. The classic rule (B3/S23) burns out to a few still
    lifes covering ~4 % of the wall, so two things are changed :
      * a cell also survives with 4 neighbours (B3/S234) - this alone fills about half of
        the wall, but freezes into a maze
      * cells die of old age - the holes they leave are grown over again, which keeps the
        whole thing moving for ever with 1/3 .. 1/2 of the lamps lit
    A cell changes its colour from hue_min (newborn) to hue_max and gets darker as it ages.
    rule     : 0 = B3/S234, 1 = B3/S1234 (calmer, more maze-like), 2 = classic B3/S23
               (cannot hold the density : it is kept alive by sowing new cells)
    max_age  : generations a cell lives, every cell gets 50..100 % of it
    min_density / max_density [%] : new cells are sown below, fewer cells are born above
    fade_ms  : lamps ease to their new colour instead of switching
    wrap     : 1 = the left edge is a neighbour of the right one (same for top / bottom)"""
    DEFAULTS = dict(speed=500, rule=0, max_age=30, hue_min=60, hue_max=260, min_density=25, max_density=33,
                    fade_ms=150, wrap=1, brightness=100, flip=0)
    RULES = (((3,), (2, 3, 4)), ((3,), (1, 2, 3, 4)), ((3,), (2, 3)))
    GEN_S = 0.25        # seconds per generation at speed 500

    def setup(self):
        g = self.g
        self.rnd = random.Random(5)
        self.W, self.H = g.cols, g.rows
        self.max_age = max(2, self.p.max_age)
        self.born, self.survive = self.RULES[self.p.rule % len(self.RULES)]
        # age[x][y] : 0 = dead, else generations lived + 1; life[x][y] : age at which it dies
        self.age = [[0] * self.H for _ in range(self.W)]
        self.life = [[1] * self.H for _ in range(self.W)]
        self.sow(0.4, any_age=True)
        # every lamp shows the nearest cell (shorter strips are stretched, see Grid)
        self.cells = [(idx, c, min(self.H - 1, int(row + 0.5))) for idx, c, row, _, _ in g.pts]
        self.cur = g.fbuf()
        self.wait = 0.0
        self.generation = 0

    def lifespan(self):
        return self.rnd.randint(max(1, self.max_age // 2), self.max_age)

    def sow(self, p, any_age=False):
        for x in range(self.W):
            for y in range(self.H):
                if self.age[x][y] == 0 and self.rnd.random() < p:
                    self.life[x][y] = self.lifespan()
                    self.age[x][y] = self.rnd.randint(1, self.life[x][y]) if any_age else 1

    def density(self):
        return sum(1 for col in self.age for a in col if a) / (self.W * self.H)

    def next_generation(self):
        W, H, age, wrap = self.W, self.H, self.age, self.p.wrap
        # too crowded : only some of the cells that should be born are
        over = self.density() * 100 - self.p.max_density
        birth_p = 1.0 if over <= 0 else max(0.2, 1.0 - over * 0.12)
        new = [[0] * H for _ in range(W)]
        for x in range(W):
            for y in range(H):
                n = 0
                for dx in (-1, 0, 1):
                    for dy in (-1, 0, 1):
                        if dx == 0 and dy == 0: continue
                        xx, yy = x + dx, y + dy
                        if wrap: n += age[xx % W][yy % H] > 0
                        elif 0 <= xx < W and 0 <= yy < H: n += age[xx][yy] > 0
                a = age[x][y]
                if a:
                    a += 1
                    new[x][y] = a if n in self.survive and a <= self.life[x][y] else 0
                elif n in self.born and (birth_p >= 1.0 or self.rnd.random() < birth_p):
                    new[x][y] = 1
                    self.life[x][y] = self.lifespan()
        self.age = new
        self.generation += 1
        d = self.density() * 100
        if d < self.p.min_density:
            self.sow((self.p.min_density - d) / 100 + 0.03)

    def colour(self, x, y):
        a = self.age[x][y]
        if not a: return (0.0, 0.0, 0.0)
        f = min(1.0, (a - 1) / max(1, self.life[x][y] - 1))        # 0 = newborn .. 1 = about to die
        hue = (self.p.hue_min + (self.p.hue_max - self.p.hue_min) * f) / 360
        # newborn : bright and a little pale, old : dark and saturated
        return hsv(hue, 0.55 + 0.45 * min(1.0, f * 4), (1.0 - 0.88 * f) ** 1.5)

    def step(self, dt):
        self.wait -= dt * self.p.speed / 500
        steps = 0
        while self.wait <= 0 and steps < 4:
            self.wait += self.GEN_S
            if self.t > 0: self.next_generation()
            steps += 1
        if self.wait <= 0: self.wait = self.GEN_S
        self.t += dt
        k = 1.0 if self.p.fade_ms <= 0 else 1.0 - math.exp(-dt * 1000 / self.p.fade_ms)
        cur = self.cur
        for idx, x, y in self.cells:
            tr, tg, tb = self.colour(x, y)
            c = cur[idx]
            c[0] += (tr - c[0]) * k; c[1] += (tg - c[1]) * k; c[2] += (tb - c[2]) * k
        return Grid.out(cur, self.bri)

# --------------------------------------------------------------------------------------
# aurora
# --------------------------------------------------------------------------------------
class Aurora(Anim):
    """Northern lights. Made for vertical strips : every column is one ray of the
    curtain - bright lower edge, long tail fading upwards, green -> violet."""
    DEFAULTS = dict(speed=500, brightness=100, flip=0)

    def setup(self):
        self.lut = make_lut([(0, (40, 255, 90)), (.25, (0, 230, 120)), (.55, (0, 120, 200)), (.8, (110, 20, 200)), (1, (150, 0, 120))])

    def step(self, dt):
        self.t += dt * self.p.speed / 500
        t, g = self.t, self.g
        sin = math.sin
        px = g.black()
        curtains = []
        for c in range(g.cols):
            layers = []
            for l, (f1, f2, w1, w2) in enumerate(((0.55, 0.23, 0.50, 0.31), (0.37, 0.71, -0.33, 0.43))):
                # lower edge of the curtain and its intensity for this column
                edge = g.rows * (0.62 + 0.20 * l) + 4.5 * sin(c * f1 + t * w1 + l) + 2.5 * sin(c * f2 - t * w2)
                inten = 0.55 + 0.45 * sin(c * 0.9 * f1 - t * w2 * 1.7 + 2 * l) * sin(c * f2 * 1.3 + t * w1 * 0.8)
                length = g.rows * (0.45 + 0.25 * sin(c * 0.4 + t * 0.21 + 3 * l))
                layers.append((edge, max(0.0, inten) * (1.0 if l == 0 else 0.6), length))
            curtains.append(layers)
        for idx, c, row, _, _ in g.pts:
            r = gg = b = 0.0
            for edge, inten, length in curtains[c]:
                d = edge - row           # distance above the lower edge
                if d < -1.5: continue
                v = clamp01((d + 1.5) / 1.5) if d < 0 else math.exp(-d / length * 2.2)
                # fine vertical shimmer
                v *= inten * (0.8 + 0.2 * sin(row * 1.7 + c * 2.1 + t * 3.0))
                col = self.lut[min(255, int(clamp01(d / length) * 255))]
                r += col[0] * v; gg += col[1] * v; b += col[2] * v
            px[idx] = to_rgb((r, gg, b), self.bri * 1.6)
        return px

# --------------------------------------------------------------------------------------
# text scroller
# --------------------------------------------------------------------------------------
class Font:
    FILES = ('font_5x7.bin', 'font_bold.bin')

    def __init__(self, path=None, bold=False):
        path = path or Path(__file__).resolve().parent.parent / 'data' / self.FILES[1 if bold else 0]
        d = Path(path).read_bytes()
        assert d[0:2] == b'FN', 'bad font file'
        self.w, self.h, self.first, self.count = d[2], d[3], d[4], d[5]
        self.data = d[6:]

    TRANSLIT = str.maketrans('ąćęłńóśźżĄĆĘŁŃÓŚŹŻ', 'acelnoszzACELNOSZZ')

    def columns(self, text, spacing=1, space=3):
        """text -> list of column bytes (bit 0 = top row). Proportional : empty columns
        around a glyph are skipped, <spacing> columns between glyphs, ' ' is <space> wide"""
        cols = []
        for ch in text.translate(self.TRANSLIT):
            i = ord(ch) - self.first
            if not 0 <= i < self.count: i = ord(ch.upper()) - self.first      # font without lower case
            if not 0 <= i < self.count: i = ord('?') - self.first
            glyph = list(self.data[i * self.w:(i + 1) * self.w])
            while glyph and glyph[-1] == 0: glyph.pop()
            while glyph and glyph[0] == 0: glyph.pop(0)
            cols.extend(glyph or [0] * (space - spacing))
            cols.extend([0] * spacing)
        return cols

class Scroll(Anim):
    """Amiga style scroller.
       text    : text to scroll (use quotes: -a "scroll,text=WESOLYCH SWIAT!")
       speed   : 500 = 7 columns of lamps per second
       zoom    : height of one font row in lamps * 100 (200 = 2 lamps per font row);
                 0 = automatic : the biggest size at which the letters with the wave still fit,
                 so wave=0 gives letters as tall as the whole wall
       width   : width of the letters in % (100 = proportional to their height, less = narrower,
                 so more letters fit on the wall)
       wave    : amplitude of the sine wave in lamps, wave_len : length in columns, wave_speed
       font    : 0 thin 5x7, 1 bold (strokes 2 columns thick, upper case only, '*' = heart)
       spacing : empty columns between letters
       color   : 0 hue changes from row to row (copper), 1 chrome, 2 hue changes along the text, 3 fire, 4 xmas
       hue_min, hue_max : range of hues for color 0 and 2, in degrees (0 red, 120 green, 240 blue);
                 a range narrower than 360 is swept back and forth, hue_max < hue_min goes through red
       hue_inc : hue step per font row (color 0) / per text column (color 2), in degrees
       hue_speed : how fast the colours travel, degrees per second (0 = static)
       bg      : 0 black, 1 dim raster bars, 2 star field
       smooth  : 1 = cross-fade between columns while scrolling (smoother but softer)
       fade_ms : time constant of the colour change of a single lamp. A lamp never jumps to the
                 new colour, it glides to it on every step, independently of the scrolling speed.
                 0 = off; too big compared to the time one column takes = smeared text
    """
    DEFAULTS = dict(text='WESOLYCH SWIAT!  ', speed=500, font=1, spacing=2, zoom=0, width=100, wave=3, wave_len=24, wave_speed=100,
                    color=0, hue_min=0, hue_max=360, hue_inc=20, hue_speed=100, bg=1, smooth=1, fade_ms=60, brightness=100, flip=0)

    def setup(self):
        self.font = Font(bold=self.p.font == 1)
        text = str(self.p.text)
        self.cols = [0] * self.g.cols + self.font.columns(text, self.p.spacing)      # start with an empty screen
        self.pos = 0.0
        self.tgt = [(0, 0, 0)] * self.g.n      # colours the lamps are heading to
        self.out = self.g.fbuf()               # colours shown now
        rnd = random.Random(3)
        self.stars = [(rnd.randrange(self.g.rows), rnd.uniform(1.5, 7), rnd.random() * 50) for _ in range(14)]
        self.chrome = make_lut([(0, (20, 40, 255)), (.42, (150, 220, 255)), (.5, (255, 255, 255)), (.52, (120, 40, 0)), (1, (255, 220, 0))])
        self.fire = make_lut([(0, (255, 255, 180)), (.35, (255, 200, 0)), (.7, (255, 60, 0)), (1, (150, 0, 0))])
        self.xmas = make_lut([(0, (255, 0, 0)), (.3, (255, 0, 0)), (.5, (255, 255, 255)), (.7, (0, 220, 0)), (1, (0, 220, 0))])

    def text_color(self, fr, tc, t):
        """fr : 0..1 vertical position inside the glyph, tc : text column"""
        m = self.p.color
        if m == 1: return self.chrome[int(clamp01(fr) * 255)]
        if m == 2: return hsv(self.hue(tc * self.p.hue_inc - t * self.p.hue_speed))
        if m == 3: return self.fire[int(clamp01(fr) * 255)]
        if m == 4: return self.xmas[int((tc * 0.045 + t * 0.3) * 256) & 255]
        return hsv(self.hue(fr * self.font.h * self.p.hue_inc + t * self.p.hue_speed))

    def hue(self, x):
        """x [deg] -> hue 0..1 inside hue_min..hue_max"""
        lo, hi = self.p.hue_min, self.p.hue_max
        if hi < lo: hi += 360
        span = hi - lo
        if span >= 360: return x / 360
        if span <= 0: return lo / 360
        x %= 2 * span
        return (lo + (x if x <= span else 2 * span - x)) / 360

    def coverage(self, tc, y0, y1):
        """how much of the vertical lamp span y0..y1 (in font rows) is lit in text column tc"""
        bits = self.cols[tc % len(self.cols)]
        if not bits: return 0.0
        cov = 0.0
        for r in range(max(0, math.floor(y0)), min(self.font.h, math.floor(y1) + 1)):
            if bits >> r & 1:
                cov += min(y1, r + 1) - max(y0, r)
        return cov / (y1 - y0)

    def step(self, dt):
        p, g = self.p, self.g
        self.t += dt
        t = self.t
        # zoom=0 : as big as possible - the letters plus the wave fill the whole height
        zoom = p.zoom / 100 if p.zoom > 0 else max(1.0, (g.rows - 2 * abs(p.wave)) / self.font.h)
        # hz : how many columns of lamps one font column takes. The letters keep their
        # proportions when they grow : 2 lamps per font row <-> 1 column per font column
        hz = max(0.25, zoom / 2 * p.width / 100)
        # speed is the speed on the wall (lamp columns / s), whatever the size of the font
        self.pos += dt * 7 * p.speed / 500 / hz
        # smooth=0 : the text moves in steps of one whole column of lamps
        pos = self.pos if p.smooth else math.floor(self.pos * hz) / hz
        tgt = self.tgt
        out = self.out
        fh = self.font.h
        for idx, c, row, _, _ in g.pts:
            # background
            if p.bg == 1:
                v = 0.5 + 0.5 * math.sin(row * 0.45 + 3 * math.sin(t * 0.7))
                bgc = hsv(row * 0.012 + t * 0.05, 1, 0.10 * v * v)
            elif p.bg == 2:
                bgc = (0, 0, 0)
                for srow, sv, sph in self.stars:
                    if srow == round(row):
                        d = abs(((sph + t * sv) % (g.cols + 6)) - 3 - c)
                        if d < 1: bgc = (60 * (1 - d),) * 3
            else:
                bgc = (0, 0, 0)
            # text : the sine offset follows the *screen* column
            oy = g.hh + p.wave * math.sin(c * 6.283 / max(1, p.wave_len) + t * 2.5 * p.wave_speed / 100)
            fy = (row - oy) / zoom + fh / 2          # font row at the centre of the lamp
            h = 0.5 / zoom
            if fy + h <= 0 or fy - h >= fh:
                tgt[idx] = bgc
                continue
            # the lamp column shows the text columns u0..u1 : average of what is lit there
            u0 = pos + c / hz
            u1 = u0 + 1 / hz
            cov = 0.0
            for tc in range(math.floor(u0), math.floor(u1) + 1):
                w = min(u1, tc + 1) - max(u0, tc)
                if w > 1e-6:
                    cov += w * self.coverage(tc, fy - h, fy + h)
            cov *= hz
            if cov <= 0:
                tgt[idx] = bgc
            else:
                cov = min(1.0, cov * 1.25)
                tgt[idx] = mix3(bgc, self.text_color(fy / fh, (u0 + u1) / 2, t), cov)
        # every lamp glides from its current colour towards the target one. This runs on
        # every step() - it depends only on dt, not on the scrolling speed
        k = 1.0 - math.exp(-dt * 1000 / p.fade_ms) if p.fade_ms > 0 else 1.0
        px = g.black()
        for idx in range(g.n):
            o, tg = out[idx], tgt[idx]
            o[0] += (tg[0] - o[0]) * k; o[1] += (tg[1] - o[1]) * k; o[2] += (tg[2] - o[2]) * k
            px[idx] = to_rgb(o, self.bri)
        return px

# --------------------------------------------------------------------------------------
# emoji face
# --------------------------------------------------------------------------------------
YELLOW = (255, 175, 0)
DARK = (10, 3, 0)

def _face(**kw):
    d = dict(open=1.0,      # eye opening 0 (closed) .. 1 .. 1.3 (wide)
             happy=0.0,     # 0 = round eyes, 1 = "^ ^" smiling eyes
             heart=0.0,     # heart eyes
             shades=0.0,    # sun glasses (slide down from the forehead)
             wink=0.0,      # closes only the right eye
             smile=0.4,     # -1 sad .. 1 smile
             mopen=0.0,     # mouth open (grin)
             mw=6.0,        # mouth half-width
             oh=0.0,        # "o" mouth
             tongue=0.0,
             bv=0.0,        # eyebrows visibility
             brow=0.0,      # eyebrows raise
             btilt=0.0,     # > 0 angry, < 0 worried
             tear=0.0,
             blush=0.0,
             lx=0.0, ly=0.0,  # where it looks -1..1
             roll=0.0,        # head roll in radians
             ox=0.0, oy=0.0,  # head position
             cr=YELLOW[0], cg=YELLOW[1], cb=YELLOW[2])
    d.update(kw)
    return d

def _look_around(t, s, env):
    # glance left, right, up - with pauses (eyes move in quick saccades)
    seq = ((0, 0), (-1, 0), (-1, 0), (1, 0), (1, 0), (0, -0.8), (0.7, 0.6), (0, 0))
    k = t * 1.4
    i = int(k) % (len(seq) - 1)
    f = smooth((k - int(k)) * 3.0)
    s['lx'] += mix(seq[i][0], seq[i + 1][0], f) * env
    s['ly'] += mix(seq[i][1], seq[i + 1][1], f) * env

def _laugh(t, s, env):
    s['oy'] += math.sin(t * 16) * 0.7 * env
    s['roll'] += math.sin(t * 3.1) * 0.12 * env

def _spin(t, s, env, dur=4.0):
    # full head-over-heels roll with ease in / out
    s['roll'] += smooth((t - 0.6) / (dur - 1.2)) * 2 * math.pi

def _sway(t, s, env):
    s['roll'] += math.sin(t * 2.2) * 0.22 * env
    s['lx'] += math.sin(t * 2.2) * 0.5 * env

def _shake(t, s, env):
    s['ox'] += math.sin(t * 22) * 0.6 * env
    s['roll'] += math.sin(t * 22) * 0.04 * env

def _sleep(t, s, env):
    s['oy'] += math.sin(t * 1.6) * 0.9 * env
    s['oh'] = s['oh'] * (0.75 + 0.25 * math.sin(t * 1.6))

def _sob(t, s, env):
    s['oy'] += abs(math.sin(t * 5)) * 0.5 * env
    s['ly'] += 0.5 * env

def _eyebrows(t, s, env):
    s['brow'] += max(0.0, math.sin(t * 7)) * 1.0 * env

# (name, duration [s], parameters, animation, can blink)
EXPRESSIONS = [
    ('look',      6.0, _face(), _look_around, True),
    ('smile',     3.0, _face(smile=1.0, mw=6.5, blush=0.6), _sway, True),
    ('grin',      3.5, _face(happy=1.0, smile=0.9, mopen=1.0, mw=6.5), _laugh, False),
    ('wink',      2.5, _face(wink=1.0, smile=0.9, roll=0.15, lx=0.3), None, False),
    ('surprised', 3.0, _face(open=1.3, oh=1.0, smile=0.0, bv=1.0, brow=1.0), _eyebrows, False),
    ('love',      4.0, _face(heart=1.0, smile=1.0, mopen=0.6, blush=1.0), _sway, False),
    ('cool',      4.5, _face(shades=1.0, smile=0.7, mw=5.0), _look_around, False),
    ('tongue',    3.0, _face(wink=1.0, smile=0.8, mopen=0.8, tongue=1.0, roll=-0.15), _sway, False),
    ('spin',      4.0, _face(smile=0.9, mopen=0.5, open=1.15), _spin, False),
    ('sad',       4.0, _face(smile=-0.9, bv=1.0, btilt=-1.0, tear=1.0, cr=215, cg=160, cb=40, mw=4.5), _sob, True),
    ('angry',     3.5, _face(smile=-0.7, bv=1.0, btilt=1.0, cr=255, cg=40, cb=0, mw=4.5, open=0.8), _shake, False),
    ('sleepy',    5.0, _face(open=0.0, oh=0.55, smile=0.0, cr=200, cg=130, cb=0), _sleep, False),
]

class Face(Anim):
    """Emoji face. Everything is drawn procedurally (distance functions + anti-aliasing)
    in physical coordinates, so it can be moved / rotated / morphed smoothly - there are
    no bitmaps. Features are deliberately huge (eyes 2 columns wide) and the mood is also
    coded in colour (red = angry, red hearts, blue tear, pink cheeks ...).
       expr : 0 = play all expressions in a loop, 1.. = only one (see EXPRESSIONS)
    """
    DEFAULTS = dict(expr=0, speed=500, brightness=70)
    TWEEN = 0.45

    def setup(self):
        self.i = (self.p.expr - 1) % len(EXPRESSIONS) if self.p.expr else 0
        self.prev = dict(EXPRESSIONS[self.i][2])
        self.te = 0.0                      # time inside the current expression
        self.blink_at = 2.0
        self.rnd = random.Random(1)
        g = self.g
        self.R = min(g.hw + 0.4, g.hh + 0.4)

    def state(self, dt):
        name, dur, target, anim, can_blink = EXPRESSIONS[self.i]
        self.te += dt
        if self.te > dur and not self.p.expr:
            self.prev = dict(target)
            self.i = (self.i + 1) % len(EXPRESSIONS)
            self.te = 0.0
            name, dur, target, anim, can_blink = EXPRESSIONS[self.i]
        k = smooth(self.te / self.TWEEN)
        s = {key: mix(self.prev[key], target[key], k) for key in target}
        if anim:
            env = smooth(self.te / 0.5) * (smooth((dur - self.te) / 0.5) if not self.p.expr else 1.0)
            anim(self.te if not self.p.expr else self.te % dur, s, env)
        # blinking
        if can_blink:
            b = self.t - self.blink_at
            if b > 0.22:
                self.blink_at = self.t + self.rnd.uniform(1.2, 3.5)
            elif b > 0:
                s['open'] *= abs(b / 0.11 - 1.0)
        return s

    def step(self, dt):
        dt *= self.p.speed / 500
        self.t += dt
        s = self.state(dt)
        sqrt = math.sqrt
        AA = 0.8
        R = self.R
        face_c = (s['cr'], s['cg'], s['cb'])
        ca, sa = math.cos(-s['roll']), math.sin(-s['roll'])
        ox, oy = s['ox'], s['oy']
        # --- per frame constants
        ex = 5.0
        ey = -3.3
        elx, ely = s['lx'] * 1.7, s['ly'] * 1.3          # eyes follow the look direction ...
        mlx, mly = s['lx'] * 0.9, s['ly'] * 0.6          # ... mouth a little (fake 3D head turn)
        e_rx = 2.2
        heart, shades, happy = s['heart'], s['shades'], s['happy']
        mw, sm, mopen, oh, tongue = s['mw'], s['smile'], s['mopen'], s['oh'], s['tongue']
        my = 5.6 - 0.6 * sm
        H = 3.2
        corner_y = my - 0.5 * sm * H
        tear = s['tear']
        tear_y = ey + 3.5 + ((self.t * 6.0) % 11.0) if tear > 0 else 0
        px = self.g.black()
        for idx, _, _, X0, Y0 in self.g.pts:
            X0 -= ox; Y0 -= oy
            cov_face = clamp01(0.5 - (sqrt(X0 * X0 + Y0 * Y0) - R) / AA)
            if cov_face <= 0:
                continue
            # feature space : rotated head
            X = X0 * ca - Y0 * sa
            Y = X0 * sa + Y0 * ca
            col = face_c
            # cheeks
            if s['blush'] > 0:
                d = sqrt(((abs(X - mlx) - 8.3) / 2.6) ** 2 + ((Y - 2.4 - mly) / 2.0) ** 2)
                col = mix3(col, (255, 40, 60), clamp01(1.3 - d) * 0.8 * s['blush'])
            # --- eyes
            side = 1 if X > 0 else -1
            xe = abs(X - elx) - ex          # mirrored eye-local coordinates
            ye = Y - ey - ely
            if shades > 0.02:
                ys = ye + (1 - shades) * 9.0
                # two big lenses + bridge
                d = max(abs(xe) - 3.4, abs(ys - 0.4) - 2.6 + 0.25 * abs(xe))
                d = min(d, max(abs(X - elx) - ex, abs(ys + 1.2) - 0.7))
                c = clamp01(0.5 - d / AA)
                if c > 0:
                    # glint sliding over the lenses
                    gl = clamp01(1 - abs(xe * 0.8 + ys - 6 + (self.t * 7) % 22) / 1.2) * 0.8
                    col = mix3(col, mix3((8, 8, 25), (200, 230, 255), gl), c * shades)
            if shades < 0.98:
                opn = s['open'] * (1 - s['wink'] if side > 0 else 1.0)
                c_eye = 0.0
                eye_col = DARK
                if heart > 0.02:
                    # heart (iq's sdf), 5.6 units big
                    sc = 6.0 * (0.4 + 0.6 * heart) * (1 + 0.08 * math.sin(self.t * 9))
                    hx, hy = abs(xe) / sc, (-(ye - 0.3) / sc) + 0.55
                    if hy + hx > 1:
                        d = sqrt((hx - 0.25) ** 2 + (hy - 0.75) ** 2) - 0.3536
                    else:
                        m = 0.5 * max(hx + hy, 0)
                        d = sqrt(min(hx * hx + (hy - 1) ** 2, (hx - m) ** 2 + (hy - m) ** 2)) * (1 if hx > hy else -1)
                    c_eye = clamp01(0.5 - d * sc / AA) * heart
                    eye_col = (255, 0, 20)
                else:
                    ry = max(0.9, 3.0 * opn)
                    d = (sqrt((xe / e_rx) ** 2 + (ye / ry) ** 2) - 1) * min(e_rx, ry)
                    if happy > 0:
                        # cut the lower part away with a second ellipse -> "^" shaped eye
                        yc = ye - ry * (2.2 - 1.6 * happy)
                        d2 = (sqrt((xe / (e_rx * 1.15)) ** 2 + (yc / ry) ** 2) - 1) * min(e_rx, ry)
                        d = max(d, -d2)
                    c_eye = clamp01(0.5 - d / AA)
                    if opn > 1.1:      # wide open : white with a pupil
                        dp = sqrt((xe - elx * 0.4) ** 2 + (ye - ely * 0.4) ** 2) - 1.2
                        eye_col = mix3((255, 255, 255), DARK, clamp01(0.5 - dp / AA))
                col = mix3(col, eye_col, c_eye * (1 - shades))
            # --- eyebrows
            if s['bv'] > 0:
                by = -4.6 - s['brow'] * 1.6
                u = clamp01((xe + 2.6) / 5.2)           # 0 inner end .. 1 outer end
                yb = by + s['btilt'] * (1.4 - 2.4 * u)
                d = max(abs(ye - yb) - 0.8, abs(xe) - 2.9)
                col = mix3(col, DARK, clamp01(0.5 - d / AA) * s['bv'] * (1 - shades))
            # --- mouth
            xm = X - mlx
            ym = Y - mly
            u = xm / mw
            if oh < 0.98:
                u2 = min(1.0, u * u)
                yc = my + sm * H * (0.5 - u2)                    # centre line of the lips
                yu = corner_y + (yc - corner_y) * (1 - 0.8 * mopen)   # upper lip
                yl = yc + mopen * 3.0 * (1 - u2)                 # lower lip
                slope = 2 * sm * H * abs(u) / mw
                d = max(yu - ym, ym - yl) / sqrt(1 + slope * slope) - 0.95
                d = max(d, abs(xm) - mw - 0.3)
                c = clamp01(0.5 - d / AA) * (1 - oh)
                if c > 0:
                    mc = (30, 0, 0)
                    if mopen > 0.3 and ym < yu + 1.3:
                        mc = mix3(mc, (255, 255, 255), clamp01((mopen - 0.3) * 3) * clamp01(yu + 1.8 - ym))
                    col = mix3(col, mc, c)
                if tongue > 0:
                    d = (sqrt((xm / 2.6) ** 2 + ((ym - yl) / (3.4 * tongue + 0.01)) ** 2) - 1) * 2.4
                    if ym > yu + 1.0:
                        col = mix3(col, (255, 30, 90), clamp01(0.5 - d / AA) * tongue)
            if oh > 0.02:
                d = (sqrt((xm / (2.4 * oh + 0.3)) ** 2 + ((ym - my) / (3.3 * oh + 0.3)) ** 2) - 1) * 2.2
                col = mix3(col, (25, 0, 0), clamp01(0.5 - d / AA) * oh)
            # --- tear running down from the left eye
            if tear > 0 and X < 0:
                d = sqrt(((xe - 0.3) / 2.0) ** 2 + ((Y - tear_y) / 3.0) ** 2) - 1
                fade = clamp01((tear_y - ey - 3.0) / 1.5) * clamp01((ey + 15 - tear_y) / 3.0)
                col = mix3(col, (0, 90, 255), clamp01(0.5 - d * 2.0 / AA) * tear * fade)
            px[idx] = to_rgb(col, cov_face * self.bri)
        return px

# --------------------------------------------------------------------------------------
# snow
# --------------------------------------------------------------------------------------
class Snow(Anim):
    """Snow flakes falling along the strips (sometimes drifting to the next one) and
    piling up at the bottom. When the drift is high enough it melts away."""
    DEFAULTS = dict(speed=500, n_flakes=22, max_pile=9, brightness=100)

    def setup(self):
        g = self.g
        self.buf = g.fbuf()
        self.pile = [0.0] * g.cols
        self.melting = False
        self.flakes = [self.new_flake(True) for _ in range(self.p.n_flakes)]

    def new_flake(self, anywhere=False):
        g = self.g
        return SimpleNamespace(x=float(random.randrange(g.cols)), tx=None,
                               y=random.uniform(-g.rows, g.rows * 0.6) if anywhere else random.uniform(-8, -1),
                               v=random.uniform(3.5, 8.0), b=random.uniform(0.35, 1.0),
                               ph=random.random() * 6.28)

    def step(self, dt):
        p, g = self.p, self.g
        dt *= p.speed / 500
        self.t += dt
        buf = self.buf
        for q in buf: q[0] = q[1] = q[2] = 0.0
        # melting / piling state
        if self.melting:
            self.pile = [max(0.0, h - dt * 2.5) for h in self.pile]
            if max(self.pile) <= 0: self.melting = False
        elif sum(self.pile) / g.cols > p.max_pile:
            self.melting = True
        # snow drift on the ground : smooth neighbours so it looks like a drift, not like bars
        for c in range(g.cols):
            l, r = self.pile[max(0, c - 1)], self.pile[min(g.cols - 1, c + 1)]
            if self.pile[c] > max(l, r) + 2.0: self.pile[c] -= dt * 3
            h = self.pile[c]
            top = g.rows - 1 - h
            for idx, cc, row, _, _ in ((i, c, j * (g.rows - 1) / (len(g.columns[c]) - 1), 0, 0) for j, i in enumerate(g.columns[c])):
                cov = clamp01(row - top + 0.5) if h > 0.05 else 0.0
                if cov > 0:
                    depth = row - top
                    v = cov * (0.75 - 0.3 * clamp01(depth / 8))
                    buf[idx][0] += 190 * v; buf[idx][1] += 210 * v; buf[idx][2] += 255 * v
        for f in self.flakes:
            f.y += f.v * dt
            # drifting sideways : slide to a neighbouring column
            if f.tx is None:
                if random.random() < dt * 0.25:
                    f.tx = f.x + random.choice((-1, 1))
                    if not 0 <= f.tx < g.cols: f.tx = None
            else:
                d = dt * 2.0
                if abs(f.tx - f.x) <= d: f.x, f.tx = f.tx, None
                else: f.x += d if f.tx > f.x else -d
            c = int(round(f.x))
            ground = g.rows - 1 - self.pile[c]
            if f.y >= ground:
                if not self.melting: self.pile[c] += 0.45
                f.__dict__.update(self.new_flake().__dict__)
                continue
            tw = 0.8 + 0.2 * math.sin(self.t * 5 + f.ph)
            g.add2d(buf, f.x, f.y, (220, 235, 255), f.b * tw)
        return g.out(buf, self.bri)

# --------------------------------------------------------------------------------------
# fireworks
# --------------------------------------------------------------------------------------
class Fireworks(Anim):
    """Rockets climb along the strips and explode into slowly falling, fading sparks.
    Point lights + trails need no sharp edges, so it works well on a coarse grid."""
    DEFAULTS = dict(speed=500, rate=100, sparks=34, brightness=100)

    def setup(self):
        self.buf = self.g.fbuf()
        self.rockets = []
        self.sparks = []
        self.next = 0.2

    def step(self, dt):
        p, g = self.p, self.g
        dt = min(dt, 0.05) * p.speed / 500
        self.t += dt
        buf = self.buf
        Grid.fade(buf, dt, 0.02)
        if self.t > self.next and len(self.rockets) < 3:
            self.next = self.t + random.uniform(0.5, 1.8) * 100 / max(1, p.rate)
            self.rockets.append(SimpleNamespace(x=random.uniform(2, g.cols - 3), y=g.rows - 1.0,
                                                vy=-random.uniform(24, 31), vx=random.uniform(-0.6, 0.6),
                                                hue=random.random()))
        for r in self.rockets[:]:
            r.y += r.vy * dt
            r.x += r.vx * dt
            r.vy += 26 * dt                       # gravity
            g.add2d(buf, r.x, r.y, (255, 190, 110), 0.7)
            if r.vy > -5:
                self.rockets.remove(r)
                kind = random.randrange(3)        # 0 one colour, 1 two colours, 2 white core
                n = p.sparks
                for i in range(n):
                    a = random.random() * 6.283
                    v = random.uniform(0.3, 1.0) ** 0.5 * random.uniform(15, 24)
                    hue = r.hue if kind != 1 or i % 2 else r.hue + 0.33
                    sat = 0.25 if kind == 2 and i % 3 == 0 else 1.0
                    self.sparks.append(SimpleNamespace(x=r.x, y=r.y,
                                                       vx=v * math.cos(a) / g.aspect, vy=v * math.sin(a) - 3,
                                                       life=random.uniform(1.0, 1.9), age=0.0,
                                                       col=hsv(hue, sat, 1.0), tw=random.random() * 6.28))
                # flash
                for dx in (-1, 0, 1):
                    g.add2d(buf, r.x + dx, r.y, (255, 255, 255), 1.5 if dx == 0 else 0.5)
        drag = 0.18 ** dt
        for s in self.sparks[:]:
            s.age += dt
            if s.age > s.life or s.y > g.rows + 1:
                self.sparks.remove(s)
                continue
            s.vx *= drag; s.vy = s.vy * drag + 9 * dt
            s.x += s.vx * dt; s.y += s.vy * dt
            k = 1 - s.age / s.life
            # glitter at the end of life
            if k < 0.4: k *= 0.5 + 0.5 * math.sin(s.age * 40 + s.tw)
            g.add2d(buf, s.x, s.y, s.col, k * 9 * dt)
        return g.out(buf, self.bri)

# --------------------------------------------------------------------------------------
# ripples
# --------------------------------------------------------------------------------------
class Ripples(Anim):
    """Rain drops on a pond : wide soft rings growing from random points."""
    DEFAULTS = dict(speed=500, rate=100, width=100, brightness=100)

    def setup(self):
        self.drops = []
        self.next = 0.0
        self.hue = random.random()

    def step(self, dt):
        p, g = self.p, self.g
        dt *= p.speed / 500
        self.t += dt
        if self.t > self.next and len(self.drops) < 5:
            self.next = self.t + random.uniform(0.5, 1.4) * 100 / max(1, p.rate)
            self.hue += random.uniform(0.08, 0.3)
            self.drops.append([random.uniform(-g.hw, g.hw), random.uniform(-g.hh, g.hh), 0.0, hsv(self.hue)])
        self.drops = [d for d in self.drops if d[2] < 3.2]
        for d in self.drops: d[2] += dt
        w = 2.2 * p.width / 100
        px = g.black()
        for idx, _, _, X, Y in g.pts:
            r = gg = b = 0.0
            for x, y, age, col in self.drops:
                dist = math.sqrt((X - x) ** 2 + (Y - y) ** 2)
                e = (dist - age * 9.0) / w
                if -3 < e < 3:
                    # main ring + a weaker second one behind it
                    v = math.exp(-e * e) + 0.4 * math.exp(-(e + 2.2) ** 2 * 1.5)
                    v *= max(0.0, 1 - age / 3.2) ** 1.5
                    r += col[0] * v; gg += col[1] * v; b += col[2] * v
            px[idx] = to_rgb((r + 0, gg + 4, b + 14), self.bri)
        return px

# --------------------------------------------------------------------------------------
# spiral / pinwheel / tunnel
# --------------------------------------------------------------------------------------
class Spiral(Anim):
    """Rotating rainbow spiral. arms = number of arms, twist = how much the arms are
    wound up (0 = pinwheel / lighthouse beams, negative = other direction),
    mode 0 = full colour, 1 = colour arms on black, 2 = xmas candy (red / white)."""
    DEFAULTS = dict(speed=500, arms=2, twist=100, mode=0, brightness=100)

    def step(self, dt):
        p, g = self.p, self.g
        self.t += dt * p.speed / 500
        t = self.t
        # the centre wanders a little
        cx, cy = math.sin(t * 0.23) * g.hw * 0.35, math.cos(t * 0.17) * g.hh * 0.35
        tw = 0.18 * p.twist / 100
        px = g.black()
        for idx, _, _, X, Y in g.pts:
            dx, dy = X - cx, Y - cy
            r = math.sqrt(dx * dx + dy * dy)
            a = math.atan2(dy, dx) / 6.2832
            ph = a * p.arms + r * tw * 0.16 - t * 0.35
            if p.mode == 0:
                c = hsv(ph + t * 0.05, 1, 0.55 + 0.45 * math.sin(ph * 6.2832 * 2))
            elif p.mode == 1:
                v = clamp01(math.sin(ph * 6.2832) * 1.6)
                c = hsv(r * 0.02 - t * 0.1, 1, v * v)
            else:
                v = clamp01(0.5 + math.sin(ph * 6.2832) * 1.5)
                c = mix3((255, 0, 0), (255, 220, 200), v)
            px[idx] = to_rgb(c, self.bri * clamp01(r / 2.0 + 0.3))
        return px

# --------------------------------------------------------------------------------------
# christmas tree
# --------------------------------------------------------------------------------------
class Tree(Anim):
    """Christmas tree filling the whole wall : big silhouette (3 tiers), blinking
    baubles, a light chain running around and a pulsing star. Snow in the background."""
    DEFAULTS = dict(speed=500, baubles=14, snow=1, brightness=100)

    def setup(self):
        g = self.g
        self.top, self.bottom = -g.hh + 2.5, g.hh - 3.0
        rnd = random.Random(5)
        inside = [q for q in g.pts if self.halfwidth(q[4]) - abs(q[3]) > 0.8 and q[4] > self.top + 3]
        self.baubles = []
        for _ in range(200):
            if len(self.baubles) >= self.p.baubles: break
            q = rnd.choice(inside)
            if all((q[3] - b[0][3]) ** 2 + (q[4] - b[0][4]) ** 2 > 14 for b in self.baubles):
                self.baubles.append((q, rnd.choice((0.0, 0.08, 0.14, 0.58, 0.83, 0.92)), rnd.random() * 6.28, rnd.uniform(0.6, 1.6)))
        self.flakes = [[rnd.randrange(g.cols), rnd.uniform(0, g.rows), rnd.uniform(3, 6)] for _ in range(10)]
        self.buf = g.fbuf()

    def halfwidth(self, Y):
        """half width of the tree at height Y (3 tiers, each wider than the previous)"""
        if Y < self.top or Y > self.bottom: return -1.0
        u = (Y - self.top) / (self.bottom - self.top)      # 0 top .. 1 bottom
        tier = min(2, int(u * 3))
        f = u * 3 - tier
        return (1.0 + tier * 3.0) + f * (5.6 - tier * 0.3)

    def step(self, dt):
        p, g = self.p, self.g
        dt *= p.speed / 500
        self.t += dt
        t = self.t
        buf = self.buf
        for idx, c, row, X, Y in g.pts:
            q = buf[idx]
            hw = self.halfwidth(Y)
            cov = clamp01((hw - abs(X)) / 1.4 + 0.5) if hw > 0 else 0.0
            if cov > 0:
                # needles : darker inside, shimmering
                v = (0.6 + 0.3 * math.sin(X * 1.3 + Y * 0.9 + t * 1.5) * math.sin(Y * 0.7 - t)) * cov
                q[0], q[1], q[2] = 0.0, 150 * v, 25 * v
                # light chain : diagonal garlands with a running light
                gl = (Y * 0.55 + X * 0.22) % 4.0
                if gl < 0.9:
                    run = 0.5 + 0.5 * math.sin(X * 1.1 - t * 4)
                    k = (1 - gl / 0.9) * cov * (0.25 + 0.75 * run * run)
                    q[0] += 255 * k; q[1] += 170 * k; q[2] += 30 * k
            elif Y > self.bottom and abs(X) < 2.0:
                q[0], q[1], q[2] = 70.0, 30.0, 5.0             # trunk
            else:
                q[0], q[1], q[2] = 0.0, 0.0, 6.0               # night sky
        for (idx, c, row, X, Y), hue, ph, sp in self.baubles:
            v = 0.55 + 0.45 * math.sin(t * 2.0 * sp + ph)
            col = hsv(hue, 1, 1) if hue > 0 else (255, 255, 255)
            buf[idx][0], buf[idx][1], buf[idx][2] = col[0] * v, col[1] * v, col[2] * v
        # star
        sy = self.top - 0.3
        pulse = 0.75 + 0.25 * math.sin(t * 5)
        for idx, c, row, X, Y in g.pts:
            d = math.sqrt(X * X + (Y - sy) ** 2)
            if d < 3.2:
                k = clamp01(1.25 - d / 2.4) ** 2 * pulse
                q = buf[idx]
                q[0] = mix(q[0], 255, k); q[1] = mix(q[1], 215, k); q[2] = mix(q[2], 60, k)
        if p.snow:
            for f in self.flakes:
                f[1] += f[2] * dt
                if f[1] > g.rows: f[0], f[1] = random.randrange(g.cols), -1.0
                g.add(buf, f[0], f[1], (110, 120, 140))
        return g.out(buf, self.bri)

# --------------------------------------------------------------------------------------
# demo : plays all of them, cross-fading
# --------------------------------------------------------------------------------------
class Demo(Anim):
    DEFAULTS = dict(time=12, fade=1500)

    def __init__(self, params, cfg):
        super().__init__(params, cfg)
        self.cfg = cfg
        self.playlist = [Plasma, Face, Lava, Scroll, Aurora, Fireworks, Snow, Ripples, Tree, Spiral]
        self.i = 0
        self.cur = self.playlist[0](None, cfg)
        self.nxt = None

    def step(self, dt):
        self.t += dt
        fade = self.p.fade / 1000
        if self.nxt is None and self.t > self.p.time:
            self.i = (self.i + 1) % len(self.playlist)
            self.nxt = self.playlist[self.i](None, self.cfg)
        a = self.cur.step(dt)
        if self.nxt is None:
            return a
        k = smooth((self.t - self.p.time) / fade)
        b = self.nxt.step(dt)
        if k >= 1:
            self.cur, self.nxt, self.t = self.nxt, None, 0.0
            return b
        return [to_rgb(mix3(x, y, k)) for x, y in zip(a, b)]

ANIMATIONS_2D = {
    'plasma': Plasma,
    'lava': Lava,
    'blobs': Blobs,
    'life': Life,
    'aurora': Aurora,
    'scroll': Scroll,
    'face': Face,
    'snow': Snow,
    'fireworks': Fireworks,
    'ripples': Ripples,
    'spiral': Spiral,
    'tree': Tree,
    'demo': Demo,
}
