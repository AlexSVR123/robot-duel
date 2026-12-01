"""Generates Frostpeak's storm wind (no downloaded data): filtered noise, written to Content/Audio.
  wind_low.wav    a low moan with slow swells (the body of the gale), 9 s, soft ends for cross-fading
  wind_gust.wav   a higher, hissing gust that rises and dies, 4.5 s
  wind_shelter.wav  the same gale heard from under a roof: dull, rumbling, 9 s
Run:  python -I make_wind.py
"""
import math, os, random, struct, wave

OUT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..', 'Content', 'Audio'))
RATE = 22050


def band(n, lo, hi, seed):
    """noise between two one-pole filters (roughly a band), normalised"""
    rng = random.Random(seed)
    a_lo = math.exp(-2 * math.pi * lo / RATE); a_hi = math.exp(-2 * math.pi * hi / RATE)
    y1 = y2 = h = 0.0
    out = []
    for _ in range(n):
        x = rng.uniform(-1, 1)
        y1 = a_hi * y1 + (1 - a_hi) * x          # low-pass at hi
        y2 = a_hi * y2 + (1 - a_hi) * y1         # twice: steeper
        h = a_lo * h + (1 - a_lo) * y2           # running mean = what is below lo
        out.append(y2 - h)
    m = max(abs(v) for v in out) or 1.0
    return [v / m for v in out]


def write(name, samples):
    m = max(abs(v) for v in samples) or 1.0
    with wave.open(os.path.join(OUT, name), 'wb') as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(RATE)
        w.writeframes(b''.join(struct.pack('<h', int(max(-1, min(1, v / m * 0.85)) * 32767)) for v in samples))


def ends(samples, fade):
    n = len(samples); f = int(fade * RATE)
    return [v * min(1.0, i / f, (n - 1 - i) / f) for i, v in enumerate(samples)]


def low(seed, lo, hi, whistle):
    n = int(9.0 * RATE)
    a = band(n, lo, hi, seed); b = band(n, hi, hi * 3.2, seed + 1)
    out = []
    for i in range(n):
        t = i / RATE
        swell = 0.62 + 0.25 * math.sin(t * 0.9 + 0.4) + 0.13 * math.sin(t * 2.3 + 1.7)
        out.append(a[i] * swell + b[i] * whistle * (0.5 + 0.5 * math.sin(t * 1.4 + 2.0)) ** 2)
    return ends(out, 0.9)


def gust():
    n = int(4.5 * RATE)
    a = band(n, 500.0, 2600.0, 11); b = band(n, 120.0, 520.0, 12)
    out = []
    for i in range(n):
        t = i / n
        env = math.sin(math.pi * t) ** 1.6 * (0.8 + 0.2 * math.sin(t * 31.0))
        out.append((a[i] * 0.8 + b[i] * 0.7) * env)
    return ends(out, 0.25)


if __name__ == '__main__':
    os.makedirs(OUT, exist_ok=True)
    write('wind_low.wav', low(3, 70.0, 330.0, 0.35))
    write('wind_gust.wav', gust())
    write('wind_shelter.wav', low(7, 40.0, 150.0, 0.0))
    print('wind written to', OUT)
