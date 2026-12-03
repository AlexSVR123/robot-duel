#!/usr/bin/env python3
"""Builds the Robot Duel sound bank (Content/Audio/*.wav, 44.1 kHz mono 16-bit).

Ballistic guns use edited real CC0 recordings via build_ballistic_audio.py;
other families use noise, oscillators and modal partials. Source credits live in
Tools/AudioSources/Ballistic. Run again to rebuild:
    python3 Tools/make_sounds.py
Use `python3 Tools/make_sounds.py impacts` to rebuild only armor impacts/ricochets.
Use `python3 Tools/make_sounds.py combat` to rebuild only gun reports and explosions.
Use `python3 Tools/make_sounds.py outdoor_energy` for dry blasts/destruction and laser reports only.
Footsteps, leg servos, the reactor hum and track / hover loops are built by Tools/make_step_sounds.py.
The cutting laser's loops and the grenade / rocket / plasma hits are built by Tools/make_beam_sounds.py.
Gun files are named fire_<family>_mk<1..6>_v<n>.wav. A higher MK is a heavier, deeper
version of the same gun, with extra layers from MK3 and MK5.
"""
import os, sys, wave
import numpy as np

SR = 44100
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'Content', 'Audio')
rng = np.random.default_rng(1985)


# ------------------------------------------------------------------ building blocks

def t_axis(dur):
    return np.arange(int(dur * SR)) / SR


def noise(dur):
    return rng.standard_normal(int(dur * SR))


def spectral(x, gain_fn):
    """Static filter in the frequency domain: gain_fn(freqs) -> linear gain."""
    n = len(x)
    if n == 0:
        return x
    m = 1 << int(np.ceil(np.log2(n * 2)))
    X = np.fft.rfft(x, m)
    f = np.fft.rfftfreq(m, 1 / SR)
    X *= gain_fn(f)
    y = np.fft.irfft(X, m)[:n]
    # keep the input's loudness, so gains in the recipes mean the same for any band
    rx, ry = np.sqrt(np.mean(x ** 2)), np.sqrt(np.mean(y ** 2))
    return y * (rx / ry) if ry > 1e-12 else y


def band(x, lo, hi, order=2.0):
    def g(f):
        f = np.maximum(f, 1.0)
        a = 1 / (1 + (lo / f) ** (2 * order)) if lo > 0 else 1.0
        b = 1 / (1 + (f / hi) ** (2 * order)) if hi > 0 else 1.0
        return np.sqrt(a * b)
    return spectral(x, g)


def lowpass(x, fc, order=2.0):
    return band(x, 0, fc, order)


def highpass(x, fc, order=2.0):
    return band(x, fc, 0, order)


def pink(dur):
    return spectral(noise(dur), lambda f: 1 / np.sqrt(np.maximum(f, 20.0)))


def env(n, attack, decay, hold=0.0, curve=1.0):
    t = np.arange(n) / SR
    a = np.clip(t / max(attack, 1e-4), 0, 1) ** 0.5
    d = np.where(t < attack + hold, 1.0, np.exp(-np.maximum(t - attack - hold, 0) / max(decay, 1e-4)) ** curve)
    return a * d


def sweep(dur, f0, f1, shape=1.0, phase_noise=0.0):
    t = t_axis(dur)
    k = (t / max(dur, 1e-6)) ** shape
    f = f0 * (f1 / f0) ** k
    if phase_noise:
        f = f * (1 + phase_noise * lowpass(noise(dur), 40))
    return np.sin(2 * np.pi * np.cumsum(f) / SR)


def modes(dur, freqs, decays, amps, jitter=0.0):
    """Struck metal: a sum of inharmonic exponentially decaying partials."""
    t = t_axis(dur)
    out = np.zeros_like(t)
    for f, d, a in zip(freqs, decays, amps):
        f = f * (1 + jitter * rng.uniform(-1, 1))
        out += a * np.sin(2 * np.pi * f * t + rng.uniform(0, 6.28)) * np.exp(-t / d)
    return out


def place(dst, src, at, gain=1.0):
    i = int(at * SR)
    if i >= len(dst):
        return dst
    n = min(len(src), len(dst) - i)
    dst[i:i + n] += src[:n] * gain
    return dst


def pad(x, dur):
    n = int(dur * SR)
    if len(x) >= n:
        return x[:n]
    return np.concatenate([x, np.zeros(n - len(x))])


def reverb(x, t60=0.8, mix=0.25, predelay=0.012, bright=4000, slap=None):
    """Outdoor-ish space: an optional slap echo off walls plus a diffuse decaying tail."""
    n = int((t60 * 1.2 + predelay) * SR)
    t = np.arange(n) / SR
    ir = rng.standard_normal(n) * np.exp(-6.9 * t / t60)
    ir = lowpass(ir, bright)
    ir[: int(predelay * SR)] = 0
    ir /= np.sqrt(np.sum(ir ** 2)) + 1e-9
    m = 1 << int(np.ceil(np.log2(len(x) + n)))
    wet = np.fft.irfft(np.fft.rfft(x, m) * np.fft.rfft(ir, m), m)[: len(x) + n]
    dry = np.concatenate([x, np.zeros(n)])
    out = dry * (1 - mix * 0.5) + wet * mix
    if slap:
        d, g = slap
        out = place(out, lowpass(x, 2500) * g, d)
    return out


def punch(x, drive=1.6):
    return np.tanh(x * drive) / np.tanh(drive)


def finish(x, peak=0.92, fade=0.02, floor_db=-62):
    a = np.abs(x)
    if a.max() < 1e-9:
        return x
    x = x / a.max() * peak
    # trim the silent end
    thr = 10 ** (floor_db / 20)
    sm = np.convolve(np.abs(x), np.ones(256) / 256, mode='same')
    idx = np.nonzero(sm > thr)[0]
    end = min(len(x), (idx[-1] + int(0.05 * SR)) if len(idx) else len(x))
    x = x[:end]
    f = min(int(fade * SR), len(x) // 4)
    if f > 0:
        x[-f:] *= np.linspace(1, 0, f)
    x[: 32] *= np.linspace(0, 1, 32)
    return x


def save(name, x, peak=0.92):
    x = finish(x, peak)
    os.makedirs(OUT, exist_ok=True)
    data = (np.clip(x, -1, 1) * 32767).astype('<i2').tobytes()
    with wave.open(os.path.join(OUT, name + '.wav'), 'wb') as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes(data)


# ------------------------------------------------------------------ guns
# k = MK index 0..5. Higher MK adds a heavier dry report, not a larger room echo.

def mk(k):
    return dict(pitch=1.0 - 0.07 * k, weight=0.55 + 0.13 * k, tail=1.0 + 0.22 * k, extra=k >= 2, top=k >= 4)


def crack(dur=0.006, lo=1800):
    return highpass(noise(dur), lo) * env(int(dur * SR), 0.0003, dur / 3)


def thump(f0, f1, dur, dec):
    return sweep(dur, f0, f1, 0.4) * env(int(dur * SR), 0.001, dec)


def ballistic(k, base, body_lo, body_hi, body_dec, thump_f, thump_dec, tail, length,
              crack_gain=0.7, clack_at=0.03, clack_gain=0.18, ring=None):
    m = mk(k)
    p = m['pitch']
    out = np.zeros(int(length * SR))
    place(out, crack(0.006) * crack_gain * (1 + 0.1 * k), 0)
    b = band(noise(body_dec * 6), body_lo * p, body_hi * p) * env(int(body_dec * 6 * SR), 0.0008, body_dec * (1 + 0.08 * k))
    place(out, b * 1.0, 0.0005)
    place(out, thump(thump_f * p * 1.6, thump_f * p, thump_dec * 5, thump_dec * (1 + 0.1 * k)) * m['weight'], 0)
    # breech / bolt clack
    cl = band(noise(0.03), 2500, 7000) * env(int(0.03 * SR), 0.0005, 0.006)
    place(out, cl * clack_gain, clack_at * (1 + 0.05 * k) + rng.uniform(0, 0.004))
    if m['extra']:  # MK3+: hard metallic report of a bigger chamber
        r = ring or [1850, 2730, 4120]
        place(out, modes(0.25, [f * p for f in r], [0.05, 0.035, 0.02], [0.12, 0.08, 0.05], 0.03) * (0.6 + 0.15 * k), 0.001)
    if m['top']:  # MK5+: sub-bass shove you feel more than hear
        place(out, thump(70 * p, 34, 0.5, 0.12) * 0.6, 0)
    out = punch(out, 1.4 + 0.15 * k)
    return reverb(out, t60=min(0.25, tail * 0.3), mix=0.05)


def gun_mg(k):
    return ballistic(k, 'mg', 300, 2600, 0.022, 120, 0.025, 0.45, 0.25)


def gun_minigun(k):
    return ballistic(k, 'mini', 380, 3200, 0.014, 140, 0.016, 0.3, 0.12, crack_gain=0.6, clack_gain=0.08, clack_at=0.018)


def gun_hmg(k):
    return ballistic(k, 'hmg', 180, 2000, 0.04, 85, 0.045, 0.7, 0.35, crack_gain=0.85, clack_gain=0.22, ring=[1400, 2210, 3300])


def gun_cannon(k):
    out = ballistic(k, 'cannon', 90, 1800, 0.08, 58, 0.11, 1.1, 0.7, crack_gain=1.0, clack_gain=0.0, ring=[900, 1530, 2480])
    # spent case ringing on the deck
    m = mk(k)
    case = modes(0.5, [3150, 4890, 6320], [0.12, 0.08, 0.05], [0.05, 0.035, 0.02], 0.05)
    return place(out, case * (0.5 + 0.1 * k), 0.32 + rng.uniform(0, 0.05))


def gun_shotgun(k):
    out = ballistic(k, 'shot', 150, 3500, 0.06, 75, 0.07, 0.9, 0.5, crack_gain=1.0, clack_gain=0.0)
    pump = band(noise(0.05), 1500, 6000) * env(int(0.05 * SR), 0.001, 0.008)
    place(out, pump * 0.15, 0.42)
    place(out, pump * 0.12, 0.55)
    return out


def gun_rocket(k):
    m = mk(k)
    p = m['pitch']
    L = 0.9
    out = np.zeros(int(L * SR))
    place(out, thump(90 * p, 50 * p, 0.4, 0.06) * m['weight'] * 0.9, 0)
    ign = band(noise(L), 400 * p, 2400 * p) * env(int(L * SR), 0.015, 0.18)
    ign *= np.linspace(0.7, 1.2, len(ign))
    place(out, ign * 0.9, 0.005)
    place(out, band(noise(0.04), 1500, 8000) * env(int(0.04 * SR), 0.0005, 0.008) * 0.4, 0)
    if m['extra']:
        place(out, lowpass(noise(0.6), 220) * env(int(0.6 * SR), 0.02, 0.15) * 0.6 * m['weight'], 0)
    return reverb(punch(out, 1.3), t60=0.22, mix=0.05)


def gun_mortar(k):
    m = mk(k)
    p = m['pitch']
    L = 0.8
    out = np.zeros(int(L * SR))
    place(out, thump(110 * p, 42 * p, 0.6, 0.14) * (0.9 + 0.12 * k), 0)
    place(out, lowpass(noise(0.4), 700 * p) * env(int(0.4 * SR), 0.002, 0.06) * 0.8, 0)
    place(out, modes(0.4, [520 * p, 1340 * p], [0.12, 0.06], [0.08, 0.05]), 0)  # tube ring
    if m['top']:
        place(out, thump(60, 30, 0.6, 0.2) * 0.7, 0)
    return reverb(punch(out, 1.5), t60=0.28, mix=0.055)


def gun_grenade(k):
    m = mk(k)
    p = m['pitch']
    L = 0.5
    out = np.zeros(int(L * SR))
    place(out, thump(180 * p, 70 * p, 0.3, 0.05) * (0.9 + 0.1 * k), 0)
    place(out, band(noise(0.2), 300 * p, 1800 * p) * env(int(0.2 * SR), 0.001, 0.03) * 0.7, 0)
    place(out, band(noise(0.03), 2500, 7000) * env(int(0.03 * SR), 0.0005, 0.007) * 0.2, 0.18)
    return reverb(punch(out, 1.4), t60=0.2, mix=0.05)


def gun_rail(k):
    m = mk(k)
    p = m['pitch']
    L = 1.2
    out = np.zeros(int(L * SR))
    place(out, crack(0.004, 3000) * 1.2, 0)
    z = sweep(0.25, 5200 * p, 260 * p, 0.35) * env(int(0.25 * SR), 0.0005, 0.06)
    place(out, z * 0.6, 0)
    z2 = sweep(0.25, 7800 * p, 400 * p, 0.3) * env(int(0.25 * SR), 0.0005, 0.04)
    place(out, z2 * 0.25, 0)
    place(out, modes(0.6, [1100 * p, 1720 * p, 2950 * p, 4400 * p], [0.25, 0.18, 0.1, 0.06], [0.2, 0.14, 0.1, 0.06], 0.02), 0)
    place(out, thump(120 * p, 45 * p, 0.5, 0.08) * m['weight'], 0)
    if m['top']:
        hum = np.sin(2 * np.pi * 60 * p * t_axis(0.5)) * env(int(0.5 * SR), 0.01, 0.15)
        place(out, hum * 0.3, 0)
    return reverb(punch(out, 1.3), t60=0.28, mix=0.06, bright=6000)


def gun_laser(k):
    """Capacitor discharge: a hard electrical edge, dense pressure and a short loaded buzz.

    The mechanism carries the weight. Avoid a long, clean descending whistle or
    a room response; higher MKs add low-mid mass without increasing the peak.
    """
    p = 1.0 - 0.055 * k
    L = 0.34 + 0.018 * k
    t = t_axis(L)
    n = len(t)
    out = band(noise(L), 130 * p, 1350 * p) * env(n, 0.0008, 0.043 + k * 0.004) * (0.9 + k * 0.15)
    place(out, band(noise(0.022), 900, 7200) * env(int(0.022 * SR), 0.00035, 0.0038), 0, 1.05)
    out += thump(150 * p, 58 * p, L, 0.045 + k * 0.005) * (0.72 + k * 0.11)
    # A rough magnetic buzz, with jittered sidebands rather than a musical beep.
    f = (310 + 360 * np.exp(-t / 0.043)) * p
    phase = 2 * np.pi * np.cumsum(f) / SR
    carrier = np.tanh(1.4 * np.sin(phase + 0.65 * np.sin(2 * np.pi * 83 * p * t))
                      + 0.28 * np.sin(phase * 2.071))
    out += carrier * env(n, 0.001, 0.049 + k * 0.003) * 0.32
    out += band(noise(L), 2200, 7500) * env(n, 0.0005, 0.019) * 0.18
    place(out, band(noise(0.018), 450, 2200) * env(int(0.018 * SR), 0.0005, 0.004), 0.009, 0.17)
    return highpass(punch(out, 1.2 + k * 0.06), 32)


def gun_flame(k):
    m = mk(k)
    p = m['pitch']
    L = 0.5
    n = int(L * SR)
    roar = band(pink(L), 70 * p, 1600 * p) * env(n, 0.05, 0.12, hold=0.18)
    hiss = band(noise(L), 2500, 8000) * env(n, 0.03, 0.08, hold=0.15) * 0.25
    out = roar * 1.6 + hiss
    for _ in range(6 + k):  # crackles
        place(out, band(noise(0.004), 1500, 6000) * 0.4, rng.uniform(0.05, 0.4))
    out *= 1 + 0.3 * lowpass(noise(L), 12)
    return reverb(out, t60=0.12, mix=0.025)


def gun_arc(k):
    m = mk(k)
    p = m['pitch']
    L = 0.5
    t = t_axis(L)
    out = np.zeros(len(t))
    for _ in range(int(40 + 8 * k)):
        a = rng.uniform(0, 0.3)
        place(out, band(noise(0.003), 1500, 9000) * rng.uniform(0.2, 1.0) * np.exp(-a / 0.12), a)
    hum = sum(np.sin(2 * np.pi * 120 * p * h * t) / h for h in (1, 2, 3, 5, 7)) * env(len(t), 0.002, 0.08) * 0.4
    out += hum
    place(out, crack(0.006, 2500), 0)
    if m['extra']:
        out += sweep(L, 3000 * p, 600 * p, 0.5) * env(len(t), 0.001, 0.06) * 0.25
    return reverb(out, t60=0.18, mix=0.04, bright=7000)


def gun_plasma(k):
    m = mk(k)
    p = m['pitch']
    L = 0.7
    t = t_axis(L)
    s = sweep(L, 520 * p, 110 * p, 0.5) * env(len(t), 0.004, 0.12)
    wob = 1 + 0.4 * np.sin(2 * np.pi * 28 * t)
    out = s * wob + band(noise(L), 300 * p, 3000 * p) * env(len(t), 0.002, 0.04) * 0.5
    place(out, thump(140 * p, 50 * p, 0.5, 0.08) * m['weight'], 0)
    if m['extra']:
        out += sweep(L, 1040 * p, 220 * p, 0.5) * env(len(t), 0.004, 0.08) * 0.3
    return reverb(punch(out, 1.3), t60=0.2, mix=0.05, bright=6000)


GUNS = dict(mg=gun_mg, minigun=gun_minigun, hmg=gun_hmg, cannon=gun_cannon, shotgun=gun_shotgun,
            rocket=gun_rocket, mortar=gun_mortar, grenade=gun_grenade, rail=gun_rail,
            laser=gun_laser, flame=gun_flame, arc=gun_arc, plasma=gun_plasma)


def upgraded_report(x, family, k):
    """More pressure and mechanical/electrical mass at higher MK, with a fixed peak.

    Layers start with the shot. There is no delayed copy that sounds like another
    round. The bank's common peak limit leaves headroom for several robots.
    """
    if k == 0:
        return x
    out = x.copy()
    strength = k / 5.0
    p = mk(k)['pitch']
    if family in ('mg', 'minigun', 'hmg', 'cannon', 'shotgun', 'rocket', 'mortar', 'grenade'):
        # Short low-mid pressure is audible on ordinary speakers, with a bass
        # transient below it rather than a long rumbling or ringing tail.
        dec = 0.024 + 0.012 * strength
        pressure = band(noise(0.18), 100 * p, 900 * p) * env(int(0.18 * SR), 0.0007, dec)
        place(out, pressure, 0.001, 0.10 + 0.30 * strength)
        place(out, thump(120 * p, 48 * p, 0.22, 0.022 + 0.018 * strength), 0, 0.15 + 0.35 * strength)
        if k >= 2:
            lock = band(noise(0.045), 700 * p, 2800 * p) * env(int(0.045 * SR), 0.0008, 0.008)
            place(out, lock, 0.009, 0.08 + 0.12 * strength)
    elif family != 'flame':
        # Energy guns retain an electrical identity: a magnetic impulse and
        # dense initial crackle, instead of borrowing the cannon's bolt sound.
        place(out, thump(160 * p, 65 * p, 0.24, 0.038), 0, 0.12 + 0.30 * strength)
        grain = band(noise(0.07), 1200 * p, 6500 * p) * env(int(0.07 * SR), 0.0005, 0.012)
        place(out, grain, 0.001, 0.05 + 0.12 * strength)
    return punch(out, 1.0 + 0.3 * strength)


# ------------------------------------------------------------------ the rest

def rocket_loop():
    """Flying rocket: smooth roaring whoosh with a gently wandering motor tone, 5 s."""
    L = 5.0
    t = t_axis(L)
    n = len(t)
    air = band(pink(L), 250, 4200) * 1.2
    roar = lowpass(noise(L), 260) * 1.6
    tone = np.sin(2 * np.pi * np.cumsum(180 * (1 + 0.05 * lowpass(noise(L), 3))) / SR) * 0.12
    mod = lowpass(noise(L), 6)
    mod = 1 + 0.15 * mod / (np.std(mod) + 1e-9)
    out = (air + roar + tone) * mod
    out *= env(n, 0.06, 99.0)
    return out


def explosion(size, plasma=False, fire=False):
    """Dry outdoor blast: shock front, pressure body and irregular local debris.

    The low end decays naturally. No convolution, pre-delay or delayed copies
    are baked in, so open ground cannot inherit a warehouse acoustic signature.
    """
    L = {0: 0.72, 1: 1.05, 2: 1.42}[size]
    n = int(L * SR)
    out = np.zeros(n)
    dec = {0: 0.065, 1: 0.105, 2: 0.16}[size]
    place(out, crack(0.009, 1000) * 1.25, 0)
    body = band(noise(L), 65, {0: 2900, 1: 2100, 2: 1600}[size]) * env(n, 0.0008, dec)
    out += body * 1.35
    out += thump({0: 145, 1: 110, 2: 88}[size], {0: 52, 1: 40, 2: 31}[size], L, dec * 1.5) * (1.15 + 0.28 * size)
    out += band(pink(L), 32, 220) * env(n, 0.006, dec * 1.65) * (0.24 + 0.12 * size)
    for _ in range(12 + 10 * size):
        a = rng.uniform(0.012, L * 0.72)
        grain = band(noise(0.014), 500, 5500) * env(int(0.014 * SR), 0.0004, 0.0035)
        place(out, grain, a, rng.uniform(0.06, 0.23) * np.exp(-a / (dec * 2)))
    if plasma:
        out += sweep(L, 620, 95, 0.4) * env(n, 0.001, dec * 0.8) * 0.38
        out += band(noise(L), 2300, 7200) * env(n, 0.0006, 0.028) * 0.32
    if fire:
        out += band(pink(L), 100, 1700) * env(n, 0.012, dec * 1.6, hold=0.05) * 0.65
    return highpass(punch(out, 1.6), 27)


def metal_hit(heavy):
    """A projectile hitting thick, constrained armor: crack, body, then crushed metal.

    Dense broadband transients dominate. Plate modes are quiet and heavily damped;
    isolated high partials and a reverb tail made the old hits sound like glassware.
    """
    L = 0.44 if heavy else 0.27
    n = int(L * SR)
    decay = rng.uniform(0.044, 0.058) if heavy else rng.uniform(0.020, 0.029)
    lo, hi = (90, 1700) if heavy else (180, 2800)
    out = band(noise(L), lo, hi) * env(n, 0.0007, decay) * 1.2
    place(out, band(noise(0.025), 1100, 7200) * env(int(0.025 * SR), 0.0003, 0.0035) * 0.9, 0)
    place(out, thump(rng.uniform(115, 150) if heavy else rng.uniform(190, 240),
                     55 if heavy else 100, L, decay * 0.7) * (0.65 if heavy else 0.3), 0)
    if heavy:
        out += band(noise(L), 55, 380) * env(n, 0.002, 0.065) * 0.45

    # Many weak, overlapping modes give a dense plate body without a bell note.
    fr = rng.uniform(140 if heavy else 260, 1800 if heavy else 3000, 24)
    damp = np.clip(decay * (500 / fr) ** 0.5, 0.006, 0.045)
    out += modes(L, fr, damp, rng.uniform(0.012, 0.027, len(fr))) * env(n, 0.0005, 1)
    for _ in range(6 if heavy else 3):
        at = rng.uniform(0.008, 0.11 if heavy else 0.055)
        grit = band(noise(0.022), 650, 4500) * env(int(0.022 * SR), 0.0004, 0.004)
        place(out, grit, at, rng.uniform(0.10, 0.24) * np.exp(-at / (decay * 1.6)))
    return punch(out, 1.25)


def ricochet():
    """A glancing strike with a short rough scrape; no sustained musical whistle."""
    L = 0.25
    n = int(L * SR)
    out = band(noise(L), 250, 3400) * env(n, 0.0004, 0.012) * 0.9
    place(out, band(noise(0.014), 1700, 7200) * env(int(0.014 * SR), 0.0003, 0.0025), 0)
    scrape = band(noise(0.18), rng.uniform(600, 1000), rng.uniform(3500, 5200))
    rough = lowpass(noise(0.18), 110)
    rough = np.clip(0.7 + rough * 0.25, 0.1, 1.2)
    scrape *= rough * env(len(scrape), 0.002, rng.uniform(0.025, 0.04))
    place(out, scrape, 0.006, 0.65)
    return punch(out, 1.15)


def impact_sounds():
    # A separate seed makes partial/full rebuilds identical and does not consume
    # the random stream used by gunfire, explosions or module effects.
    global rng
    previous_rng = rng
    rng = np.random.default_rng(20261127)
    try:
        for v in range(6):
            save(f'hit_metal_v{v + 1}', metal_hit(False), 0.85)
            save(f'hit_metalheavy_v{v + 1}', metal_hit(True), 0.92)
            save(f'ricochet_v{v + 1}', ricochet(), 0.8)
    finally:
        rng = previous_rng
    return 18


def debris_patter(dur, count, lo=600, hi=5000, gain=0.25):
    out = np.zeros(int(dur * SR))
    for _ in range(count):
        a = rng.uniform(0.02, dur * 0.8)
        place(out, band(noise(0.005), lo, hi) * rng.uniform(0.2, 1.0) * gain * np.exp(-a / (dur * 0.35)), a)
    return out


def concrete_hit(heavy):
    L = 0.9 if heavy else 0.5
    out = np.zeros(int(L * SR))
    place(out, crack(0.005, 1500) * (0.7 if heavy else 0.55), 0)
    place(out, band(noise(0.12), 250, 3000) * env(int(0.12 * SR), 0.0005, 0.03 if heavy else 0.015) * 1.0, 0)
    place(out, thump(160 if heavy else 240, 70, 0.3, 0.05 if heavy else 0.02) * (1.0 if heavy else 0.5), 0)
    out += debris_patter(L, 30 if heavy else 12, gain=0.3 if heavy else 0.2)
    return reverb(out, t60=0.16, mix=0.04)


def dirt_hit(heavy):
    L = 0.7 if heavy else 0.4
    out = np.zeros(int(L * SR))
    place(out, lowpass(noise(0.15), 1200) * env(int(0.15 * SR), 0.001, 0.04 if heavy else 0.02) * 1.2, 0)
    place(out, thump(110, 50, 0.4, 0.06 if heavy else 0.025) * (1.0 if heavy else 0.6), 0)
    out += debris_patter(L, 25 if heavy else 10, 400, 3500, 0.18)
    return reverb(out, t60=0.12, mix=0.03)


def part_destroyed():
    L = 0.85
    out = pad(explosion(0) * 0.65, L) + pad(metal_hit(True) * 0.85, L)
    out += pad(band(noise(0.35), 120, 1400) * env(int(0.35 * SR), 0.006, 0.07), L) * 0.15
    return highpass(punch(out, 1.15), 30)


def robot_destroyed():
    L = 1.65
    out = pad(explosion(2), L)
    place(out, metal_hit(True) * 0.65, 0.008)
    # One blast; loose fragments settle after it, without repeated delayed booms.
    out += pad(debris_patter(L, 28, 450, 4200, 0.07), L)
    return highpass(punch(out, 1.1), 27)


# ------------------------------------------------------------------ modules (shield, drones, smoke, point defence)

def shield_hit():
    """A round splashing on the force field: a glassy electric zap with a falling hum."""
    L = 0.5
    n = int(L * SR)
    out = sweep(L, rng.uniform(380, 460), 160, 0.5) * env(n, 0.002, 0.12) * 0.6
    out += band(noise(L), 1500, 6000) * env(n, 0.0005, 0.03) * 0.7
    out += modes(L, [rng.uniform(1800, 2600), rng.uniform(3200, 4200)], [0.08, 0.05], [0.18, 0.1])
    return reverb(out, t60=0.5, mix=0.25, bright=7000)


def shield_down():
    """The field collapsing: a buzzing sawtooth that winds down with a burst of static."""
    L = 1.2
    n = int(L * SR)
    t = t_axis(L)
    f = 600 * (50 / 600) ** (t / L) ** 0.6
    saw = 2 * ((np.cumsum(f) / SR) % 1.0) - 1
    out = lowpass(saw, 3000) * env(n, 0.004, 0.45) * 0.5
    out += band(noise(L), 600, 1400) * env(n, 0.002, 0.3) * 0.9
    out += debris_patter(L, 30, 2000, 8000, 0.25)
    return reverb(punch(out, 1.4), t60=0.9, mix=0.3)


def shield_up():
    """The field coming back: a rising sine swell."""
    L = 0.8
    n = int(L * SR)
    out = sweep(L, 160, 820, 0.8) * env(n, 0.15, 0.25, hold=0.25) * 0.55
    out += sweep(L, 320, 1640, 0.8) * env(n, 0.2, 0.2, hold=0.2) * 0.15
    return reverb(out, t60=0.7, mix=0.3, bright=6000)


def launch():
    """A launcher tube: pop, then a short hiss (smoke grenades, kamikaze drones)."""
    L = 0.9
    n = int(L * SR)
    out = np.zeros(n)
    place(out, thump(180, 70, 0.3, 0.03) * 1.0, 0)
    place(out, band(noise(0.06), 400, 3000) * env(int(0.06 * SR), 0.0005, 0.012) * 0.9, 0)
    hiss = band(pink(0.7), 1200, 7000) * env(int(0.7 * SR), 0.03, 0.2) * 0.6
    place(out, hiss, 0.03)
    return reverb(out, t60=0.6, mix=0.22)


def pd_shot():
    """Point-defence turret: a tight, small-calibre crack."""
    L = 0.35
    n = int(L * SR)
    out = np.zeros(n)
    place(out, crack(0.004, 2500) * 0.9, 0)
    place(out, band(noise(0.04), 1500, 7000) * env(int(0.04 * SR), 0.0003, 0.008) * 0.8, 0)
    place(out, thump(320, 160, 0.08, 0.01) * 0.35, 0)
    return reverb(out, t60=0.35, mix=0.15, bright=8000)


def repair_zap():
    """Repair beam: a soft electric buzz."""
    L = 0.4
    n = int(L * SR)
    t = t_axis(L)
    buzz = np.sign(np.sin(2 * np.pi * 120 * t)) * 0.3 + np.sin(2 * np.pi * 240 * t) * 0.3
    out = lowpass(buzz, 1800) * env(n, 0.02, 0.12, hold=0.1) * 0.6
    out += band(noise(L), 2500, 7000) * env(n, 0.01, 0.1) * 0.25
    return reverb(out, t60=0.3, mix=0.15)


def weld():
    """Patch drone welding: crackling arc."""
    L = 0.5
    out = debris_patter(L, 40, 2500, 9000, 0.6)
    out += band(noise(L), 3000, 8000) * env(int(L * SR), 0.01, 0.2) * 0.25
    return reverb(out, t60=0.3, mix=0.12)


def drone_down():
    """A drone shot out of the air: small bang and tinkling metal."""
    out = pad(explosion(0) * 0.6, 1.6)
    out += pad(metal_hit(False) * 0.7, 1.6)
    return out


def ui_beep():
    L = 0.25
    n = int(L * SR)
    t = t_axis(L)
    out = (np.sin(2 * np.pi * 880 * t) + 0.3 * np.sin(2 * np.pi * 1760 * t)) * env(n, 0.003, 0.06)
    return out


def module_sounds():
    total = 0
    for v in range(3):
        save(f'shield_hit_v{v + 1}', shield_hit(), 0.8)
        save(f'pd_shot_v{v + 1}', pd_shot(), 0.8)
        total += 2
    for v in range(2):
        save(f'launch_v{v + 1}', launch(), 0.85)
        save(f'repair_zap_v{v + 1}', repair_zap(), 0.7)
        save(f'weld_v{v + 1}', weld(), 0.7)
        save(f'drone_down_v{v + 1}', drone_down(), 0.9)
        total += 4
    save('shield_down_v1', shield_down(), 0.9)
    save('shield_up_v1', shield_up(), 0.8)
    save('ui_beep_v1', ui_beep(), 0.6)
    return total + 3


def combat_sounds():
    total = 0
    # Preserve the recorded gun bank when the general sound generator is run.
    import importlib.util
    spec = importlib.util.spec_from_file_location('robot_ballistic_audio', os.path.join(os.path.dirname(__file__), 'build_ballistic_audio.py'))
    build_ballistic_audio = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(build_ballistic_audio)
    total += build_ballistic_audio.build_bank()
    for fam, fn in GUNS.items():
        if fam in build_ballistic_audio.FAMILIES:
            continue
        for k in range(6):
            for v in range(2):
                save(f'fire_{fam}_mk{k + 1}_v{v + 1}', upgraded_report(fn(k), fam, k), peak=0.9)
                total += 1
    for v in range(2):
        save(f'expl_small_v{v + 1}', explosion(0))
        save(f'expl_medium_v{v + 1}', explosion(1))
        save(f'expl_large_v{v + 1}', explosion(2))
        save(f'expl_fire_v{v + 1}', explosion(0, fire=True))
        total += 4  # plasma, rocket and grenade hits come from make_beam_sounds.py
    for v in range(3):
        save(f'hit_concrete_v{v + 1}', concrete_hit(False), 0.85)
        save(f'hit_concreteheavy_v{v + 1}', concrete_hit(True))
        save(f'hit_dirt_v{v + 1}', dirt_hit(False), 0.8)
        total += 3
    return total


def outdoor_energy_sounds():
    """Targeted, reproducible rebuild; preserves recorded guns and impact banks."""
    global rng
    previous_rng = rng
    total = 0
    try:
        for k in range(6):
            for v in range(2):
                rng = np.random.default_rng(93210 + k * 131 + v * 17)
                save(f'fire_laser_mk{k + 1}_v{v + 1}', upgraded_report(gun_laser(k), 'laser', k), peak=0.88)
                total += 1
        for v in range(2):
            for i, (name, size, plasma, fire) in enumerate((('small', 0, False, False), ('medium', 1, False, False),
                    ('large', 2, False, False), ('plasma', 1, True, False), ('fire', 0, False, True))):
                if plasma:
                    continue  # make_beam_sounds.py owns the plasma hit; the seed index stays put for the others
                rng = np.random.default_rng(98000 + v * 151 + i * 23)
                save(f'expl_{name}_v{v + 1}', explosion(size, plasma=plasma, fire=fire), peak=0.9)
                total += 1
        rng = np.random.default_rng(99301)
        save('part_destroyed_v1', part_destroyed(), peak=0.9)
        rng = np.random.default_rng(99302)
        save('robot_destroyed_v1', robot_destroyed(), peak=0.9)
        return total + 2
    finally:
        rng = previous_rng


def main():
    total = combat_sounds()
    save('rocket_loop', rocket_loop(), peak=0.8); total += 1
    total += impact_sounds()
    import make_step_sounds  # footsteps, leg servos, reactor hum, tracks and pods: a bank of their own
    total += make_step_sounds.build()
    save('part_destroyed_v1', part_destroyed()); total += 1
    save('robot_destroyed_v1', robot_destroyed()); total += 1
    total += module_sounds()
    import make_beam_sounds  # the cutter and the rocket / grenade / plasma hits
    total += make_beam_sounds.build()
    print(f'{total} sounds written to {os.path.normpath(OUT)}')


if __name__ == '__main__':
    if len(sys.argv) > 1 and sys.argv[1] == 'ballistic':
        import build_ballistic_audio
        print(f'{build_ballistic_audio.build_bank()} ballistic reports/rotary loops written')
        print(build_ballistic_audio.validate())
    elif len(sys.argv) > 1 and sys.argv[1] == 'impacts':
        print(f'{impact_sounds()} armor impact sounds written')
    elif len(sys.argv) > 1 and sys.argv[1] == 'modules':
        print(f'{module_sounds()} module sounds written')  # only the module bank, leaves the rest untouched
    elif len(sys.argv) > 1 and sys.argv[1] == 'combat':
        print(f'{combat_sounds()} gun and explosion sounds written')
    elif len(sys.argv) > 1 and sys.argv[1] == 'outdoor_energy':
        print(f'{outdoor_energy_sounds()} dry blast/destruction and laser sounds written')
    else:
        main()
