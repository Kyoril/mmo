# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Builds the user interface sounds from their generated takes, see recipes/ui.py and docs/ui-sounds.md.

Writes ``data/client/Sound/Interface/UI/<name>_<variant>.wav`` for every entry of ``recipes.ui.MIXES`` and prints what
it measured. ``wire_ui_sounds.py`` then puts them into the sound catalog.

Run:  py -3.14 tools/sfx_gen/build_ui_sounds.py <folder with SoundKey_take<n>.mp3> [--out DIR] [--only NAME]
"""

from __future__ import annotations

import argparse
from functools import lru_cache
from pathlib import Path

import numpy as np

import postprocess
from recipes import ui

RATE = postprocess.RATE
OUTPUT = Path(__file__).resolve().parents[2] / "data" / "client" / "Sound" / "Interface" / "UI"
PEAK = -3.0


def band(samples, highpass, lowpass):
    """Band limit without phase shift and with gentle slopes, so that nothing sounds filtered."""
    size = len(samples) + RATE // 4
    frequency = np.fft.rfftfreq(size, 1 / RATE)
    gain = 1 / np.sqrt(1 + (highpass / np.maximum(frequency, 1)) ** 4) / np.sqrt(1 + (frequency / lowpass) ** 4)
    return np.fft.irfft(np.fft.rfft(samples, size) * gain, size)[:len(samples)].astype(np.float32)


def envelope(samples):
    return np.convolve(np.abs(samples), np.ones(132) / 132, "same")   # 3 ms


@lru_cache(maxsize=None)
def decode(path):
    return postprocess.decode_to_mono(str(path))


def shape(layer, folder):
    """Turns a take into the layer: band, pitch, start at the onset, length, fade, peak."""
    samples = postprocess.normalize_peak(decode(folder / f"{layer.sound}_take{layer.take}.mp3"), -1.0)
    samples = band(samples, layer.highpass, layer.lowpass)
    if layer.pitch != 1.0:
        samples = np.interp(np.arange(0, len(samples) - 1, layer.pitch), np.arange(len(samples)), samples).astype(np.float32)
    level = envelope(samples)
    start = max(0, int(np.flatnonzero(level > layer.onset * level.max())[0]) - int(0.004 * RATE))
    samples = samples[start:]
    if layer.length:
        samples = samples[:int(layer.length * RATE)]
    return postprocess.normalize_peak(postprocess.apply_fades(samples, RATE, 1.0, layer.tail_ms), PEAK)


def build(layers, folder):
    parts = [(int(layer.at * RATE), shape(layer, folder) * 10 ** (layer.gain_db / 20)) for layer in layers]
    out = np.zeros(max(start + len(part) for start, part in parts), np.float32)
    for start, part in parts:
        out[start:start + len(part)] += part
    # Nothing of a decay below -50 dB is worth its bytes.
    level = envelope(out)
    out = out[:np.flatnonzero(level > 10 ** (-50 / 20) * level.max())[-1] + 1]
    return postprocess.normalize_peak(postprocess.apply_fades(out, RATE, 1.0, 20.0), PEAK)


def main():
    parser = argparse.ArgumentParser(description=__doc__.strip().split("\n\n")[0])
    parser.add_argument("takes", type=Path)
    parser.add_argument("--out", type=Path, default=OUTPUT)
    parser.add_argument("--only")
    args = parser.parse_args()

    args.out.mkdir(parents=True, exist_ok=True)
    for name, variants in ui.MIXES.items():
        if args.only and args.only != name:
            continue
        for number, layers in enumerate(variants, 1):
            samples = build(layers, args.takes)
            postprocess.write_wav(str(args.out / f"{name}_{number}.wav"), samples)
            power = np.abs(np.fft.rfft(samples)) ** 2
            frequency = np.fft.rfftfreq(len(samples), 1 / RATE)
            print(f"{name:16} {number}  {len(samples) / RATE:4.2f} s  peak at {np.argmax(envelope(samples)) / RATE * 1000:4.0f} ms"
                  f"  centre {(power * frequency).sum() / power.sum():5.0f} Hz"
                  f"  small speaker {power[frequency > 300].sum() / power.sum() * 100:3.0f} %"
                  f"  rms {20 * np.log10(np.sqrt((samples ** 2).mean())):5.1f} dB")


if __name__ == "__main__":
    main()
