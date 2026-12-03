#!/usr/bin/env python3
"""Builds the walking-machine sounds of Robot Duel (Content/Audio, 44.1 kHz mono 16-bit).

A footfall is not one clank. The game (RobotTread.cpp) plays it in layers, so that every robot sounds like its own
weight, legs and frame:

    leg_servo_<legs>_vN      the swing: the actuator carries the leg forward (walker, strider, paws)
    step_mech_<legs>_vN      the foot itself landing in stages: heel or claw, sole, toes, then the damper breathing
    step_<ground>_<w>_vN     what the ground answers: hard (asphalt, concrete, rock), soil, snow, metal;
                             w = l / m / h for a light, middle or heavy machine
    hum_<reactor>            the machine running: a looping electrical hum (light, standard, heavy reactor)
    tracks_loop, hover_loop  running gear that does not step

    python3 Tools/make_step_sounds.py                   rebuild the bank
    python3 Tools/make_step_sounds.py preview <dir>     render listening demos, mixed the way the game mixes them

The mix rules at the end of this file (class Mix) are the same numbers RobotTread.cpp uses.
"""
import os, subprocess, sys, wave
import numpy as np
import make_sounds as ms
from make_sounds import SR, band, lowpass, highpass, place, pad

TAKES = 3
GROUNDS = ('hard', 'soil', 'snow', 'metal')
LEGS = ('walker', 'strider', 'paws')
REACTORS = ('light', 'standard', 'heavy')

# A light, middle and heavy machine: where the weight thud sits, how long it lasts, how long the foot takes to load.
WEIGHT = {
    'l': dict(f0=104, f1=54, dec=0.050, body=280, gap=0.040, top=7000, knock=1.45),
    'm': dict(f0=80, f1=41, dec=0.075, body=210, gap=0.055, top=6000, knock=1.18),
    'h': dict(f0=68, f1=35, dec=0.110, body=160, gap=0.072, top=5000, knock=1.00),
}


def seed(*key):
    """Every clip has its own fixed random stream: rebuilding one never changes another."""
    ms.rng = np.random.default_rng(sum((i + 1) * 7919 * sum(map(ord, str(k))) for i, k in enumerate(key)))


def U(a, b):
    return ms.rng.uniform(a, b)


def noise(dur):
    return ms.rng.standard_normal(max(1, int(dur * SR)))


def env(dur, attack, decay, hold=0.0):
    return ms.env(max(1, int(dur * SR)), attack, decay, hold)


def burst(dur, lo, hi, attack, decay):
    """Filtered noise with a shaped start: grit, air, crumbling earth."""
    return band(noise(dur), lo, hi) * env(dur, attack, decay)


def thud(f0, f1, dur, decay, attack=0.004):
    """Weight arriving: a falling low note with a soft start (a hard start is a click, and a click is a stick)."""
    x = ms.sweep(dur, f0, f1, 0.4)
    x = 0.72 * x + 0.28 * np.tanh(2.6 * x)  # a little of the note an octave and a half up: small speakers still carry the weight
    return x * env(dur, attack, decay)


def clunk(freqs, decays, amps, scale=1.0, dur=0.3):
    """Thick steel meeting something: low, inharmonic, dead within a few hundredths of a second."""
    return ms.modes(dur, [f * scale for f in freqs], decays, amps, 0.04)


def grain_env(dur, rate0, rate1, glen):
    """Many tiny breaks, dense at first and thinning: snow crystals crushing, gravel shifting."""
    n = int(dur * SR)
    e = np.zeros(n)
    t = 0.0
    while True:
        rate = rate0 + (rate1 - rate0) * min(1.0, t / dur)
        t += ms.rng.exponential(1.0 / rate)
        if t >= dur:
            break
        g = int(glen * U(0.5, 2.0) * SR)
        i = int(t * SR)
        m = min(g, n - i)
        e[i:i + m] += U(0.3, 1.0) * np.exp(-np.arange(m) / (g / 3.0))
    return e


# ------------------------------------------------------------------ the ground's answer

def ground(kind, w):
    c = WEIGHT[w]
    L = 0.36 + c['dec'] * 2.6
    out = np.zeros(int(L * SR))
    gap = c['gap'] * U(0.9, 1.12)          # first touch -> full weight
    settle = gap + c['gap'] * U(1.1, 1.4)  # the rest of the foot rolls down
    f0, f1, dec = c['f0'] * U(0.95, 1.05), c['f1'] * U(0.95, 1.05), c['dec']
    main = thud(f0, f1, dec * 5, dec)
    whump = lowpass(noise(dec * 4), c['body']) * env(dec * 4, 0.006, dec * 0.8)
    late = thud(f0 * 1.25, f1 * 1.2, dec * 3, dec * 0.6)

    if kind == 'hard':
        place(out, burst(0.03, 700, 3200, 0.001, 0.006), 0, 0.28)                       # the edge of the foot grits
        place(out, main, gap, 1.0)
        place(out, whump, gap, 0.7)
        slab = clunk([118, 171, 247, 393], [0.050, 0.040, 0.030, 0.020], [0.35, 0.25, 0.18, 0.10], c['knock'] * U(0.94, 1.06))
        place(out, slab, gap + 0.002, 0.55)                                              # the slab knocks back, dull
        place(out, burst(0.12, 400, 2600, 0.003, 0.028), gap, 0.20)                      # grit crushed under the sole
        place(out, late, settle, 0.30)
        place(out, burst(0.06, 500, 2400, 0.002, 0.015), settle, 0.09)
        out += pad(ms.debris_patter(L, 5, 600, 3200, 0.035), L)
    elif kind == 'soil':
        place(out, burst(0.05, 120, 900, 0.004, 0.014), 0, 0.32)
        place(out, thud(f0 * 0.9, f1 * 0.9, dec * 5, dec * 1.1, 0.008), gap, 1.0)       # softer start: the earth gives
        place(out, lowpass(noise(dec * 4), c['body'] * 0.8) * env(dec * 4, 0.010, dec), gap, 1.0)
        place(out, burst(0.26, 150, 1400, 0.012, 0.065), gap, 0.30)                      # earth crumbling round the foot
        place(out, band(noise(0.22), 300, 1900) * grain_env(0.22, 240, 30, 0.006), gap + 0.01, 0.13)
        place(out, late, settle, 0.26)
        out += pad(ms.debris_patter(L, 6, 300, 1800, 0.05), L)
    elif kind == 'snow':
        place(out, band(noise(0.06), 900, 5200) * grain_env(0.06, 700, 300, 0.003), 0, 0.20)
        place(out, lowpass(thud(f0 * 0.85, f1 * 0.9, dec * 5, dec * 1.1, 0.012), 240), gap, 0.75)
        place(out, lowpass(noise(dec * 4), c['body'] * 0.7) * env(dec * 4, 0.012, dec), gap, 0.9)
        crush = 0.20 + dec
        pack = band(noise(crush), 600, 5200) * grain_env(crush, 900, 120, 0.004) * env(crush, 0.01, crush * 0.4)
        place(out, pack, gap * 0.6, 0.36)                                                # the pack compressing
        for f in (1150 * U(0.9, 1.1), 1900 * U(0.9, 1.1), 2750 * U(0.9, 1.1)):           # and creaking as it does
            place(out, band(noise(crush), f * 0.95, f * 1.05, 4.0) * env(crush, 0.03, crush * 0.3), gap, 0.045)
        place(out, band(noise(0.1), 700, 4200) * grain_env(0.1, 500, 100, 0.004), settle, 0.14)
    elif kind == 'metal':
        k = c['knock'] * U(0.94, 1.06)
        place(out, clunk([352, 587, 911, 1403], [0.045, 0.036, 0.028, 0.018], [0.4, 0.3, 0.2, 0.1], k), 0, 0.26)
        place(out, main, gap, 0.8)
        deck = clunk([64, 97, 143, 211, 318, 467], [0.22, 0.20, 0.16, 0.12, 0.09, 0.06], [0.5, 0.4, 0.3, 0.22, 0.15, 0.1], k, 0.6)
        place(out, deck, gap, 0.8)                                                       # a hollow deck booming under it
        rattle = band(noise(0.25), 1500, 5000) * env(0.25, 0.004, 0.06) * (0.5 + 0.5 * np.sin(2 * np.pi * 61 * ms.t_axis(0.25)))
        place(out, rattle, gap + 0.01, 0.07)
        place(out, clunk([143, 211, 318], [0.12, 0.09, 0.06], [0.4, 0.3, 0.2], k * 1.1, 0.3), settle, 0.3)
    out = lowpass(ms.punch(out, 1.2), c['top'], 1.5)
    return ms.reverb(out, t60=0.22, mix=0.05, bright=2500)


# ------------------------------------------------------------------ the foot's own mechanism

def hiss(dur, lo, hi, attack, decay):
    return burst(dur, lo, hi, attack, decay)


def mech(legs):
    if legs == 'walker':
        # heel plate, then the sole takes the weight, then two toe plates; the damper breathes in and lets go
        out = np.zeros(int(0.52 * SR))
        gap = 0.062 * U(0.9, 1.1)
        plate = ([212, 347, 541, 823], [0.045, 0.035, 0.028, 0.020], [0.5, 0.35, 0.25, 0.15])
        place(out, clunk(*plate, U(0.96, 1.04)), 0, 0.62)
        place(out, burst(0.02, 600, 2500, 0.0008, 0.004), 0, 0.10)
        place(out, clunk(*plate, 0.72 * U(0.96, 1.04)), gap, 1.0)
        place(out, thud(140, 80, 0.12, 0.028, 0.002), gap, 0.5)
        place(out, thud(260, 180, 0.05, 0.012, 0.001), gap + 0.028, 0.18)                # the ankle joint taking up its slack
        place(out, clunk(*plate, 1.5 * U(0.95, 1.05), 0.15), gap + 0.07, 0.26)
        place(out, clunk(*plate, 1.62 * U(0.95, 1.05), 0.15), gap + 0.095, 0.20)
        place(out, hiss(0.25, 1400, 6000, 0.012, 0.065), gap + 0.008, 0.20)              # damper compressing
        groan = sum(ms.sweep(0.22, 95 * h, 62 * h) / h for h in (1, 2, 3, 4))
        place(out, lowpass(groan, 420) * env(0.22, 0.03, 0.075), gap + 0.01, 0.13)       # oil forced through the strut
        place(out, hiss(0.2, 700, 3200, 0.03, 0.07), 0.29 + U(0, 0.03), 0.10)            # and the valve letting go
        return out
    if legs == 'strider':
        # two claws close on the ground one after the other, the heel spur follows; a long-stroke spring strut sighs
        out = np.zeros(int(0.44 * SR))
        claw = ([430, 690, 1010, 1650], [0.030, 0.025, 0.020, 0.012], [0.5, 0.35, 0.25, 0.12])
        place(out, clunk(*claw, U(0.95, 1.05), 0.15), 0, 0.5)
        place(out, clunk(*claw, 0.88 * U(0.95, 1.05), 0.15), 0.038 * U(0.85, 1.15), 0.6)
        place(out, thud(190, 105, 0.1, 0.022, 0.002), 0.04, 0.4)
        place(out, clunk(*claw, 1.3 * U(0.95, 1.05), 0.12), 0.10 * U(0.9, 1.1), 0.24)
        place(out, ms.sweep(0.09, 620, 240) * env(0.09, 0.004, 0.028), 0.045, 0.10)      # the spring taking the load
        place(out, hiss(0.3, 1600, 6000, 0.02, 0.09), 0.05, 0.10)
        place(out, burst(0.015, 2500, 6000, 0.0005, 0.003), 0.30 + U(0, 0.02), 0.07)     # latch
        return out
    # paws: a padded front foot and the rear one a moment later, claws ticking, a short puff from a small damper
    out = np.zeros(int(0.36 * SR))
    for at, k in ((0.0, 1.0), (0.065 * U(0.85, 1.15), 0.9)):
        place(out, thud(210 * k, 118 * k, 0.1, 0.020, 0.003), at, 0.6)
        place(out, lowpass(noise(0.06), 700) * env(0.06, 0.003, 0.016), at, 0.4)
        for j in range(3):
            place(out, burst(0.01, 2200, 6500, 0.0004, 0.002), at + 0.004 + 0.008 * j + U(0, 0.003), 0.07)
        place(out, clunk([520, 880, 1400], [0.02, 0.015, 0.01], [0.4, 0.3, 0.2], k * U(0.95, 1.05), 0.1), at + 0.018, 0.14)
    place(out, hiss(0.15, 900, 3500, 0.015, 0.045), 0.03, 0.08)
    return out


def servo(legs):
    """The swing. A big geared motor spins up and brakes; oil moves; the joint unlocks first and latches last."""
    dur, f_a, f_b, f_c, gear, flow = {
        'walker': (0.26, 150, 268, 182, 47, 0.14),
        'strider': (0.22, 205, 400, 262, 61, 0.11),
        'paws': (0.16, 268, 490, 330, 79, 0.08)}[legs]
    t = ms.t_axis(dur)
    x = t / dur
    f = np.where(x < 0.45, f_a + (f_b - f_a) * np.sin(np.pi * x / 0.9) ** 2, f_c + (f_b - f_c) * np.cos(np.pi * (x - 0.45) / 1.1) ** 2)
    f = f * (1 + 0.012 * lowpass(noise(dur), 30))
    ph = 2 * np.pi * np.cumsum(f) / SR
    whine = sum(a * np.sin(h * ph + p) for h, a, p in ((0.5, 0.35, 0.0), (1, 0.6, 0.3), (2, 0.34, 1.1), (3, 0.2, 2.0), (5, 0.08, 0.7)))
    whine = np.tanh(whine * 1.4)                                                         # loaded gears are not a pure tone
    whine *= 1 + 0.3 * np.sin(2 * np.pi * gear * t)                                      # tooth ripple
    shape = np.clip(x / 0.12, 0, 1) ** 0.7 * np.clip((1 - x) / 0.22, 0, 1)
    out = band(whine, 110, 3200) * shape
    out += band(noise(dur), 500, 2600) * shape * flow * 3.0
    place(out, burst(0.012, 900, 3500, 0.0005, 0.003), 0, 0.5)                           # unlock
    place(out, clunk([900, 1400, 2300], [0.008, 0.006, 0.004], [0.5, 0.35, 0.2], U(0.95, 1.05), 0.03), dur - 0.03, 0.9)  # latch
    return out


# ------------------------------------------------------------------ loops (seamless: everything repeats within the length)

def cband(x, lo, hi, order=2.0):
    """Circular band filter: the result loops as cleanly as the input."""
    X = np.fft.rfft(x)
    f = np.maximum(np.fft.rfftfreq(len(x), 1 / SR), 1.0)
    a = 1 / (1 + (lo / f) ** (2 * order)) if lo > 0 else 1.0
    b = 1 / (1 + (f / hi) ** (2 * order)) if hi > 0 else 1.0
    y = np.fft.irfft(X * np.sqrt(a * b), len(x))
    return y / (np.sqrt(np.mean(y ** 2)) + 1e-12)


def hum(reactor):
    """Not an engine that burns anything: windings, a field, pumps and cooling air. Partials sit on multiples of
    1 / length, with close neighbours, so the hum beats slowly and still loops."""
    L = 4.0
    n = int(L * SR)
    t = np.arange(n) / SR
    f0, whine, air, rumble = {'light': (73.0, 612.0, 0.050, 0.10), 'standard': (55.0, 437.25, 0.036, 0.16), 'heavy': (41.0, 311.0, 0.028, 0.26)}[reactor]
    out = np.zeros(n)
    for h, a in ((1, 1.0), (2, 0.66), (3, 0.44), (4, 0.30), (5, 0.20), (6, 0.13), (7, 0.08), (8, 0.06), (10, 0.03)):
        out += a * np.sin(2 * np.pi * f0 * h * t + h * 0.7)
    for f, a in ((f0 + 0.5, 0.5), (2 * f0 + 0.75, 0.32), (3 * f0 - 0.5, 0.2), (4 * f0 + 1.25, 0.1)):
        out += a * np.sin(2 * np.pi * f * t + f)
    out /= 2.6
    vib = 1 + 0.004 * np.sin(2 * np.pi * 0.5 * t) + 0.002 * np.sin(2 * np.pi * 1.25 * t)
    ph = 2 * np.pi * np.cumsum(whine * vib) / SR
    ph *= round(ph[-1] / (2 * np.pi)) / (ph[-1] / (2 * np.pi))                           # whole turns: no click at the seam
    out += 0.030 * np.sin(ph) + 0.012 * np.sin(2 * ph + 1.0)
    out += cband(noise(L), 28, 95) * rumble * 0.5
    out += cband(noise(L), 180, 1500) * air * (1 + 0.25 * np.sin(2 * np.pi * 0.25 * t))
    out += cband(noise(L), 2000, 5200) * air * 0.22
    return out


def tracks_loop():
    L = 2.0
    n = int(L * SR)
    t = np.arange(n) / SR
    out = cband(noise(L), 35, 190) * 0.30 * (1 + 0.4 * np.sin(2 * np.pi * 12 * t))       # sprockets and road wheels
    links = 24
    for i in range(links):                                                               # each link slapping down
        k = U(0.85, 1.2)
        c = clunk([310, 520, 870, 1380], [0.022, 0.018, 0.012, 0.008], [0.5, 0.35, 0.22, 0.1], k, 0.09) * U(0.55, 1.0)
        c = c + pad(thud(150 * k, 90, 0.06, 0.015, 0.001), 0.09) * 0.5
        at = int((i + U(-0.12, 0.12)) / links * n) % n
        idx = (at + np.arange(len(c))) % n
        np.add.at(out, idx, c * 0.33)
    sq = cband(noise(L), 2300, 2900, 4.0) * np.clip(np.sin(2 * np.pi * 1.5 * t + 1.0), 0, 1) ** 3
    out += sq * 0.035                                                                    # a dry pin squealing now and then
    out += cband(noise(L), 600, 3000) * 0.05
    return out


def hover_loop():
    L = 3.0
    n = int(L * SR)
    t = np.arange(n) / SR
    out = cband(noise(L), 120, 2400, 1.5) * 0.30 * (1 + 0.15 * np.sin(2 * np.pi * 7 * t) + 0.1 * np.sin(2 * np.pi * (1 / 3) * t))
    for h, a in ((1, 0.22), (2, 0.12), (3, 0.07), (4, 0.04)):                            # blade pass
        out += a * np.sin(2 * np.pi * 186 * h * t + h) * (1 + 0.2 * np.sin(2 * np.pi * (2 / 3) * t + h))
    out += 0.03 * np.sin(2 * np.pi * 1412 * t) + 0.02 * np.sin(2 * np.pi * 1415 * t)
    out += cband(noise(L), 3000, 8000) * 0.04
    out += 0.25 * np.sin(2 * np.pi * 62 * t) + 0.12 * np.sin(2 * np.pi * (62 + 2 / 3) * t)
    return out


def save_loop(name, x, peak):
    x = x / np.abs(x).max() * peak
    with wave.open(os.path.join(ms.OUT, name + '.wav'), 'wb') as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(SR)
        w.writeframes((np.clip(x, -1, 1) * 32767).astype('<i2').tobytes())


# The loudest layer of each ground is normalised to a peak; brighter grounds get a lower one so they are not louder to the ear.
GROUND_PEAK = {'hard': 0.86, 'soil': 0.68, 'snow': 0.46, 'metal': 0.86}
MECH_PEAK = {'walker': 0.80, 'strider': 0.62, 'paws': 0.60}
SERVO_PEAK = {'walker': 0.60, 'strider': 0.55, 'paws': 0.50}


def build():
    total = 0
    for g in GROUNDS:
        for w in WEIGHT:
            for v in range(TAKES):
                seed('ground', g, w, v)
                ms.save(f'step_{g}_{w}_v{v + 1}', ground(g, w), GROUND_PEAK[g]); total += 1
    for l in LEGS:
        for v in range(TAKES):
            seed('mech', l, v)
            ms.save(f'step_mech_{l}_v{v + 1}', mech(l), MECH_PEAK[l]); total += 1
        for v in range(2):
            seed('servo', l, v)
            ms.save(f'leg_servo_{l}_v{v + 1}', servo(l), SERVO_PEAK[l]); total += 1
    for r in REACTORS:
        seed('hum', r)
        save_loop(f'hum_{r}', hum(r), 0.70); total += 1
    seed('tracks'); save_loop('tracks_loop', tracks_loop(), 0.80); total += 1
    seed('hover'); save_loop('hover_loop', hover_loop(), 0.70); total += 1
    for v in range(3):                                                                   # the single clank this bank replaces
        old = os.path.join(ms.OUT, f'step_v{v + 1}.wav')
        if os.path.exists(old):
            os.remove(old)
    return total


# ------------------------------------------------------------------ the game's mix (keep in step with RobotTread.cpp)

class Mix:
    @staticmethod
    def k(mass):                # 0 at 20 t .. 1 at 90 t
        return min(1.0, max(0.0, (mass - 20.0) / 70.0))

    @staticmethod
    def weight(mass):
        return 'l' if mass < 38 else 'm' if mass < 60 else 'h'

    @staticmethod
    def within(mass):           # 0..1 inside its weight class
        lo, hi = {'l': (20, 38), 'm': (38, 60), 'h': (60, 90)}[Mix.weight(mass)]
        return min(1.0, max(0.0, (mass - lo) / (hi - lo)))

    @staticmethod
    def voice(chassis):         # every frame is tuned a little differently: 0.94 .. 1.06
        h = 0
        for ch in chassis:
            h = (h * 31 + ord(ch)) & 0xffff
        return 0.94 + 0.12 * (h % 1000) / 999.0

    @staticmethod
    def cadence_gain(steps_per_s):   # a quick patter is quieter per step than a slow tread
        return min(1.0, max(0.7, 1.15 - 0.06 * steps_per_s))

    @staticmethod
    def ground(mass, chassis, steps_per_s):
        k = Mix.k(mass)
        return (0.30 + 0.34 * k) * Mix.cadence_gain(steps_per_s), Mix.voice(chassis) * (1.05 - 0.10 * Mix.within(mass))

    @staticmethod
    def mech(mass, chassis, steps_per_s):
        k = Mix.k(mass)
        return (0.20 + 0.16 * k) * Mix.cadence_gain(steps_per_s), Mix.voice(chassis) * (1.14 - 0.30 * k)

    @staticmethod
    def servo(mass, chassis, legs, swing_s):
        k = Mix.k(mass)
        base = {'walker': 0.26, 'strider': 0.22, 'paws': 0.16}[legs]
        return 0.10 + 0.08 * k, Mix.voice(chassis) * min(1.5, max(0.75, base / swing_s)) * (1.08 - 0.20 * k)

    @staticmethod
    def hum(mass, chassis, load):
        k = Mix.k(mass)
        return (0.16 + 0.14 * k) * (0.6 + 0.4 * load), Mix.voice(chassis) * (1.12 - 0.24 * k) * (0.94 + 0.14 * load)


# ------------------------------------------------------------------ listening demos

def load(name):
    with wave.open(os.path.join(ms.OUT, name + '.wav'), 'rb') as w:
        return np.frombuffer(w.readframes(w.getnframes()), '<i2').astype(float) / 32767.0


def repitch(x, pitch):
    n = int(len(x) / pitch)
    return np.interp(np.arange(n) * pitch, np.arange(len(x)), x)


def stride(speed, hip):
    """Footfalls per second and the length of one swing, as ARobotPawn::UpdateGait walks."""
    a = hip * 0.33 * min(1.0, max(0.35, speed / 7.0))
    freq = speed / (4.0 * a)
    return 2.0 * freq, 0.5 / freq


def walk(seconds, legs, mass, chassis, hip, speed, grounds, reactor, r, with_hum=True):
    """A robot walking past the microphone for `seconds`; `grounds` are crossed one after the other."""
    n = int(seconds * SR)
    out = np.zeros((n, 2))
    steps, swing = stride(speed, hip)
    w = Mix.weight(mass)

    def put(x, at, vol, pan):
        i = int(at * SR)
        if i >= n or i < 0:
            return
        m = min(len(x), n - i)
        out[i:i + m, 0] += x[:m] * vol * (1 - 0.35 * pan)
        out[i:i + m, 1] += x[:m] * vol * (1 + 0.35 * pan)

    t, side = 0.25, 0
    while t < seconds - 0.6:
        pan = -0.6 if side == 0 else 0.6
        g = grounds[min(len(grounds) - 1, int(t / seconds * len(grounds)))]
        v, p = Mix.ground(mass, chassis, steps)
        put(repitch(load(f'step_{g}_{w}_v{r.integers(1, TAKES + 1)}'), p * (1 + r.uniform(-0.05, 0.05))), t, v, pan)
        v, p = Mix.mech(mass, chassis, steps)
        put(repitch(load(f'step_mech_{legs}_v{r.integers(1, TAKES + 1)}'), p * (1 + r.uniform(-0.04, 0.04))), t, v, pan)
        v, p = Mix.servo(mass, chassis, legs, swing)
        put(repitch(load(f'leg_servo_{legs}_v{r.integers(1, 3)}'), p * (1 + r.uniform(-0.03, 0.03))), t, v, pan)  # the other leg lifts off as this one lands
        t += 1.0 / steps
        side ^= 1
    if with_hum:
        v, p = Mix.hum(mass, chassis, 0.8)
        h = repitch(load(f'hum_{reactor}'), p)
        h = np.tile(h, int(np.ceil(n / len(h))))[:n]
        fade = np.minimum(1, np.minimum(np.arange(n), n - np.arange(n)) / (0.3 * SR))
        out += (h * v * fade)[:, None]
    return out


def old_walk(seconds, mass, hip, speed, r):
    """What the game did before: one clank, at full volume for most robots, and twice as often as the stride."""
    n = int(seconds * SR)
    out = np.zeros((n, 2))
    steps, _ = stride(speed, hip)
    steps *= 2.0
    clips = [load(f'step_v{i}') for i in (1, 2, 3)]
    t, side = 0.25, 0
    while t < seconds - 0.6:
        x = repitch(clips[r.integers(0, 3)], 1 + r.uniform(-0.07, 0.07))
        i = int(t * SR); m = min(len(x), n - i)
        pan = -0.6 if side == 0 else 0.6
        vol = min(1.0, max(0.3, mass / 45.0))
        out[i:i + m, 0] += x[:m] * vol * (1 - 0.35 * pan)
        out[i:i + m, 1] += x[:m] * vol * (1 + 0.35 * pan)
        t += 1.0 / steps
        side ^= 1
    return out


def a_weighted_db(x):
    """Rough loudness: A-weighted RMS in dB (mono mix)."""
    if x.ndim == 2:
        x = x.mean(axis=1)
    X = np.fft.rfft(x)
    f = np.maximum(np.fft.rfftfreq(len(x), 1 / SR), 1.0)
    ra = (12194 ** 2 * f ** 4) / ((f ** 2 + 20.6 ** 2) * np.sqrt((f ** 2 + 107.7 ** 2) * (f ** 2 + 737.9 ** 2)) * (f ** 2 + 12194 ** 2))
    y = np.fft.irfft(X * ra * 1.2589, len(x))
    return 20 * np.log10(np.sqrt(np.mean(y ** 2)) + 1e-12)


def centroid(x):
    if x.ndim == 2:
        x = x.mean(axis=1)
    X = np.abs(np.fft.rfft(x)) ** 2
    f = np.fft.rfftfreq(len(x), 1 / SR)
    return float((X * f).sum() / (X.sum() + 1e-12))


def write_demo(path, x, gain):
    x = np.clip(x * gain, -1, 1)
    wav = path + '.wav'
    with wave.open(wav, 'wb') as w:
        w.setnchannels(2); w.setsampwidth(2); w.setframerate(SR)
        w.writeframes((x * 32767).astype('<i2').tobytes())
    try:
        subprocess.run(['ffmpeg', '-y', '-loglevel', 'error', '-i', wav, '-b:a', '192k', path + '.mp3'], check=True)
        os.remove(wav)
    except (OSError, subprocess.CalledProcessError):
        pass


def preview(out_dir, old_dir=None):
    os.makedirs(out_dir, exist_ok=True)
    r = np.random.default_rng(7)
    demos = {}
    if old_dir:
        keep = ms.OUT
        ms.OUT = old_dir
        demos['00-old-brawler-55t'] = old_walk(8, 55, 2.5, 8.0, r)
        ms.OUT = keep
    # legs, tonnes, frame, hip m, speed m/s, grounds, reactor
    demos['01-new-brawler-55t-walker-asphalt'] = walk(8, 'walker', 55, 'brawler', 2.5, 8.0, ['hard'], 'standard', r)
    demos['02-new-titan-88t-walker-asphalt'] = walk(8, 'walker', 88, 'titan', 2.9, 5.8, ['hard'], 'heavy', r)
    demos['03-new-scout-27t-strider-asphalt'] = walk(8, 'strider', 27, 'scout', 2.58, 10.5, ['hard'], 'light', r)
    demos['04-new-panther-26t-paws-soil'] = walk(8, 'paws', 26, 'panther', 1.7, 11.0, ['soil'], 'light', r)
    demos['05-new-juggernaut-72t-grounds-asphalt-soil-snow-metal'] = walk(16, 'walker', 72, 'juggernaut', 2.7, 6.5, ['hard', 'soil', 'snow', 'metal'], 'heavy', r)
    demos['06-new-titan-88t-slow-walk-no-hum'] = walk(8, 'walker', 88, 'titan', 2.9, 3.0, ['hard'], 'heavy', r, with_hum=False)
    n = int(4 * SR)
    hums = []
    for reactor, mass, frame in (('light', 27, 'scout'), ('standard', 55, 'brawler'), ('heavy', 88, 'titan')):
        v, p = Mix.hum(mass, frame, 0.3)
        h = repitch(load(f'hum_{reactor}'), p)
        h = np.tile(h, 3)[:n] * v * np.minimum(1, np.minimum(np.arange(n), n - np.arange(n)) / (0.3 * SR))
        hums.append(h)
    h = np.concatenate(hums)
    demos['07-hum-only-light-standard-heavy-x4-louder'] = np.stack([h, h], axis=1) * 4.0
    gain = 0.97 / max(np.abs(x).max() for x in demos.values())                           # one gain for all: loudness stays comparable
    for name, x in demos.items():
        write_demo(os.path.join(out_dir, name), x, gain)
        print(f'{name:58s} peak {np.abs(x).max() * gain:5.2f}  A-weighted {a_weighted_db(x * gain):6.1f} dB  centroid {centroid(x):6.0f} Hz')


if __name__ == '__main__':
    if len(sys.argv) > 2 and sys.argv[1] == 'preview':
        preview(sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else None)
    else:
        print(f'{build()} walking sounds written to {os.path.normpath(ms.OUT)}')
