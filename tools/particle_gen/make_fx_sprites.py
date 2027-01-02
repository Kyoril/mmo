# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Draws the sprites of the fine particle effects into ``data/client/Particles/FX``.

    python tools/particle_gen/make_fx_sprites.py [T_FX_Mist ...] [--keep-png]

They belong to the glow material (make_fx_material.py). What sets them apart from the ones in make_sprites.py: the
bright part is a small share of the picture and the rest falls off steeply, so a particle reads as a point, a thread
or a splinter of light. The glow around it comes from the renderer's bloom, not from a painted halo.

Everything is in the alpha channel: it is the shape and the brightness of the light at once, so facets and fibres go
there too. The glow material ignores the colour channels. Every frame reaches 0 at its border.
"""

from __future__ import annotations

import os
import subprocess
import sys

import numpy as np
from PIL import Image, ImageDraw

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import fx_shapes  # noqa: E402
from make_sprites import IMPORTER, _axes, _fbm, _smooth  # noqa: E402

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
OUT_DIR = os.path.join(ROOT, "data", "client", "Particles", "FX")


def _white(alpha, shade=None):
    shade = np.ones_like(alpha) if shade is None else np.clip(shade, 0.0, 1.0)
    return np.dstack([shade, shade, shade, np.clip(alpha, 0.0, 1.0)])


def _sheet(frames, columns):
    rows = [np.concatenate(frames[i:i + columns], axis=1) for i in range(0, len(frames), columns)]
    return np.concatenate(rows, axis=0)


def thread(width=64, height=256, seed=5):
    """A trail: across the picture the ribbon's width, down the picture its length with the head at the top.

    A bright line of uneven strength in a faint halo. The engine narrows and fades the ribbon towards its end.
    """
    rng = np.random.default_rng(seed)
    xx, yy = _axes(width, height)
    strength = 0.55 + 0.75 * _fbm(rng, width, height, 2, 9, 2)[:, width // 2][:, None]
    line = np.exp(-(xx / 0.15) ** 2) * strength
    halo = 0.16 * np.exp(-(xx / 0.42) ** 2)
    head = _smooth(-1.0, -0.94, yy)
    edge = 1.0 - _smooth(0.75, 0.98, np.abs(xx))
    return _white((line + halo) * head * edge)


def veil(width=128, height=256, seed=9):
    """A wide trail of many faint fibres, for the haze that threads pull along."""
    rng = np.random.default_rng(seed)
    xx, yy = _axes(width, height)
    fibres = np.zeros((height, width))
    for _ in range(16):
        centre = rng.uniform(-0.62, 0.62)
        sway = 0.10 * np.sin(yy * rng.uniform(1.0, 3.5) + rng.uniform(0.0, 6.3))
        fibres += rng.uniform(0.2, 0.6) * np.exp(-((xx - centre - sway) / rng.uniform(0.05, 0.14)) ** 2)
    body = np.exp(-(xx / 0.42) ** 2)
    alpha = body * (0.10 + 0.42 * np.clip(fibres, 0.0, 1.2))
    return _white(alpha * _smooth(-1.0, -0.7, yy) * (1.0 - _smooth(0.8, 0.98, np.abs(xx))))


def splinter(size=128, seed=17):
    """Four ice splinters, 2 x 2. Each is a pointed plate of a few facets of different brightness."""
    rng = np.random.default_rng(seed)
    scale = 4
    big = size * scale
    frames = []
    for _ in range(4):
        # A long, uneven kite: two tips, two to three corners per side.
        def side(sign):
            heights = np.sort(rng.uniform(-0.55, 0.55, rng.integers(2, 4)))
            return [(sign * rng.uniform(0.22, 0.52) * (1.0 - 0.75 * abs(h)), h) for h in heights]

        top = (rng.uniform(-0.10, 0.10), -0.92)
        bottom = (rng.uniform(-0.18, 0.18), 0.92)
        outline = [top] + side(1.0) + [bottom] + side(-1.0)[::-1]
        ridge = [(rng.uniform(-0.08, 0.08), rng.uniform(-0.45, -0.1)), (rng.uniform(-0.10, 0.10), rng.uniform(0.1, 0.5))]

        def pixel(point):
            return (0.5 + 0.5 * point[0]) * big, (0.5 + 0.5 * point[1]) * big

        shape = Image.new("L", (big, big), 0)
        ImageDraw.Draw(shape).polygon([pixel(p) for p in outline], fill=255)
        shade = Image.new("L", (big, big), 60)
        draw = ImageDraw.Draw(shade)
        for i, corner in enumerate(outline):
            following = outline[(i + 1) % len(outline)]
            middle = ridge[0] if (corner[1] + following[1]) < 0.0 else ridge[1]
            draw.polygon([pixel(corner), pixel(following), pixel(middle)], fill=int(rng.uniform(45, 190)))
        for i, corner in enumerate(outline):
            # Edges catch the light unevenly. An outline of one strength would look drawn.
            draw.line([pixel(corner), pixel(outline[(i + 1) % len(outline)])], fill=int(rng.uniform(110, 255)),
                      width=int(big * rng.uniform(0.012, 0.030)))
        draw.line([pixel(top), pixel(ridge[0]), pixel(ridge[1]), pixel(bottom)], fill=210, width=int(big * 0.012))

        alpha = np.asarray(shape.resize((size, size), Image.LANCZOS), dtype=np.float32) / 255.0
        facets = np.asarray(shade.resize((size, size), Image.LANCZOS), dtype=np.float32) / 255.0
        # Thin parts let more of the background through than edges and ridges.
        frames.append(_white(alpha * (0.35 + 0.65 * facets), facets))
    return _sheet(frames, 2)


def spark(size=64):
    """A point of light: a hot middle, then a steep fall."""
    xx, yy = _axes(size, size)
    r = np.sqrt(xx * xx + yy * yy)
    alpha = np.exp(-(r / 0.16) ** 2) + 0.22 * np.exp(-(r / 0.38) ** 2)
    return _white(alpha * (1.0 - _smooth(0.7, 0.98, r)))


def mist(size=256, seed=31):
    """Four wisps of mist, 2 x 2: long, soft veils along the x axis that fray at the ends."""
    rng = np.random.default_rng(seed)
    frames = []
    for _ in range(4):
        xx, yy = _axes(size, size)
        bend = _fbm(rng, size, size, 2, 2, 2) - 0.5
        warp = _fbm(rng, size, size, 4, 4, 3) - 0.5
        # Noise that is much finer across than along, bent by broader noise, gives combed-out strands.
        rows = (np.arange(size)[:, None] + (bend * 0.75 + warp * 0.14) * size) % size
        lower = np.floor(rows).astype(int)
        part = rows - lower
        columns = np.arange(size)[None, :].repeat(size, axis=0)
        strands = _fbm(rng, size, size, 2, 9, 4)
        drawn = strands[lower, columns] * (1.0 - part) + strands[(lower + 1) % size, columns] * part
        drawn = _smooth(0.32, 0.78, drawn)

        # The outline is torn by the same bend, so that no two frames share a shape and none is round.
        r = np.sqrt((xx * 0.95 + warp * 0.5) ** 2 + (yy * 1.45 + bend * 1.3 + warp * 0.5) ** 2)
        body = np.exp(-(r / 0.46) ** 2)
        border = (1.0 - _smooth(0.6, 0.97, np.abs(xx))) * (1.0 - _smooth(0.6, 0.97, np.abs(yy)))
        frames.append(_white(body * border * (0.16 + 0.8 * drawn)))
    return _sheet(frames, 2)


def flame(size=256, seed=61):
    """Four tongues of flame, 2 x 2, tip at the top: a few licks of different height that share a root."""
    rng = np.random.default_rng(seed)
    frames = []
    for _ in range(4):
        xx, yy = _axes(size, size)
        height = np.clip(0.5 - 0.5 * yy, 0.0, 1.0)
        sway = (_fbm(rng, size, size, 2, 2, 2) - 0.5) * 1.5 * height
        curl = (_fbm(rng, size, size, 5, 5, 5) - 0.5) * 0.75 * (0.25 + height)
        bent = xx + sway + curl

        body = np.zeros((size, size))
        for lick in range(3):
            tip = 0.95 if lick == 0 else rng.uniform(0.5, 0.78)
            centre = 0.0 if lick == 0 else (-1.0 if lick == 1 else 1.0) * rng.uniform(0.16, 0.30)
            along = np.clip((height - 0.05) / (tip - 0.05), 0.0, 1.0)
            width = 0.40 * (0.55 if lick else 1.0) * (along + 0.03) ** 0.4 * (1.0 - along) ** 0.95 * 1.9
            across = np.abs(bent - centre * (0.4 + along)) / np.maximum(width, 1e-3)
            body = np.maximum(body, (1.0 - _smooth(0.05, 1.0, across)) * (height > 0.05) * (along < 1.0))

        # Fibres along the flame, bent like its outline. Dark gaps between them keep it from looking like a leaf.
        columns = ((bent * 0.5 + 0.5) * size) % size
        left = np.floor(columns).astype(int)
        part = columns - left
        rows = np.arange(size)[:, None].repeat(size, axis=1)
        noise = _fbm(rng, size, size, 17, 3, 4)
        fibres = noise[rows, left] * (1.0 - part) + noise[rows, (left + 1) % size] * part
        fibres = _smooth(0.34, 0.70, fibres)
        frames.append(_white(body ** 1.4 * (0.08 + 0.95 * fibres) * _smooth(0.05, 0.28, height)
                             * (1.0 - _smooth(0.8, 0.98, np.abs(xx)))))
    return _sheet(frames, 2)


def halo(size=128):
    """Light in the air around something bright. Falls off like real glare: steep at first, then very long, so that
    it has neither a middle of its own nor an edge."""
    xx, yy = _axes(size, size)
    r = np.sqrt(xx * xx + yy * yy)
    tail = 1.0 / (1.0 + (1.0 / 0.13) ** 2)
    return _white((1.0 / (1.0 + (r / 0.13) ** 2) - tail) * (1.0 - _smooth(0.55, 1.0, r)))


def spike(width=128, height=256, seed=23):
    """Four clusters of ice spikes side by side. They stand on the middle of the picture, where a particle has its
    position, so they grow out of the ground. Their feet fade out."""
    rng = np.random.default_rng(seed)
    scale = 4
    wide, tall = width * scale, height * scale
    frames = []
    for _ in range(4):
        alpha = np.zeros((height, width))
        facets = np.zeros((height, width))
        spikes = [(0.0, rng.uniform(-4.0, 4.0), rng.uniform(0.86, 0.96), rng.uniform(0.13, 0.17))]
        for sign in (-1.0, 1.0):
            for lean in (rng.uniform(9.0, 16.0), rng.uniform(20.0, 30.0)):
                spikes.append((sign * rng.uniform(0.08, 0.26), sign * lean, rng.uniform(0.30, 0.72),
                               rng.uniform(0.07, 0.12)))
        for foot, lean, length, half in sorted(spikes, key=lambda entry: entry[2]):
            lean = np.radians(lean)

            def pixel(along, across):
                # A picture is twice as high as it is wide, so lengths across it count double.
                x = foot + 2.0 * along * np.sin(lean) + across * np.cos(lean)
                y = -along * np.cos(lean) + 0.5 * across * np.sin(lean)
                return (0.5 + 0.5 * x) * wide, (0.5 + 0.5 * y) * tall

            shoulder = length * rng.uniform(0.34, 0.56)
            ridge = half * rng.uniform(-0.35, 0.35)
            left, right = (pixel(0.0, -half * 0.8), pixel(shoulder, -half)), (pixel(0.0, half * 0.8), pixel(shoulder * 0.93, half))
            tip, foot_ridge, bend = pixel(length, ridge * 0.6), pixel(0.0, ridge), pixel(shoulder * 0.86, ridge)
            shape = Image.new("L", (wide, tall), 0)
            ImageDraw.Draw(shape).polygon([left[0], left[1], tip, right[1], right[0]], fill=255)
            shade = Image.new("L", (wide, tall), 0)
            draw = ImageDraw.Draw(shade)
            bright, dark = rng.uniform(95, 130), rng.uniform(28, 45)
            draw.polygon([left[0], left[1], bend, foot_ridge], fill=int(bright))
            draw.polygon([right[0], right[1], bend, foot_ridge], fill=int(dark))
            draw.polygon([left[1], tip, bend], fill=int(rng.uniform(165, 215)))
            draw.polygon([right[1], tip, bend], fill=int(rng.uniform(70, 105)))
            for line, light, thick in (((left[0], left[1], tip), 235, 0.012), ((foot_ridge, bend, tip), 190, 0.008),
                                       ((right[0], right[1], tip), 130, 0.008)):
                draw.line(line, fill=light, width=max(1, int(wide * thick)))
            cover = np.asarray(shape.resize((width, height), Image.LANCZOS), dtype=np.float32) / 255.0
            face = np.asarray(shade.resize((width, height), Image.LANCZOS), dtype=np.float32) / 255.0
            facets = facets * (1.0 - cover) + face * cover
            alpha = np.maximum(alpha, cover)
        xx, yy = _axes(width, height)
        # Clouded ice: trapped air makes the inside uneven, and the foot disappears in the cold on the ground.
        clouds = 0.65 + 0.7 * _fbm(rng, width, height, 5, 10, 3)
        frames.append(_white(alpha * np.clip(0.08 + 1.15 * facets * clouds, 0.0, 1.0) * _smooth(0.0, 0.45, -yy)
                             * (1.0 - _smooth(0.9, 0.99, np.abs(xx))), np.clip(facets * clouds, 0.0, 1.0)))
    return _sheet(frames, 4)


def ring(size=1024, seed=43):
    """A front of frost or force: hairlines that run beside each other, break off and start again, with fine
    feathers behind and in front of them."""
    rng = np.random.default_rng(seed)
    xx, yy = _axes(size, size)
    r = np.sqrt(xx * xx + yy * yy)
    theta = np.arctan2(yy, xx)

    def around(cells, octaves):
        """Noise along the circle without a seam."""
        noise = _fbm(rng, size, size, cells, cells, octaves)
        u = ((np.cos(theta) * 0.45 + 0.5) * (size - 1)).astype(int)
        v = ((np.sin(theta) * 0.45 + 0.5) * (size - 1)).astype(int)
        return noise[v, u]

    middle = 0.80 + 0.035 * (around(5, 3) - 0.5)
    lines = np.zeros((size, size))
    for shift, width, strength in ((0.0, 0.0032, 1.0), (-0.016, 0.0022, 0.65), (-0.034, 0.0020, 0.45),
                                   (0.012, 0.0018, 0.5)):
        radius = middle + shift + 0.016 * (around(9, 3) - 0.5)
        arcs = _smooth(0.38, 0.66, around(7, 2))
        lines += strength * arcs * np.exp(-((r - radius) / width) ** 2)
    glow = 0.05 * np.exp(-((r - middle) / 0.045) ** 2)
    # Each feather is a needle: a fixed width on the picture that narrows towards its tip.
    tail = np.zeros((size, size))
    groups = _smooth(0.35, 0.65, around(7, 2))
    for _ in range(420):
        angle = rng.uniform(-np.pi, np.pi)
        inwards = rng.random() < 0.8
        reach = rng.uniform(0.03, 0.10 if rng.random() < 0.7 else 0.24) if inwards else rng.uniform(0.02, 0.06)
        across = xx * -np.sin(angle) + yy * np.cos(angle)
        along = xx * np.cos(angle) + yy * np.sin(angle)
        way = ((middle - along) if inwards else (along - middle)) / reach
        inside = (way > 0.0) & (way < 1.0) & (along > 0.0)
        width = 0.0035 * (1.05 - np.clip(way, 0.0, 1.0))
        tail += inside * rng.uniform(0.10, 0.42) * np.exp(-(across / width) ** 2) * (1.0 - np.clip(way, 0.0, 1.0)) ** 1.2
    tail = np.clip(tail, 0.0, 0.6) * (0.25 + 0.75 * groups)
    return _white((lines + glow + tail) * (1.0 - _smooth(0.93, 0.99, r)) * _smooth(0.2, 0.4, r))


def sigil(size=512, seed=77):
    """An arcane circle of hairlines: broken rings, graduation marks and small runes of straight strokes between them."""
    rng = np.random.default_rng(seed)
    scale = 4
    big = size * scale
    picture = Image.new("L", (big, big), 0)
    draw = ImageDraw.Draw(picture)

    def point(radius, angle):
        return 0.5 * big * (1.0 + radius * np.cos(angle)), 0.5 * big * (1.0 + radius * np.sin(angle))

    def arc(radius, start, end, light, thick=0.0024):
        steps = max(2, int(abs(end - start) * 60))
        draw.line([point(radius, start + (end - start) * i / steps) for i in range(steps + 1)], fill=light,
                  width=max(1, int(big * thick)), joint="curve")

    full = 2.0 * np.pi
    for radius, light, pieces in ((0.93, 235, 5), (0.895, 120, 9), (0.70, 200, 4), (0.42, 150, 3)):
        turn = rng.uniform(0.0, full)
        for i in range(pieces):
            arc(radius, turn + full * i / pieces, turn + full * (i + rng.uniform(0.72, 0.94)) / pieces, light)
    for i in range(72):
        angle = full * i / 72
        draw.line([point(0.895, angle), point(0.868 if i % 6 else 0.84, angle)], fill=90 if i % 6 else 190,
                  width=int(big * 0.002))
    # Runes: a few strokes between the corners of a small grid.
    for i in range(14):
        middle, half = full * i / 14, 0.052
        corners = [(0.735 + 0.03 * row, middle + half * column) for row in range(4) for column in (-1.0, 0.0, 1.0)]
        chosen = rng.permutation(len(corners))[:5]
        draw.line([point(*corners[c]) for c in chosen], fill=215, width=int(big * 0.0028), joint="curve")
    # Long chords inside that never meet in the middle.
    for i in range(7):
        a, b = full * i / 7, full * (i + 3) / 7
        draw.line([point(0.70, a), point(0.70, b)], fill=70, width=int(big * 0.0018))
    lines = np.asarray(picture.resize((size, size), Image.LANCZOS), dtype=np.float32) / 255.0
    xx, yy = _axes(size, size)
    r = np.sqrt(xx * xx + yy * yy)
    glow = 0.035 * np.exp(-((r - 0.8) / 0.10) ** 2)
    uneven = 0.45 + 0.85 * _fbm(rng, size, size, 5, 5, 3)
    return _white(np.clip(lines * uneven + glow, 0.0, 1.0) * (1.0 - _smooth(0.95, 0.99, r)))


def storm_arc():
    """Four redraws of a forked discharge. The centre stays pinned to the feather."""
    from PIL import ImageFilter

    frames = []
    rng = np.random.default_rng(232)
    for frame in range(4):
        ink = Image.new("L", (1024, 1024))
        draw = ImageDraw.Draw(ink)
        for side in (-1, 1):
            def bolt(start, end, spread, levels):
                if not levels:
                    return [start, end]
                mid = (start + end) / 2 + rng.uniform(-spread, spread, 2)
                return (bolt(start, mid, spread * .49, levels - 1)[:-1]
                        + bolt(mid, end, spread * .49, levels - 1))

            end = np.array([512 + side * (394 - frame * 9), 512 + side * 115])
            path = bolt(np.array([512, 512]), end, 104, 5)
            for index in (6, 18):
                start = path[index]
                branch = bolt(start, start + [side * 125, (-1 if index == 6 else 1) * 142], 39, 3)
                draw.line([tuple(p) for p in branch], fill=182, width=5)
            for j, (a, b) in enumerate(zip(path, path[1:])):
                draw.line([tuple(a), tuple(b)], fill=255, width=12 - j // 4)
        core = np.asarray(ink, dtype=float)
        halo = np.asarray(ink.filter(ImageFilter.GaussianBlur(14)), dtype=float)
        alpha = Image.fromarray(np.minimum(255, core + halo * 1.15).astype("uint8"))
        frames.append(_white(np.asarray(alpha.resize((256, 256), Image.Resampling.LANCZOS)) / 255.0))
    return _sheet(frames, 2)


SPRITES = {
    "T_FX_StormArc": storm_arc,
    "T_FX_Thread": thread,
    "T_FX_Veil": veil,
    "T_FX_Splinter": splinter,
    "T_FX_Spark": spark,
    "T_FX_Mist": mist,
    "T_FX_Ring": ring,
    "T_FX_Flame": flame,
    "T_FX_Halo": halo,
    "T_FX_Spike": spike,
    "T_FX_Sigil": sigil,
    **fx_shapes.SPRITES,
}


def main():
    keep_png = "--keep-png" in sys.argv
    wanted = [argument for argument in sys.argv[1:] if not argument.startswith("--")]
    os.makedirs(OUT_DIR, exist_ok=True)
    for name, draw in SPRITES.items():
        if wanted and name not in wanted:
            continue
        png = os.path.join(OUT_DIR, name + ".png")
        Image.fromarray((np.clip(draw(), 0.0, 1.0) * 255.0 + 0.5).astype(np.uint8), "RGBA").save(png)
        htex = os.path.join(OUT_DIR, name + ".htex")
        subprocess.run([sys.executable, IMPORTER, png, htex, "--format", "dxt5"], check=True)
        if not keep_png:
            os.remove(png)
        print("wrote %s" % htex)


if __name__ == "__main__":
    main()
