# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
The motifs of the fine particle effects: cuts, circles, shafts of light, feathers, skulls, drops.

``make_fx_sprites.py`` writes them next to the basic shapes (thread, spark, mist ...). The same rules hold: everything
is in the alpha channel, lines are hairlines of uneven strength, no filled discs and no star shapes, and every frame
reaches 0 at its border.
"""

from __future__ import annotations

import numpy as np
from PIL import Image, ImageDraw

from make_sprites import _axes, _fbm, _smooth, script_circle

FULL = 2.0 * np.pi


def _white(alpha):
    shade = np.ones_like(alpha)
    return np.dstack([shade, shade, shade, np.clip(alpha, 0.0, 1.0)])


def _sheet(frames, columns):
    rows = [np.concatenate(frames[i:i + columns], axis=1) for i in range(0, len(frames), columns)]
    return np.concatenate(rows, axis=0)


def _border(xx, yy, start=0.86):
    return (1.0 - _smooth(start, 0.985, np.abs(xx))) * (1.0 - _smooth(start, 0.985, np.abs(yy)))


def _blur(field, sigma):
    reach = int(3.0 * sigma) + 1
    kernel = np.exp(-0.5 * (np.arange(-reach, reach + 1) / sigma) ** 2)
    kernel /= kernel.sum()
    for axis in (0, 1):
        field = np.apply_along_axis(lambda line: np.convolve(np.pad(line, reach, mode="edge"), kernel, "valid"), axis, field)
    return field


class _Circle:
    """Draws hairlines in polar coordinates at four times the size."""

    def __init__(self, size):
        self.size = size
        self.big = size * 4
        self.picture = Image.new("L", (self.big, self.big), 0)
        self.draw = ImageDraw.Draw(self.picture)

    def point(self, radius, angle):
        half = 0.5 * self.big
        return half * (1.0 + radius * np.cos(angle)), half * (1.0 + radius * np.sin(angle))

    def line(self, points, light, thick):
        self.draw.line(points, fill=int(light), width=max(1, int(self.big * thick)), joint="curve")

    def arc(self, radius, start, end, light, thick=0.0024):
        steps = max(2, int(abs(end - start) * 60))
        self.line([self.point(radius, start + (end - start) * i / steps) for i in range(steps + 1)], light, thick)

    def broken(self, rng, radius, pieces, light, thick=0.0024, closed=(0.72, 0.94)):
        turn = rng.uniform(0.0, FULL)
        for i in range(pieces):
            self.arc(radius, turn + FULL * i / pieces, turn + FULL * (i + rng.uniform(*closed)) / pieces, light, thick)

    def finish(self, rng, glow_radius, glow=0.035, uneven=(0.45, 0.85)):
        lines = np.asarray(self.picture.resize((self.size, self.size), Image.LANCZOS), dtype=np.float32) / 255.0
        xx, yy = _axes(self.size, self.size)
        r = np.sqrt(xx * xx + yy * yy)
        haze = glow * np.exp(-((r - glow_radius) / 0.10) ** 2)
        strength = uneven[0] + uneven[1] * _fbm(rng, self.size, self.size, 5, 5, 3)
        return _white(np.clip(lines * strength + haze, 0.0, 1.0) * (1.0 - _smooth(0.95, 0.99, r)))


def slash(size=256, seed=101):
    """Four blade cuts, 2 x 2. A cut is one very bright hairline, the edge, with a wake of thinner lines inside the
    curve that break off at different lengths. It runs through the middle of the picture, from top to bottom."""
    rng = np.random.default_rng(seed)
    xx, yy = _axes(size, size)
    frames = []
    for _ in range(4):
        centre = rng.uniform(1.05, 1.5)
        half = np.arcsin(0.93 / np.hypot(centre, 0.93)) * rng.uniform(0.98, 1.08)
        shifted = xx + centre
        r = np.sqrt(shifted * shifted + yy * yy)
        along = np.arctan2(yy, shifted) / half
        taper = np.clip(1.0 - along ** 2, 0.0, 1.0)
        alpha = np.exp(-((r - centre) / (0.003 + 0.006 * taper)) ** 2) * taper ** 0.6
        alpha += 0.07 * np.exp(-((r - centre) / 0.05) ** 2) * taper
        for _ in range(26):
            depth = rng.uniform(0.012, 0.26) ** 1.15
            middle, reach = rng.uniform(-0.35, 0.35), rng.uniform(0.25, 0.85) * (1.0 - depth * 1.6)
            # The wake narrows to both tips, so its lines run together there.
            offset = r - centre + depth * taper ** 0.8
            part = np.clip(1.0 - ((along - middle) / reach) ** 2, 0.0, 1.0)
            alpha += rng.uniform(0.12, 0.50) * (1.0 - depth * 2.4) * part * np.exp(-(offset / 0.0065) ** 2)
        frames.append(_white(alpha * _border(xx, yy, 0.93)))
    return _sheet(frames, 2)


def sweep(size=1024, radius=0.80, seed=103):
    """The arc of a weapon that is swung around the body, for flat particles that spin about their middle.

    The head is on the right, the tail runs back along the circle. Seen from above the head leads when the particle
    turns with a negative angular velocity. World radius of the edge: 0.4 times the particle's size."""
    rng = np.random.default_rng(seed)
    xx, yy = _axes(size, size)
    r = np.sqrt(xx * xx + yy * yy)
    behind = np.mod(-np.arctan2(yy, xx), FULL)

    def streak(at, width, length, start=0.0):
        way = (behind - start) / length
        return np.exp(-((r - at) / width) ** 2) * _smooth(0.0, 0.03, way) * np.clip(1.0 - way, 0.0, 1.0) ** 1.4

    alpha = streak(radius, 0.0042, 3.6) + 0.45 * streak(radius - 0.013, 0.0028, 2.7)
    alpha += 0.07 * streak(radius - 0.05, 0.075, 2.4)
    for _ in range(46):
        depth = rng.uniform(0.02, 0.36) ** 1.1
        length = rng.uniform(0.6, 2.6) * (1.0 - depth)
        alpha += rng.uniform(0.08, 0.36) * (1.0 - depth * 2.0) * streak(radius - depth, rng.uniform(0.0016, 0.0032),
                                                                        length, rng.uniform(0.0, 0.7))
    return _white(alpha * (1.0 - _smooth(0.94, 0.99, r)))


def blade(width=512, height=128, seed=157):
    """The wake of a blade or a hand, for ribbon trails (not for particles): hairlines that run along the ribbon, the
    brightest in the middle, thinning out towards both ends and edges."""
    rng = np.random.default_rng(seed)
    xx, yy = _axes(width, height)

    def line(at, breadth, start, end):
        return np.exp(-((yy - at) / breadth) ** 2) * _smooth(start, start + 0.5, xx) * (1.0 - _smooth(end - 0.6, end, xx))

    alpha = line(0.0, 0.035, -1.0, 1.0) + 0.10 * line(0.0, 0.38, -0.9, 1.0)
    for _ in range(16):
        at = rng.normal(0.0, 0.36)
        start, end = rng.uniform(-1.0, -0.3), rng.uniform(0.4, 1.0)
        alpha += rng.uniform(0.15, 0.6) * max(0.0, 1.0 - abs(at)) * line(at, rng.uniform(0.018, 0.030), start, end)
    return _white(alpha * (1.0 - _smooth(0.86, 0.98, np.abs(yy))))


def holy_circle(size=1024, seed=107):
    """The circle of the holy: a rose window of thin arcs that cross each other, with a fringe of fine rays."""
    rng = np.random.default_rng(seed)
    c = _Circle(size)
    for radius, light, pieces in ((0.80, 235, 4), (0.775, 120, 7), (0.52, 190, 3), (0.26, 170, 2)):
        c.broken(rng, radius, pieces, light, 0.0022, (0.86, 0.97))
    # Tracery: equal circles around the middle whose arcs form pointed petals. Drawn between the two main rings only.
    for petals, middle, reach, light in ((12, 0.52, 0.255, 170), (12, 0.26, 0.26, 120)):
        for i in range(petals):
            angle = FULL * i / petals
            cx, cy = middle * np.cos(angle), middle * np.sin(angle)
            points = []
            for step in range(121):
                turn = FULL * step / 120
                x, y = cx + reach * np.cos(turn), cy + reach * np.sin(turn)
                points.append((0.5 * c.big * (1.0 + x), 0.5 * c.big * (1.0 + y)))
            c.line(points, light, 0.0018)
    for i in range(24):
        angle = FULL * i / 24
        x, y = c.point(0.65, angle)
        dot = c.big * (0.0042 if i % 2 else 0.0028)
        c.draw.ellipse((x - dot, y - dot, x + dot, y + dot), fill=230)
    # The fringe: rays of uneven length, each a needle.
    for i in range(144):
        angle = FULL * i / 144
        reach = (0.965 if i % 12 == 0 else 0.90 if i % 4 == 0 else 0.855) - rng.uniform(0.0, 0.02)
        half = 0.0022 if i % 12 == 0 else 0.0014
        c.draw.polygon([c.point(0.812, angle - half), c.point(0.812, angle + half), c.point(reach, angle)],
                       fill=210 if i % 12 == 0 else 130)
    return c.finish(rng, 0.8, 0.045)


def void_circle(size=1024, seed=109):
    """The circle of the shadow: scratched rather than drawn. Broken rings, a star of seven chords, thorns inwards."""
    rng = np.random.default_rng(seed)
    c = _Circle(size)
    for radius, light, pieces in ((0.90, 235, 7), (0.875, 130, 11), (0.70, 150, 5), (0.32, 190, 3), (0.13, 220, 2)):
        for _ in range(2):
            c.broken(rng, radius + rng.uniform(-0.006, 0.006), pieces, light * rng.uniform(0.5, 1.0), 0.0019, (0.45, 0.9))
    for i in range(7):
        a, b = FULL * i / 7, FULL * (i + 3) / 7
        for _ in range(3):
            # A few strokes over each other that do not quite meet.
            start, end = c.point(0.70, a + rng.uniform(-0.008, 0.008)), c.point(0.70, b + rng.uniform(-0.008, 0.008))
            cut = rng.uniform(0.0, 0.16)
            tip = (start[0] + (end[0] - start[0]) * (1.0 - cut), start[1] + (end[1] - start[1]) * (1.0 - cut))
            c.line([start, tip], rng.uniform(40, 135), 0.0012)
    # Thorns grow in thickets with bare stretches between them. Even spacing would look like a clock face.
    thickets = [(FULL * i / 9 + rng.uniform(-0.2, 0.2), rng.uniform(0.05, 0.16)) for i in range(9)]
    for i in range(72):
        middle, width = thickets[i % 9]
        angle = middle + rng.normal(0.0, width)
        reach = rng.uniform(0.10, 0.20) if i < 9 else rng.uniform(0.02, 0.08)
        half = 0.012 if i < 9 else rng.uniform(0.003, 0.007)
        c.draw.polygon([c.point(0.873, angle - half), c.point(0.873, angle + half),
                        c.point(0.873 - reach, angle + rng.uniform(-0.05, 0.05))], fill=int(rng.uniform(110, 230)))
    # Scratched signs between the star and the thorns.
    for i in range(21):
        middle = FULL * (i + 0.5) / 21
        for _ in range(3):
            c.line([c.point(rng.uniform(0.48, 0.66), middle + rng.uniform(-0.05, 0.05)) for _ in range(2)],
                   rng.uniform(90, 200), 0.0013)
    return c.finish(rng, 0.88, 0.04, (0.25, 1.15))


def mark(size=512, seed=113):
    """The hunter's mark: a broken ring, four needles that point inwards, and graduation marks."""
    rng = np.random.default_rng(seed)
    c = _Circle(size)
    for radius, light, thick in ((0.78, 235, 0.0045), (0.72, 120, 0.0025), (0.30, 200, 0.0035)):
        for i in range(4):
            c.arc(radius, FULL * i / 4 + 0.16, FULL * (i + 1) / 4 - 0.16, light, thick)
    for i in range(4):
        angle = FULL * i / 4
        c.draw.polygon([c.point(0.94, angle - 0.018), c.point(0.94, angle + 0.018), c.point(0.42, angle)], fill=245)
    for i in range(48):
        angle = FULL * i / 48
        if i % 12:
            c.line([c.point(0.72, angle), c.point(0.69 if i % 4 else 0.66, angle)], 130, 0.0025)
    x, y = c.point(0.0, 0.0)
    dot = c.big * 0.010
    c.draw.ellipse((x - dot, y - dot, x + dot, y + dot), fill=255)
    return c.finish(rng, 0.76, 0.03, (0.65, 0.55))


def script(size=1024, seed=41):
    """Two lines of handwriting in a circle, in ink of uneven strength."""
    rng = np.random.default_rng(seed)
    writing = script_circle(size, seed, 0.5)[..., 3]
    return _white(writing * (0.35 + 0.95 * _fbm(rng, size, size, 9, 9, 4)))


def shaft(width=128, height=256, seed=127):
    """A shaft of light for stretched particles: many soft fibres, no edge at the sides and none at the ends."""
    rng = np.random.default_rng(seed)
    xx, yy = _axes(width, height)
    fibres = np.zeros((height, width))
    for _ in range(18):
        centre, thick = rng.uniform(-0.6, 0.6), rng.uniform(0.012, 0.09)
        start, end = rng.uniform(-1.0, -0.2), rng.uniform(0.2, 1.0)
        reach = _smooth(start, start + 0.9, yy) * (1.0 - _smooth(end - 0.7, end, yy))
        fibres += rng.uniform(0.12, 0.5) * np.exp(-((xx - centre) / thick) ** 2) * reach
    body = np.exp(-(xx / 0.40) ** 2)
    ends = _smooth(-1.0, 0.25, yy) * (1.0 - _smooth(0.35, 1.0, yy))
    return _white(body * (0.12 + 0.75 * np.clip(fibres, 0.0, 1.1)) * ends * (1.0 - _smooth(0.75, 0.98, np.abs(xx))))


def glare(size=256, seed=131):
    """Glare around a flash: many hairline rays of random length and strength. Nothing in it is symmetrical, or it
    would be a star."""
    rng = np.random.default_rng(seed)
    xx, yy = _axes(size, size)
    r = np.sqrt(xx * xx + yy * yy)
    theta = np.arctan2(yy, xx)
    alpha = 0.9 * np.exp(-(r / 0.05) ** 2) + 0.12 * np.exp(-(r / 0.22) ** 2)
    for _ in range(58):
        angle = rng.uniform(-np.pi, np.pi)
        reach = rng.uniform(0.18, 0.55) if rng.random() < 0.8 else rng.uniform(0.6, 0.95)
        across = r * np.abs(np.sin(theta - angle)) + 9.0 * (np.cos(theta - angle) < 0.0)
        way = np.clip(1.0 - r / reach, 0.0, 1.0)
        alpha += rng.uniform(0.15, 0.6) * way ** 1.7 * np.exp(-(across / (0.0035 + 0.005 * way)) ** 2)
    return _white(alpha * (1.0 - _smooth(0.9, 0.99, r)))


def feather(size=128, seed=137):
    """Four feathers, 2 x 2: a thin quill with single barbs that split here and there."""
    rng = np.random.default_rng(seed)
    big = size * 4
    frames = []
    for _ in range(4):
        picture = Image.new("L", (big, big), 0)
        draw = ImageDraw.Draw(picture)
        bend, width = rng.uniform(-0.16, 0.16), rng.uniform(0.24, 0.32)

        def spine(t):
            return bend * np.sin(np.pi * t) + 0.5 * bend * t, 0.92 - 1.84 * t

        def pixel(x, y):
            return (0.5 + 0.5 * x) * big, (0.5 + 0.5 * y) * big

        gaps = rng.uniform(0.25, 0.95, 3)
        for t in np.linspace(0.14, 0.985, 90):
            x, y = spine(t)
            for sign in (-1.0, 1.0):
                if np.any(np.abs(gaps - t - 0.02 * sign) < 0.010):
                    continue
                reach = width * np.sin(np.pi * min(1.0, t * 0.93 + 0.03)) ** 0.6 * rng.uniform(0.86, 1.05)
                tip = (x + sign * reach, y - reach * (0.75 + 0.55 * t))
                middle = (x + sign * reach * 0.6, y - reach * 0.32)
                draw.line([pixel(x, y), pixel(*middle), pixel(*tip)], fill=int(rng.uniform(90, 190)),
                          width=max(1, int(big * 0.007)), joint="curve")
        draw.line([pixel(*spine(t)) for t in np.linspace(0.0, 0.97, 30)], fill=255, width=int(big * 0.010), joint="curve")
        frames.append(_white(np.asarray(picture.resize((size, size), Image.LANCZOS), dtype=np.float32) / 255.0))
    return _sheet(frames, 2)


def skull(size=256, seed=139):
    """A skull made of vapour: an even haze in which sockets, nose and teeth stay dark. A relief gives it a little shape,
    without highlights that would make it shine like plastic. Outline and jaw fray into wisps."""
    rng = np.random.default_rng(seed)
    big = size * 2
    xx, yy = _axes(big, big)
    x, y = np.abs(xx) * 1.12, -yy * 1.06

    def lump(cx, cy, rx, ry, depth):
        return depth * np.sqrt(np.clip(1.0 - ((x - cx) / rx) ** 2 - ((y - cy) / ry) ** 2, 0.0, 1.0))

    def pit(cx, cy, rx, ry, power=2.0):
        return np.exp(-(np.clip(((x - cx) / rx) ** 2 + ((y - cy) / ry) ** 2, 0.0, 30.0) ** (power * 0.5)))

    relief = np.zeros_like(x)
    for part in (lump(0.0, 0.30, 0.60, 0.56, 0.62), lump(0.0, 0.02, 0.47, 0.40, 0.56), lump(0.33, -0.10, 0.15, 0.10, 0.44),
                 lump(0.0, -0.26, 0.27, 0.26, 0.60), lump(0.0, -0.60, 0.30, 0.20, 0.52), lump(0.27, -0.44, 0.09, 0.26, 0.36)):
        # Smooth union: the parts grow into each other.
        relief = np.log(np.exp(14.0 * relief) + np.exp(14.0 * part)) / 14.0
    relief -= np.log(2.0) * 0.02
    solid = _smooth(0.24, 0.32, relief)
    relief += 0.10 * pit(0.21, 0.135, 0.20, 0.055)                              # brow
    socket = pit(0.215 - 0.05 * (y - 0.0), -0.005, 0.135, 0.125, 5.0)
    nose = pit(0.035, -0.235 - 0.25 * x, 0.045, 0.085, 4.0)
    relief -= 0.42 * socket + 0.34 * nose + 0.16 * pit(0.50, 0.10, 0.10, 0.20) + 0.14 * pit(0.33, -0.33, 0.09, 0.12)
    teeth = _smooth(0.24, 0.19, x) * np.exp(-((y + 0.455) / 0.075) ** 4)
    relief += teeth * (0.035 * np.abs(np.cos(x * 44.0)) - 0.05 * np.exp(-((y + 0.455) / 0.010) ** 2))
    relief = _blur(relief, big * 0.004)

    dy, dx = np.gradient(_blur(relief, big * 0.012), 2.0 / big)
    steep = 1.0 / np.sqrt(1.0 + dx * dx + dy * dy)
    from_above = np.clip(0.5 + 0.5 * dy * steep, 0.0, 1.0)
    rim = np.clip(1.0 - steep, 0.0, 1.0) ** 1.2
    light = (0.20 + 0.42 * from_above + 0.22 * rim) * (1.0 - 0.97 * np.clip(socket * 1.4, 0.0, 1.0)) * (1.0 - 0.92 * nose)
    light *= 1.0 - 0.55 * teeth * np.abs(np.sin(x * 44.0)) ** 6 - 0.6 * teeth * np.exp(-((y + 0.455) / 0.012) ** 2)

    # Vapour: holes and strands in the haze, more of them towards the outline.
    strands = _smooth(0.25, 0.78, _fbm(rng, big, big, 9, 4, 4))
    torn = _smooth(0.30, 0.62, _fbm(rng, big, big, 5, 5, 4) + 0.75 * _smooth(0.24, 0.62, relief))
    fray = _smooth(0.42, 0.80, yy)
    tails = np.exp(-(xx / 0.24) ** 2) * strands ** 2 * _smooth(0.50, 0.72, yy) * 0.30
    alpha = _blur(solid * light * torn, big * 0.0045) * (0.55 + 0.6 * strands) * (1.0 - 0.9 * fray) + tails
    alpha = np.clip(alpha * _border(xx, yy, 0.72) * 1.15, 0.0, 1.0)
    return _white(np.asarray(Image.fromarray(alpha.astype(np.float32)).resize((size, size), Image.LANCZOS)))


def drop(size=64):
    """A drop of liquid: a small body with a clear edge and a dimple of light."""
    xx, yy = _axes(size, size)
    r = np.sqrt((xx * 1.15) ** 2 + yy ** 2)
    light = np.exp(-(((xx + 0.14) / 0.14) ** 2 + ((yy + 0.16) / 0.12) ** 2))
    return _white((1.0 - _smooth(0.36, 0.52, r)) * (0.72 + 0.28 * light))


def bubble(size=128, seed=149):
    """A bubble: a thin bright skin of uneven strength, almost nothing inside, one curved reflection."""
    rng = np.random.default_rng(seed)
    xx, yy = _axes(size, size)
    r = np.sqrt(xx * xx + yy * yy)
    theta = np.arctan2(yy, xx)
    skin = np.exp(-((r - 0.70) / 0.028) ** 2) * (0.40 + 0.60 * np.clip(0.5 - 0.5 * np.sin(theta), 0.0, 1.0))
    inside = 0.10 * (r < 0.70) * (r / 0.70) ** 4
    reflection = 0.85 * np.exp(-((r - 0.50) / 0.035) ** 2) * np.exp(-((theta + 2.2) / 0.38) ** 2)
    return _white((skin + inside + reflection) * (0.75 + 0.4 * _fbm(rng, size, size, 4, 4, 2)) * (1.0 - _smooth(0.85, 0.98, r)))


def smoke(size=256, seed=167):
    """Four clouds of smoke or dust, 2 x 2: broad and soft, combed along the x axis and frayed at the ends. The strands of the mist
    are too thin for something dark, they look like feathers against a bright ground."""
    rng = np.random.default_rng(seed)
    frames = []
    for _ in range(4):
        xx, yy = _axes(size, size)
        bend = _fbm(rng, size, size, 2, 2, 2) - 0.5
        warp = _fbm(rng, size, size, 4, 4, 3) - 0.5
        rows = (np.arange(size)[:, None] + (bend * 0.6 + warp * 0.2) * size) % size
        lower = np.floor(rows).astype(int)
        part = rows - lower
        columns = np.arange(size)[None, :].repeat(size, axis=0)
        strands = _fbm(rng, size, size, 2, 6, 4)
        drawn = _smooth(0.2, 0.8, strands[lower, columns] * (1.0 - part) + strands[(lower + 1) % size, columns] * part)
        r = np.sqrt((xx * 1.02 + warp * 0.55) ** 2 + (yy * 1.25 + bend * 0.8 + warp * 0.6) ** 2)
        body = np.exp(-(r / 0.50) ** 2.6)
        frames.append(_white(body * _border(xx, yy, 0.6) * (0.30 + 0.46 * drawn)))
    return _sheet(frames, 2)


def leaf(size=128, seed=151):
    """Four leaves, 2 x 2, with a vein and side veins."""
    rng = np.random.default_rng(seed)
    big = size * 4
    frames = []
    for _ in range(4):
        width, bend = rng.uniform(0.26, 0.40), rng.uniform(-0.18, 0.18)
        shape, veins = Image.new("L", (big, big), 0), Image.new("L", (big, big), 0)

        def pixel(x, y):
            return (0.5 + 0.5 * x) * big, (0.5 + 0.5 * y) * big

        def spine(t):
            return bend * np.sin(np.pi * t), 0.85 - 1.70 * t

        ways = np.linspace(0.12, 1.0, 40)
        sides = [[(spine(t)[0] + sign * width * np.sin(np.pi * ((t - 0.12) / 0.88) ** 0.75)
                   * (1.0 + 0.10 * np.sin(t * 40.0)), spine(t)[1]) for t in ways] for sign in (-1.0, 1.0)]
        ImageDraw.Draw(shape).polygon([pixel(*p) for p in sides[0] + sides[1][::-1]], fill=205)
        draw = ImageDraw.Draw(veins)
        draw.line([pixel(*spine(t)) for t in np.linspace(0.0, 0.97, 30)], fill=255, width=int(big * 0.016))
        for t in np.linspace(0.25, 0.82, 6):
            x, y = spine(t)
            for sign in (-1.0, 1.0):
                draw.line([pixel(x, y), pixel(x + sign * width * 0.75 * np.sin(np.pi * t), y - 0.20)], fill=150,
                          width=int(big * 0.008))
        body = np.asarray(shape.resize((size, size), Image.LANCZOS), dtype=np.float32) / 255.0
        lines = np.asarray(veins.resize((size, size), Image.LANCZOS), dtype=np.float32) / 255.0
        frames.append(_white(np.clip(body + 0.35 * lines, 0.0, 1.0)))
    return _sheet(frames, 2)


SPRITES = {
    "T_FX_Slash": slash,
    "T_FX_Sweep": sweep,
    "T_FX_Blade": blade,
    "T_FX_HolyCircle": holy_circle,
    "T_FX_VoidCircle": void_circle,
    "T_FX_Mark": mark,
    "T_FX_Script": script,
    "T_FX_Shaft": shaft,
    "T_FX_Glare": glare,
    "T_FX_Feather": feather,
    "T_FX_Skull": skull,
    "T_FX_Drop": drop,
    "T_FX_Bubble": bubble,
    "T_FX_Leaf": leaf,
    "T_FX_Smoke": smoke,
}
