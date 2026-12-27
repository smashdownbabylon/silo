#!/usr/bin/env python3
"""SILO's factory samples, synthesized: factory/sounds.jsonl -> WAVs (44.1 kHz, 16-bit, mono). No recordings are used anywhere.
   make_factory_samples.py <out folder> [name filter]
Each line of sounds.jsonl is one sound: "make" (the generator below), "notes" [[MIDI note, dB], ...], "tone" (dB per band of BANDS, the
rough balance it is set to), "rms" (dB), "secs", "move" [depth, Hz] and "shape" (steady, swell, decay); "root" is the played note of a held one, if not the loudest. The same table always gives the
same files: every random number comes from a seed made of the sound's name."""
import json, os, sys, wave, zlib
import numpy as np
SR = 44100
BANDS = [(24, 120), (120, 400), (400, 1500), (1500, 5000), (5000, 16000)]
hz = lambda m: 440.0 * 2 ** ((np.asarray(m, float) - 69) / 12)
db = lambda d: 10 ** (np.asarray(d, float) / 20)
norm = lambda x: x / (np.sqrt(np.mean(x ** 2)) + 1e-12)

class Sound:
    def __init__(s, d):
        s.d, s.n = d, int(d["secs"] * SR); s.r = np.random.default_rng(zlib.crc32(d["name"].encode())); s.t = np.arange(s.n) / SR
        s.notes = [(m, float(db(v))) for m, v in d["notes"]]; s.f = np.fft.rfftfreq(s.n, 1 / SR)
    def lfo(s, rate, depth):   # a slow wander that joins up at the ends
        y = np.zeros(s.n)
        for k in (0.5, 1.0, 1.7):
            y += np.sin(2 * np.pi * (max(1, round(rate * k * s.n / SR)) * s.t * SR / s.n + s.r.random()))
        return np.maximum(0.03, 1 + depth * y / 1.3)
    def spec(s, mag):          # a spectrum with random phases: endless, seamless sound
        return np.fft.irfft(mag * np.exp(2j * np.pi * s.r.random(len(s.f))), s.n)
    def noise(s, lo, hi, tilt=0.0):
        f = np.maximum(s.f, 1); return norm(s.spec((f / 1000) ** tilt / np.sqrt(1 + (lo / f) ** 6) / np.sqrt(1 + (f / hi) ** 6)))
    def tones(s, f0, harm, bw, form=None):   # harmonics, each a narrow band "bw" cents wide
        mag = np.zeros(len(s.f)); df = SR / s.n
        for h in range(1, 65):
            f = f0 * h
            if f > 17000: break
            a = harm(h) * (form(f) if form else 1); w = max(df * .7, f * bw / 1731); i0, i1 = int((f - 4 * w) / df), int((f + 4 * w) / df) + 2
            k = np.arange(max(1, i0), min(len(mag), i1)); mag[k] += a * np.exp(-.5 * ((k * df - f) / w) ** 2) / np.sqrt(w / df)
        return s.spec(mag)
    def bed(s, harm, bw, form=None):         # every note, each fading in and out on its own
        dep, rate = s.d["move"]; y = np.zeros(s.n)
        for m, a in s.notes: y += a * norm(s.tones(hz(m), harm, bw, form)) * s.lfo(rate * s.r.uniform(.4, 1.1), min(.8, dep * 1.6))
        return norm(y)
    def put(s, y, x, at):                    # an event, wrapped round the end
        i = (int(at) + np.arange(len(x))) % s.n; y[i] += x
    def times(s, per_sec): return np.sort(s.r.integers(0, s.n, max(1, int(per_sec * s.n / SR))))
    def note(s): return s.notes[s.r.choice(len(s.notes), p=np.array([a for _, a in s.notes]) / sum(a for _, a in s.notes))][0]
    def ping(s, f, dec, ratios=(1,), amps=(1,), att=.002):
        t = np.arange(int(SR * min(dec * 6, 5))) / SR; y = np.zeros(len(t))
        for q, a in zip(ratios, amps):
            if f * q < 19000: y += a * np.sin(2 * np.pi * (f * q * t + s.r.random())) * np.exp(-t / dec * q ** .6)
        return y * np.minimum(1, t / att)

BELL = ((1, 2.76, 5.4, 8.93), (1, .5, .3, .15)); GLASS = ((1, 2.32, 4.25, 6.63), (1, .6, .4, .25))
def formant(*pk): return lambda f: .03 + sum(a / (1 + ((f - c) / w) ** 2) for c, w, a in pk)
AH = formant((800, 90, 1), (1200, 110, .6), (2900, 200, .25), (3600, 250, .12)); OO = formant((380, 70, 1), (800, 90, .3), (2600, 200, .08))

def pad(s): return s.bed(lambda h: h ** -2.0, 14)
def warm(s): return norm(s.bed(lambda h: h ** -1.4 * (1 if h % 2 else .6), 24) + .05 * s.noise(200, 2500, -.5))
def strings(s): return norm(s.bed(lambda h: 1 / h, 32) * s.lfo(5.1, .08) + .04 * s.noise(1500, 9000))
def choir(s): return norm(s.bed(lambda h: h ** -.6, 26, OO) + .05 * s.noise(700, 5000))
def voice(s):
    v = .28 * np.sin(2 * np.pi * 5.3 * s.t) * np.clip(s.t / 1.2, 0, 1); y = np.zeros(s.n)
    for m, a in s.notes:
        ph = np.cumsum(hz(m + v + .06 * (s.lfo(1.3, .5) - 1))) / SR
        for h in range(1, 40):
            if hz(m) * h > 15000: break
            y += a * h ** -.7 * AH(hz(m) * h) * np.sin(2 * np.pi * (h * ph + s.r.random()))
    return norm(norm(y) * s.lfo(s.d["move"][1] * .3, s.d["move"][0]) + .06 * s.noise(1500, 8000))
def drone(s):
    y = s.bed(lambda h: h ** -1.8, 9)
    return norm(np.tanh(y * .9) + .12 * s.noise(30, 300, -1) * s.lfo(.4, .5))
def glass(s):
    y = .8 * s.bed(lambda h: h ** -2.4, 7)
    for t in s.times(2.2): s.put(y, s.r.uniform(.4, 1.6) * s.ping(hz(s.note() + 12 * s.r.integers(0, 2)), s.r.uniform(.4, 1.4), *GLASS), t)
    return norm(y)
def glitter(s):
    y = np.zeros(s.n)
    for t in s.times(38): s.put(y, s.r.exponential(.7) * s.ping(hz(s.note() + 12 * s.r.integers(-1, 2)) * s.r.uniform(.995, 1.005), s.r.uniform(.03, .35), *BELL), t)
    return norm(norm(y) + .15 * s.noise(9000, 18000))
def pings(s):                                # small blips on a loose grid
    y = .35 * s.bed(lambda h: h ** -1.5, 10); step = s.n / max(1, round(s.n / SR * 7))
    for k in range(int(s.n / step)):
        if s.r.random() < .62: s.put(y, s.r.uniform(.3, 1.5) * s.ping(hz(s.note()), s.r.choice([.03, .06, .2]), (1, 2.01, 3.97), (1, .5, .3)), k * step)
    return norm(y + .12 * s.noise(600, 6000))
def bubbles(s, y, per_sec, lo, hi):
    for t in s.times(per_sec):
        f = np.exp(s.r.uniform(np.log(lo), np.log(hi))); dec = s.r.uniform(6, 22) / f; u = np.arange(int(SR * dec * 5)) / SR
        s.put(y, s.r.exponential(1) * np.sin(2 * np.pi * f * (u + s.r.uniform(0, .25) * u ** 2 / dec)) * np.exp(-u / dec) * np.minimum(1, u * f / 2), t)
def water(s): y = np.zeros(s.n); bubbles(s, y, 60, 350, 4500); return norm(norm(y) + .25 * s.noise(400, 7000, -.4))
def stream(s): y = np.zeros(s.n); bubbles(s, y, 260, 300, 6000); return norm(norm(y) * s.lfo(.8, .3) + .7 * s.noise(250, 8000, -.5) * s.lfo(.5, .25))
def rain(s):
    y = np.zeros(s.n)
    for t in s.times(700): m = int(SR * s.r.uniform(.001, .006)); s.put(y, s.r.exponential(1) * s.r.standard_normal(m) * np.exp(-np.arange(m) / m * 4), t)
    bubbles(s, y, 40, 900, 5000); return norm(norm(y) + .8 * s.noise(700, 12000, -.2))
def rapids(s): return norm(s.noise(120, 2500, -.7) * s.lfo(1.8, .15) + .5 * s.noise(800, 9000, -.3) * s.lfo(2.7, .25))
def crackle(s):
    y = np.zeros(s.n); dens = np.clip(s.lfo(.9, .9), 0, 3)
    for t in s.times(500):
        if s.r.random() < dens[t] / 2: m = int(s.r.integers(12, 160)); s.put(y, s.r.exponential(1) * s.r.standard_normal(m) * np.hanning(m), t)
    return norm(norm(y) + .4 * s.bed(lambda h: h ** -1.2, 25) + .2 * s.noise(60, 9000, -.6))
def steps(s, rate, lo, hi, glide=.02):       # sample-and-hold curve, smoothed
    c = s.r.uniform(lo, hi, max(2, int(rate * s.n / SR))); y = c[(np.arange(s.n) * len(c) // s.n)]; k = max(1, int(glide * SR))
    return np.convolve(np.concatenate([y[-k:], y, y[:k]]), np.ones(k) / k, "same")[k:-k]
def radio(s):                                # between stations: whistles, static and speech-like babble with no words in it
    whistle = sum(np.sin(2 * np.pi * np.cumsum(hz(m) * (1 + .03 * np.sin(2 * np.pi * (.3 + .4 * k) * s.t + k)) + 90 * np.sin(2 * np.pi * 27 * s.t)) / SR) * s.lfo(.7, .8) * a for k, (m, a) in enumerate(s.notes[:4]))
    f0 = steps(s, 4, 95, 190, .06); ph = 2 * np.pi * np.cumsum(f0) / SR; f1, f2 = steps(s, 7, 300, 850, .05), steps(s, 7, 900, 2400, .05)
    talk = sum(np.sin(h * ph) * (1 / (1 + ((h * f0 - f1) / 90) ** 2) + .7 / (1 + ((h * f0 - f2) / 130) ** 2)) for h in range(1, 24)) * np.clip(steps(s, 6, -.5, 1, .03), 0, 1)
    return norm(.5 * norm(whistle) + norm(talk) * .8 + .6 * s.noise(1500, 12000) * np.clip(steps(s, 9, -.2, 1, .01), .05, 1))
def morse(s): return norm(sum(a * np.sin(2 * np.pi * np.cumsum(hz(m) * (1 + .004 * np.sin(2 * np.pi * 11 * s.t))) / SR) for m, a in s.notes) * np.clip(steps(s, 14, -.2, 1.2, .004), .25, 1) + .4 * s.noise(3000, 14000) * s.lfo(6, .4))
def insects(s):
    y = np.zeros(s.n)
    for k, (m, a) in enumerate(s.notes): y += a * np.sin(2 * np.pi * (hz(m) * s.t + .4 * np.sin(2 * np.pi * 7 * s.t))) * (.5 + .5 * np.sin(2 * np.pi * round((24 + 5 * k) * s.n / SR) * s.t * SR / s.n)) ** 2 * s.lfo(.5, .5)
    return norm(norm(y) + .15 * s.noise(3000, 15000) * s.lfo(1, .4))
def harsh(s): return norm(np.tanh(2.4 * s.bed(lambda h: 1 / h, 18) * (1 + .5 * np.sin(2 * np.pi * round(12.5 * s.n / SR) * s.t * SR / s.n))) + .08 * s.noise(2000, 12000))
def buzz(s):
    y = sum(a * np.sign(np.sin(2 * np.pi * hz(m) * s.t + 3 * np.sin(2 * np.pi * hz(m) * 1.5 * s.t))) for m, a in s.notes[:5]); return norm(norm(y) * s.lfo(4.2, .25) + .5 * s.noise(3000, 15000))
def robot(s):
    y = np.zeros(s.n)
    for t in s.times(6):
        d = s.r.choice([.05, .09, .16, .3]); u = np.arange(int(SR * d)) / SR; f = hz(s.note() + 12 * s.r.integers(0, 3)); q = s.r.choice([.5, 1.41, 2, 3.5])
        s.put(y, s.r.uniform(.4, 1.2) * np.sin(2 * np.pi * f * u + s.r.uniform(1, 6) * np.sin(2 * np.pi * f * q * u) * np.exp(-u / d)) * np.minimum(1, (len(u) - np.arange(len(u))) / 200) * np.minimum(1, u * 400), t)
    return norm(np.round(norm(y) * 10) / 10)
def machine(s):
    y = .6 * s.bed(lambda h: h ** -1.1, 8); step = s.n / max(1, round(s.n / SR * 3.5))
    for k in range(int(s.n / step)): m = int(SR * .12); s.put(y, s.r.uniform(.5, 1.4) * s.r.standard_normal(m) * np.exp(-np.arange(m) / m * 7), k * step)
    return norm(y + .3 * s.noise(100, 6000, -.6) * s.lfo(3.5, .4))
def riser(s):
    n = s.r.standard_normal(s.n); y = np.zeros(s.n); W = 4096; w = np.hanning(W); f = np.fft.rfftfreq(W, 1 / SR)
    for i in range(0, s.n - W, W // 4): c = 350 * 14 ** (i / s.n); y[i:i + W] += np.fft.irfft(np.fft.rfft(n[i:i + W] * w) / (1 + ((f - c) / (c * .25)) ** 4), W)
    return norm(norm(y) * (.15 + s.t / s.t[-1]) + .3 * s.bed(lambda h: 1 / h, 40))
def held(s, harm, vib, vrate, att, air, fm=None):   # one played, held note (its strongest); the others very soft as room
    m0 = max(s.notes, key=lambda q: q[1])[0] if s.d.get("root") is None else s.d["root"]
    v = vib * np.sin(2 * np.pi * vrate * s.t + .4 * np.sin(2 * np.pi * .7 * s.t)) * np.clip((s.t - .35) / .8, 0, 1); ph = np.cumsum(hz(m0 + v)) / SR; y = np.zeros(s.n)
    for h in range(1, 48):
        f = hz(m0) * h
        if f > 16000: break
        y += harm(h) * (fm(f) if fm else 1) * np.sin(2 * np.pi * (h * ph + s.r.random())) * np.clip(s.t / (att * (1 + .05 * h)), 0, 1) * s.lfo(1.5 + .1 * h, .12)
    return norm(norm(y) + air)
def bowed(s): return held(s, lambda h: 1 / h, .16, 5.4, .25, .05 * s.noise(900, 7000), formant((450, 200, 1), (1100, 350, .8), (2600, 600, .5)))
def flute(s): return held(s, lambda h: [1, .35, .16, .05, .02, .01][h - 1] if h < 7 else 0, .2, 4.9, .12, .07 * s.noise(800, 6000))
def horn(s): return held(s, lambda h: np.exp(-((h - 2) / 2.6) ** 2), .05, 4.6, .12, .02 * s.noise(300, 2500))
def plucked(s, dec, bright, reps):
    y = np.zeros(s.n); ns = sorted(s.notes, key=lambda q: -q[1])[:5]
    for k in range(reps):
        m = ns[k % len(ns)][0]; f = hz(m); t = np.arange(min(s.n - int(k * s.n / reps), int(SR * dec * 5))) / SR; x = np.zeros(len(t))
        for h in range(1, 40):
            fh = f * h * np.sqrt(1 + 2e-4 * h * h)
            if fh > 15000: break
            x += h ** -bright * np.sin(np.pi * h * .21) * np.sin(2 * np.pi * fh * t) * np.exp(-t / dec * (1 + .25 * h))
        i = int(k * s.n / reps); y[i:i + len(t)] += x * np.minimum(1, t * 700)
    return norm(y)
def pluck(s): return plucked(s, 1.1, 1.2, max(2, int(s.d["secs"] / 1.6)))
def guitar(s): return norm(plucked(s, 2.8, .9, 3) + .4 * np.tanh(s.bed(lambda h: h ** -1.2, 6)))
def strum(s): return plucked(s, 1.6, .8, 5)
def mallet(s):
    y = np.zeros(s.n); ns = sorted(s.notes, key=lambda q: -q[1])[:4]
    for k, (m, a) in enumerate(ns): x = s.ping(hz(m), 1.5, (1, 3.98, 9.2), (1, .25, .08), .003); i = int(k * .18 * SR); x = x[:s.n - i]; y[i:i + len(x)] += a * x
    return norm(y)

def finish(s, y):                            # tone balance, shape, loudness
    w = s.f; ctr = np.log([54, 219, 775, 2740, 8900]); g = np.zeros(5)
    for _ in range(12):                      # rough five-band balance, at most 24 dB either way
        G = db(np.interp(np.log(np.maximum(w, 20)), ctr, g)); P = np.abs(np.fft.rfft(y) * G) ** 2; tot = P.sum()
        have = np.array([10 * np.log10(P[(w >= a) & (w < b)].sum() / tot + 1e-9) for a, b in BANDS]); g = np.clip(g + .7 * (np.maximum(s.d["tone"], -45) - np.maximum(have, -45)), -24, 24)
    for (lo, hi), want, has in zip(BANDS, s.d["tone"], have):   # a band the sound has next to nothing in: a little noise there
        if want > -25 and want - has > 3: x = s.spec(((w >= lo) & (w < hi)) / np.sqrt(np.maximum(w, 1))); y += norm(x) * np.sqrt(tot * 2) / s.n * db(want) / db(np.interp(np.log(np.sqrt(lo * hi)), ctr, g)) * s.lfo(.8, .3)
    y = np.fft.irfft(np.fft.rfft(y) * db(np.interp(np.log(np.maximum(w, 20)), ctr, g)) / np.sqrt(1 + (25 / np.maximum(w, 1)) ** 8), s.n)
    u = s.t / s.t[-1]; sh = s.d["shape"]
    if sh == "swell": y *= .12 + .88 * np.sin(np.pi * np.clip(u * 1.02, 0, 1) ** .8) ** 1.3
    if sh == "decay": y *= np.exp(-3.2 * u) * np.minimum(1, (1 - u) * 20)
    y = norm(y) * db(s.d["rms"]); top = .89
    for _ in range(6): y = top * np.tanh(y / top); y *= min(1.6, db(s.d["rms"]) / np.sqrt(np.mean(y ** 2)))
    y *= min(1, top / np.abs(y).max()); k = int(.004 * SR); y[:k] *= np.linspace(0, 1, k); y[-k:] *= np.linspace(1, 0, k)
    return y

if __name__ == "__main__":
    here = os.path.dirname(os.path.abspath(__file__)); out = sys.argv[1]; only = sys.argv[2] if len(sys.argv) > 2 else ""; n = 0
    for line in open(os.path.join(here, "..", "factory", "sounds.jsonl")):
        if not line.strip() or line.startswith("#"): continue
        d = json.loads(line)
        if only not in d["name"]: continue
        s = Sound(d); y = finish(s, globals()[d["make"]](s)); p = os.path.join(out, d["name"] + ".wav"); os.makedirs(os.path.dirname(p), exist_ok=True)
        with wave.open(p, "wb") as f: f.setnchannels(1); f.setsampwidth(2); f.setframerate(SR); f.writeframes(np.round(y * 32767).astype("<i2").tobytes())
        n += 1
    print("factory samples: %d in %s" % (n, out))
