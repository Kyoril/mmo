# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Draws the sprites of the fine particle effects into ``data/client/Particles/FX``.

    python tools/particle_gen/make_fx_sprites.py [T_FX_Mist ...] [--keep-png]

They belong to the glow material (make_fx_material.py). What sets them apart from the ones in make_sprites.py: the
bright part is a small share of the picture and the rest falls off steeply, so a particle reads as a point, a thread
or a splinter of light. The glow around it comes from the renderer's bloom, not from a painted halo.

Colour channels scale the brightness of the light, alpha is the coverage. Every frame reaches 0 at its border.
"""

from __future__ import annotations

import os
import subprocess
import sys

import numpy as np
from PIL import Image, ImageDraw

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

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


def ring(size=512, seed=43):
    """A thin, uneven front of frost with fine streaks that trail towards the middle."""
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

    radius = 0.80 + 0.05 * (around(5, 3) - 0.5)
    strength = np.clip(0.2 + 1.3 * around(8, 3), 0.0, 1.0)
    front = np.exp(-((r - radius) / 0.009) ** 2) * strength
    glow = 0.10 * np.exp(-((r - radius) / 0.05) ** 2)
    streaks = np.clip((around(40, 3) - 0.45) / 0.35, 0.0, 1.0) ** 1.5
    inside = np.clip((radius - r) / 0.34, 0.0, 1.0)
    tail = streaks * (1.0 - inside) ** 2.2 * (r < radius) * 0.30
    return _white((front + glow + tail) * (1.0 - _smooth(0.93, 0.99, r)))


SPRITES = {
    "T_FX_Thread": thread,
    "T_FX_Veil": veil,
    "T_FX_Splinter": splinter,
    "T_FX_Spark": spark,
    "T_FX_Mist": mist,
    "T_FX_Ring": ring,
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
