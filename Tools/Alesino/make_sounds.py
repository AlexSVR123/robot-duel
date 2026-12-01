"""Alesino's sounds, synthesised (no recordings, nothing downloaded): the autumn wind and what it moves, and the
noises of a car being flattened and a line pole going over. Written as 16-bit mono WAV into Content/Audio, where
FRobotSound picks files up by name ("name_v2.wav" is take 2 of "name").

  al_wind     the wind in the open, through bare twigs: a bed of 9 s takes with soft ends (the game overlaps them)
  al_gust     a gust arriving and passing: a swell of the same air, 5 to 6 s
  al_rustle   leaves rustling in a crown: thousands of tiny dry ticks, 6 s with soft ends
  al_litter   dry leaves running over asphalt and earth: a short scurry
  al_creak    a limb creaking as the crown leans
  car_crush   sheet metal folding under a robot's foot
  glass_break a car window going
  pole_fall   a concrete pole cracking at its foot and thumping down

  python -I Tools/Alesino/make_sounds.py
"""
import math, os, struct, sys, wave
import numpy as np

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
OUT = os.path.join(ROOT, 'Content', 'Audio')
SR = 44100


def write(name, x, peak=0.7):
    x = np.asarray(x, dtype=np.float64)
    x = x - np.mean(x)
    m = np.max(np.abs(x)) or 1.0
    x = x / m * peak
    with wave.open(os.path.join(OUT, name + '.wav'), 'wb') as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(SR)
        w.writeframes((np.clip(x, -1, 1) * 32767.0).astype('<i2').tobytes())
    print('  %-18s %5.2f s' % (name, len(x) / SR))


def noise(n, rng): return rng.standard_normal(n)


def unit(x):
    """to unit RMS, so parts can be mixed by ear-sized numbers"""
    return x / max(float(np.sqrt(np.mean(x * x))), 1e-9)


def band(x, lo, hi):
    """a brick-wall band by FFT with soft shoulders (offline, so there is no need for anything cleverer)"""
    X = np.fft.rfft(x)
    f = np.fft.rfftfreq(len(x), 1.0 / SR)
    g = np.ones_like(f)
    if lo > 0: g *= 1.0 / (1.0 + (lo / np.maximum(f, 1e-3)) ** 4)
    if hi > 0: g *= 1.0 / (1.0 + (f / hi) ** 4)
    return np.fft.irfft(X * g, len(x))


def tilt(x, power):
    """spectral slope: power -1 = pink-ish (energy falls with frequency)"""
    X = np.fft.rfft(x)
    f = np.fft.rfftfreq(len(x), 1.0 / SR)
    return np.fft.irfft(X * np.maximum(f, 20.0) ** (power * 0.5), len(x))


def slow(n, rate, rng, lo=0.0, hi=1.0):
    """a slowly wandering control signal (band-limited noise), scaled into lo..hi"""
    k = max(4, int(n / SR * rate) + 4)
    pts = rng.random(k)
    t = np.linspace(0, k - 1, n)
    i = np.floor(t).astype(int); fr = t - i
    fr = fr * fr * (3 - 2 * fr)
    v = pts[np.minimum(i, k - 1)] * (1 - fr) + pts[np.minimum(i + 1, k - 1)] * fr
    return lo + (hi - lo) * v


def ends(x, a=0.6, r=0.9):
    n = len(x); e = np.ones(n)
    na, nr = int(a * SR), int(r * SR)
    e[:na] = 0.5 - 0.5 * np.cos(np.linspace(0, math.pi, na))
    e[-nr:] = 0.5 + 0.5 * np.cos(np.linspace(0, math.pi, nr))
    return x * e


def moving_band(x, centre, width):
    """a band whose centre wanders: the whistle of air round twigs and wires (short overlapping frames)"""
    n = len(x); out = np.zeros(n); frame = 4096; hop = frame // 4
    win = np.hanning(frame)
    for s in range(0, n - frame, hop):
        c = centre[s + frame // 2]
        seg = x[s:s + frame] * win
        X = np.fft.rfft(seg); f = np.fft.rfftfreq(frame, 1.0 / SR)
        g = np.exp(-0.5 * ((np.log2(np.maximum(f, 1.0)) - math.log2(c)) / width) ** 2)
        out[s:s + frame] += np.fft.irfft(X * g, frame) * win
    return out


def wind(seed, dur=9.0, gust=False):
    rng = np.random.default_rng(seed)
    n = int(dur * SR)
    # the body: low rumble of moving air, its loudness breathing slowly
    body = unit(band(tilt(noise(n, rng), -1.4), 60, 900)) * slow(n, 0.7, rng, 0.55, 1.0)
    # the hiss through twigs and dry leaves still on them
    hiss = unit(moving_band(noise(n, rng), slow(n, 0.5, rng, 900, 2600), 0.7)) * slow(n, 1.3, rng, 0.3, 1.0)
    air = unit(band(noise(n, rng), 3000, 9000)) * slow(n, 2.0, rng, 0.0, 1.0) ** 2
    x = body * 1.0 + hiss * 0.32 + air * 0.05
    if gust:
        t = np.linspace(0, 1, n)
        env = np.clip(np.sin(math.pi * t ** 0.75), 0, 1) ** 1.6
        x = x * (0.12 + env) + unit(moving_band(noise(n, rng), 700 + 1700 * env, 0.5)) * env * 0.4
        return ends(x, 0.9, 1.4)
    return ends(x, 1.0, 1.2)


def ticks(n, rng, rate, lo, hi, length=(0.002, 0.012)):
    """many tiny filtered clicks at a rate (per second) that may vary over time"""
    x = np.zeros(n)
    t = 0.0
    while True:
        r = rate(t) if callable(rate) else rate
        t += rng.exponential(1.0 / max(r, 1e-3))
        i = int(t * SR)
        if i >= n - 2048: break
        L = int(rng.uniform(*length) * SR)
        g = noise(L, rng) * np.exp(-np.linspace(0, rng.uniform(4, 9), L))
        x[i:i + L] += g * rng.uniform(0.2, 1.0) ** 2
    return band(x, lo, hi)


def rustle(seed, dur=6.0):
    rng = np.random.default_rng(seed)
    n = int(dur * SR)
    sw = slow(n, 0.8, rng, 0.25, 1.0)
    x = ticks(n, rng, lambda t: 500 + 1700 * sw[min(int(t * SR), n - 1)], 1800, 11000) * (0.4 + sw)
    x += band(noise(n, rng), 2500, 8000) * sw * 0.12
    return ends(x, 0.7, 0.9)


def litter(seed, dur=2.4):
    rng = np.random.default_rng(seed)
    n = int(dur * SR)
    t = np.linspace(0, 1, n)
    env = np.sin(math.pi * t) ** 0.8 * (0.6 + 0.4 * np.sin(2 * math.pi * (2.0 + seed % 3) * t + seed) ** 2)
    x = ticks(n, rng, lambda tt: 60 + 420 * env[min(int(tt * SR), n - 1)], 1200, 7000, (0.004, 0.03)) * (0.3 + env)
    x += band(tilt(noise(n, rng), -0.5), 900, 5000) * env * 0.1     # the drag of leaves on the road
    return ends(x, 0.15, 0.4)


def creak(seed, dur=1.3):
    """stick-slip: a slow sawtooth whose rate wanders, through a couple of wood resonances"""
    rng = np.random.default_rng(seed)
    n = int(dur * SR)
    t = np.linspace(0, 1, n)
    f = (38 + 30 * np.sin(math.pi * t) + 12 * slow(n, 6, rng, -1, 1)) * (0.8 + 0.5 * (seed % 3) * 0.3)
    ph = np.cumsum(f) / SR
    saw = (ph % 1.0) ** 3
    click = np.diff(np.concatenate([[0], (ph % 1.0 < 0.03).astype(float)]))
    x = np.zeros(n)
    for (fc, q, gn) in ((420 + seed * 37 % 200, 9, 1.0), (1150 + seed * 53 % 300, 14, 0.6), (2300, 10, 0.25)):
        w = 2 * math.pi * fc / SR; r = 1 - w / (2 * q)
        y = np.zeros(n); y1 = y2 = 0.0
        src = saw * 0.2 + click
        a1, a2 = 2 * r * math.cos(w), -r * r
        for i in range(n):
            v = src[i] + a1 * y1 + a2 * y2
            y[i] = v; y2 = y1; y1 = v
        x += y * gn
    env = np.sin(math.pi * t) ** 0.6
    return ends(x * env, 0.05, 0.25)


def crunch(seed, dur=1.5):
    """sheet metal folding: a body thump, grinding noise that falls in pitch, a few panel pings"""
    rng = np.random.default_rng(seed)
    n = int(dur * SR)
    t = np.arange(n) / SR
    x = np.sin(2 * math.pi * (70 * t + 30 * np.exp(-t * 9) / 9)) * np.exp(-t * 7) * 1.2
    grind = moving_band(noise(n, rng), 2600 * np.exp(-t * 2.2) + 500, 0.8) * np.exp(-t * 3.2) * (0.6 + 0.4 * np.sign(np.sin(2 * math.pi * (23 + seed) * t)))
    x += grind * 1.3
    for k in range(5):
        t0 = rng.uniform(0.02, 0.6); f = rng.uniform(600, 2400); d = rng.uniform(9, 22)
        tt = np.maximum(t - t0, 0)
        x += np.sin(2 * math.pi * f * tt) * np.exp(-tt * d) * (t >= t0) * rng.uniform(0.15, 0.4)
    x += band(noise(n, rng), 300, 5000) * np.exp(-t * 12) * 0.8
    return ends(x, 0.002, 0.3)


def glass(seed, dur=1.1):
    rng = np.random.default_rng(seed)
    n = int(dur * SR)
    t = np.arange(n) / SR
    x = band(noise(n, rng), 2500, 14000) * np.exp(-t * 26) * 1.2
    for k in range(34):
        t0 = rng.uniform(0.0, 0.5) ** 1.6; f = rng.uniform(2200, 9000); d = rng.uniform(25, 90)
        tt = np.maximum(t - t0, 0)
        x += np.sin(2 * math.pi * f * tt + rng.uniform(0, 6.28)) * np.exp(-tt * d) * (t >= t0) * rng.uniform(0.05, 0.3)
    return ends(x, 0.001, 0.2)


def pole(seed, dur=2.2):
    """a crack at the foot, the rush of the fall, the thump and a scatter of grit"""
    rng = np.random.default_rng(seed)
    n = int(dur * SR)
    t = np.arange(n) / SR
    x = band(noise(n, rng), 500, 6000) * np.exp(-t * 30) * 1.4
    x += np.sin(2 * math.pi * 190 * t) * np.exp(-t * 18) * 0.8
    hit = 1.15
    tt = np.maximum(t - hit, 0); on = (t >= hit)
    whoosh = band(noise(n, rng), 200, 1500) * np.clip((t - 0.3) / (hit - 0.3), 0, 1) ** 3 * (t < hit) * 0.25
    x += whoosh
    x += np.sin(2 * math.pi * (52 * tt + 26 * (1 - np.exp(-tt * 8)) / 8)) * np.exp(-tt * 6) * on * 1.6
    x += band(noise(n, rng), 150, 3500) * np.exp(-tt * 9) * on * 0.9
    x += ticks(n, rng, lambda q: 160 * math.exp(-max(q - hit, 0) * 4) if q > hit else 0.01, 800, 6000, (0.003, 0.02)) * 0.5
    return ends(x, 0.001, 0.4)


if __name__ == '__main__':
    os.makedirs(OUT, exist_ok=True)
    print('writing to', OUT)
    write('al_wind', wind(11), 0.5); write('al_wind_v2', wind(23), 0.5)
    write('al_gust', wind(31, 5.4, True), 0.6); write('al_gust_v2', wind(47, 6.0, True), 0.6)
    for i, s in enumerate((5, 17, 29)): write('al_rustle' + ('' if i == 0 else '_v%d' % (i + 1)), rustle(s), 0.5)
    for i, s in enumerate((3, 8, 14)): write('al_litter' + ('' if i == 0 else '_v%d' % (i + 1)), litter(s), 0.45)
    for i, s in enumerate((2, 7, 12)): write('al_creak' + ('' if i == 0 else '_v%d' % (i + 1)), creak(s, 1.0 + 0.25 * i), 0.45)
    write('car_crush', crunch(4), 0.8); write('car_crush_v2', crunch(9, 1.3), 0.8)
    write('glass_break', glass(6), 0.6); write('glass_break_v2', glass(15, 0.9), 0.6)
    write('pole_fall', pole(3), 0.8); write('pole_fall_v2', pole(10, 2.0), 0.8)
