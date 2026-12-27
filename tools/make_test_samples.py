#!/usr/bin/env python3
"""SILO: test samples for tools/render_ui.sh (deterministic): tone.wav (a harmonic tone, 220 Hz, slow swells, some noise), tone_clean.wav (the same without noise, for listening) and
perc.wav (a 120 bpm pattern of kicks, snares and hats)."""
import sys, wave, numpy as np
d = sys.argv[1]; sr = 44100
def save(name, x):
    x = 0.7 * x / np.max(np.abs(x))
    w = wave.open("%s/%s.wav" % (d, name), "wb"); w.setnchannels(1); w.setsampwidth(2); w.setframerate(sr); w.writeframes((x * 32767).astype("<i2").tobytes()); w.close()
t = np.arange(int(sr * 4.0)) / sr; rng = np.random.default_rng(7)
f = 220 * (1 + 0.002 * np.sin(2 * np.pi * 0.3 * t))
x = sum((0.6 / k) * np.sin(2 * np.pi * k * np.cumsum(f) / sr) for k in range(1, 12)) * (0.6 + 0.4 * np.sin(2 * np.pi * 0.5 * t) ** 2)
x += 0.08 * rng.standard_normal(len(t)) * (np.sin(2 * np.pi * 1.5 * t) > 0.7)
save("tone", x)
save("tone_clean", sum((0.6 / k) * np.sin(2 * np.pi * k * np.cumsum(f) / sr) for k in range(1, 12)) * (0.6 + 0.4 * np.sin(2 * np.pi * 0.5 * t) ** 2))   # listening: no noise bursts
p = np.zeros(int(sr * 4.0))
for b in range(16):
    o = int(b * sr * 0.25)
    n = np.arange(int(sr * 0.2)); e = np.exp(-n / (sr * 0.03))
    if b % 4 == 0: p[o:o + len(n)] += np.sin(2 * np.pi * (50 + 120 * np.exp(-n / 900)) * n / sr) * e
    if b % 4 == 2: p[o:o + len(n)] += 0.6 * rng.standard_normal(len(n)) * np.exp(-n / (sr * 0.05)) + 0.3 * np.sin(2 * np.pi * 190 * n / sr) * e
    p[o:o + 2000] += 0.2 * rng.standard_normal(2000) * np.exp(-np.arange(2000) / 300.0)
save("perc", p)
