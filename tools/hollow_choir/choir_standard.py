# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""Draw the Hollow Choir standard on the Flag_Banner_02 UV layout."""
from pathlib import Path
import math
import struct
import numpy as np
from PIL import Image, ImageDraw

OUTPUT = Path(__file__).resolve().parents[2] / "data/client/Models/Dungeon/ChoirStandard.htex"


def standard():
    cloth, gold, raised = (65, 24, 44), (184, 127, 60), (224, 187, 111)
    panel = Image.new("RGB", (320, 1024), cloth)
    draw = ImageDraw.Draw(panel)

    def edge(inset, color, width):
        draw.line([(inset, 0), (inset, 762-inset//3), (160, 1018-inset*2),
                   (320-inset, 762-inset//3), (320-inset, 0)], color, width, joint="curve")

    edge(12, gold, 10)
    edge(26, raised, 2)
    edge(31, gold, 2)
    for x in (20, 300):
        for y in range(25, 751, 38):
            draw.polygon([(x, y-6), (x+4, y), (x, y+6), (x-4, y)], raised)
    for r, width in ((119, 3), (111, 6), (100, 2)):
        draw.ellipse((160-r, 352-r, 160+r, 352+r), outline=gold, width=width)
    for i in range(-2, 3):
        x = 160 + i*36
        y = 124 + abs(i)*74
        tail = 590 - abs(i)*46
        draw.polygon([(x, y-18), (x+16, y+23), (x+16, tail), (x, tail+41),
                      (x-16, tail), (x-16, y+23)], cloth)
        draw.polygon([(x, y), (x+10, y+26), (x, y+49), (x-10, y+26)], raised)
        draw.polygon([(x-9, y+53), (x, y+65), (x+9, y+53), (x+9, tail-32),
                      (x, tail), (x-9, tail-32)], gold)
        draw.line((x-5, y+70, x-5, tail-55), raised, 3)
    for side in (-1, 1):
        for i in range(4):
            x = 160 + side*(115-i*23)
            y = 499+i*40
            draw.polygon([(x, y), (x, y+43), (x-side*37, y+73)], gold)
    for y, h, w in ((77, 21, 12), (677, 62, 33), (772, 17, 9), (835, 13, 6)):
        draw.polygon([(160, y-h), (160+w, y), (160, y+h), (160-w, y)], raised)
    rng = np.random.default_rng(116)
    y, x = np.indices((1024, 320))
    weave = 1 + .045*np.cos(y*math.pi) + .043*np.cos(x*math.pi)
    folds = .86 + .15*np.sin(x*.071+y*.003) + .05*np.cos(x*.17-y*.004)
    def stain(w, h):
        return np.asarray(Image.fromarray(rng.random((h, w)).astype("f")).resize((320, 1024), Image.Resampling.BICUBIC))
    aging = np.clip(1.13 - .25*stain(13, 21) - .55*(y/1024)**3 * stain(29, 18)
                    - .65*(stain(96, 165) > .85), .23, 1)
    rgb = np.asarray(panel) * (weave*folds*aging)[:, :, None] + rng.normal(0, 7, (1024, 320, 1))
    image = Image.new('RGBA', (1024, 1024), (86, 66, 42, 255))
    image.paste(Image.fromarray(np.uint8(rgb.clip(0, 255))), (704, 0))
    return image


def save(image):
    width, height = image.size
    pixels = []
    while True:
        pixels.append(image.tobytes())
        if image.size == (1, 1):
            break
        image = image.resize((image.width//2, image.height//2), Image.Resampling.LANCZOS)
    sizes = list(map(len, pixels))
    offsets = [142 + sum(sizes[:i]) for i in range(len(sizes))]
    pad = [0] * (16-len(sizes))
    header = struct.pack("<4sIBBHH32I", b"HTEX", 0x0100, 1, 1, width, height, *offsets, *pad, *sizes, *pad)
    OUTPUT.write_bytes(header + b"".join(pixels))


if __name__ == "__main__":
    save(standard())

