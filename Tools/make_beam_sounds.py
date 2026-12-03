#!/usr/bin/env python3
"""Builds the cutting-laser sounds and the per-weapon blast hits of Robot Duel (Content/Audio, 44.1 kHz mono 16-bit).

A held beam is not a gun report repeated fifteen times a second. RobotSound.cpp plays it in layers:

    cutter_start_vN      the emitter striking: a capacitor bank dumping into the tube, a rising lasing whine
    cutter_hum           the emitter running (seamless 2 s loop at the muzzle): a dense electrical drone with a
                         high resonant whine riding on it
    cutter_burn          the spot (seamless 2 s loop where the beam touches): an arc-welding crackle, boiling metal,
                         vapour hiss and spatter pops; the game raises it as the spot heats through
    cutter_stop_vN       the emitter cut off: the whine falls away, a relay clacks, the hot optics tick

Blasts used to be chosen by radius only, so a rocket, a grenade and a plasma bolt all landed as the same "medium
explosion". Each now has its own physics:

    expl_grenade_vN      a small cased charge: a very hard, bright crack and steel fragments whirring away and
                         pattering on the ground, little low end
    expl_rocket_vN       a warhead plus its unburnt propellant: a deep shove, a burning "whoomp" and a rolling tail
    expl_plasma_vN       no chemistry at all: an electric snap, a pressure "thoom" as the plasma bubble collapses,
                         a falling ionised whine, and the hiss and crackle of flash-boiled metal
    expl_plasmaheavy_vN  the heavy plasma cannon's bubble: lower, longer, more sub

    python3 Tools/make_beam_sounds.py                  rebuild these sounds only (every other file is left alone)
    python3 Tools/make_beam_sounds.py preview <dir>    render listening demos, mixed the way the game mixes them
"""
import os, subprocess, sys, wave
import numpy as np
import make_sounds as ms
from make_sounds import SR, band, lowpass, highpass, place, pad, sweep, thump, punch

TAKES = 3
LOOP_S = 2.0


def seed(*key):
    """Every clip has its own fixed random stream: rebuilding one never changes another."""
    ms.rng = np.random.default_rng(sum((i + 1) * 7919 * sum(map(ord, str(k))) for i, k in enumerate(key)))


def U(a, b):
    return ms.rng.uniform(a, b)


def noise(dur):
    return ms.rng.standard_normal(max(1, int(dur * SR)))


def env(dur, attack, decay, hold=0.0):
    return ms.env(max(1, int(dur * SR)), attack, decay, hold)


def t_axis(dur):
    return np.arange(int(dur * SR)) / SR


def slow(dur, hz, depth):
    """A smooth random wobble (1 + depth * N(0, 1)-ish) below hz."""
    m = lowpass(noise(dur), hz)
    return 1 + depth * m / (np.std(m) + 1e-9)


def crackle(dur, rate, lo, hi, tail=0.0012, heavy=1.6):
    """Arc / frying crackle: a Poisson stream of tiny clicks with heavy-tailed sizes."""
    n = int(dur * SR)
    out = np.zeros(n)
    count = ms.rng.poisson(rate * dur)
    at = ms.rng.integers(0, n, count)
    amp = ms.rng.pareto(heavy, count) + 0.2
    amp = np.minimum(amp, 8.0) * ms.rng.choice([-1, 1], count)
    np.add.at(out, at, amp)
    k = np.exp(-np.arange(int(tail * 6 * SR)) / (tail * SR))
    out = np.convolve(out, k)[:n]
    return band(out, lo, hi)


def loopable(make, dur=LOOP_S, xf=0.25):
    """Render dur + xf seconds and fold the overhang back over the start, so the last sample runs into the first."""
    x = make(dur + xf)
    n, f = int(dur * SR), int(xf * SR)
    w = 0.5 - 0.5 * np.cos(np.linspace(0, np.pi, f))
    y = x[:n].copy()
    y[:f] = x[:f] * w + x[n:n + f] * (1 - w)
    return y


# ------------------------------------------------------------------ the cutter

def cutter_hum_raw(L):
    """The emitter: a heavy mains-frequency drone, the tube's high resonant whine, and a seething plasma roar."""
    t = t_axis(L)
    n = len(t)
    wob = slow(L, 3.0, 0.004)
    f0 = 100.0 * wob
    ph = 2 * np.pi * np.cumsum(f0) / SR
    # A transformer-like buzz: odd and even harmonics, clipped a little so it sounds driven, not synthesised.
    drone = sum(np.sin(h * ph) / h ** 0.9 for h in range(1, 18))
    drone = band(np.tanh(1.8 * drone), 90, 3200) * 0.55
    drone *= 1 + 0.12 * np.sin(2 * np.pi * 7.0 * t)  # the supply's slow ripple
    # The lasing whine: two close partials beating, with a little vibrato; quiet, but it is what says "laser".
    vib = 1 + 0.003 * np.sin(2 * np.pi * 5.5 * t)
    whine = (np.sin(2 * np.pi * np.cumsum(2930 * vib) / SR) + 0.6 * np.sin(2 * np.pi * np.cumsum(2961 * vib) / SR)
             + 0.25 * np.sin(2 * np.pi * np.cumsum(5870 * vib) / SR)) * 0.075
    # The gas discharge itself: a seething broadband roar that flutters.
    roar = band(noise(L), 260, 4200) * slow(L, 25, 0.35) * 0.32
    hiss = band(noise(L), 5000, 11000) * 0.06
    zap = crackle(L, 55, 2200, 9500, tail=0.0008) * 0.06
    low = band(noise(L), 40, 160) * slow(L, 4, 0.3) * 0.25
    return drone + whine + roar + hiss + zap + low


def cutter_burn_raw(L):
    """Where the beam sits: arc-welding fry, boiling melt, vapour jetting off and spatter popping."""
    n = int(L * SR)
    t = t_axis(L)
    dens = np.clip(slow(L, 6, 0.35), 0.3, 2.0)  # the fry swells and thins like a real weld puddle
    fry = crackle(L, 1900, 1200, 9000, tail=0.0006, heavy=1.4)
    fry *= dens / dens.mean()
    fry = fry / (np.std(fry) + 1e-9) * 0.55
    sizzle = band(noise(L), 2600, 10500) * slow(L, 18, 0.45) * 0.42
    boil = band(noise(L), 120, 900) * slow(L, 9, 0.5) * 0.48
    # The arc's 100 Hz buzz under the fry.
    arc = np.tanh(2.5 * np.sin(2 * np.pi * 100 * t + 0.4 * np.sin(2 * np.pi * 300 * t))) * 0.08
    arc = band(arc, 90, 2400) * slow(L, 5, 0.3)
    out = fry + sizzle + boil + arc
    # Spatter: molten droplets blown out of the pool, each a short bright pop with a lick of hiss.
    for _ in range(int(L * 9)):
        at = U(0, L - 0.05)
        d = U(0.012, 0.03)
        pop = band(noise(d), U(900, 1800), U(5000, 9000)) * env(d, 0.0003, d / 5)
        place(out, pop, at, U(0.4, 1.3))
    return out


def cutter_hum():
    seed('cutter_hum')
    # filter before folding: a filter run over the finished loop would not know the loop goes round
    return loopable(lambda L: highpass(punch(cutter_hum_raw(L), 1.2), 35))


def cutter_burn():
    seed('cutter_burn')
    return loopable(lambda L: highpass(punch(cutter_burn_raw(L), 1.3), 60))


def cutter_start(v):
    """The emitter strikes: a heavy contactor clunk, the capacitor bank dumps in, the whine climbs to running pitch."""
    seed('cutter_start', v)
    L = 0.6
    n = int(L * SR)
    t = t_axis(L)
    out = np.zeros(n)
    place(out, band(noise(0.03), 600, 4200) * env(0.03, 0.0004, 0.005), 0, 0.8)           # contactor
    place(out, thump(U(140, 160), 48, 0.4, 0.06), 0, 0.85)                                  # capacitor shove
    # rising lasing whine: settles at the hum's 2.93 kHz so the loop takes over seamlessly
    f = 2930 * (0.35 + 0.65 * (1 - np.exp(-t / 0.07)))
    whine = np.sin(2 * np.pi * np.cumsum(f) / SR) * env(L, 0.004, 0.25, hold=0.08) * 0.28
    out += whine
    # the gas breaks down: a dense burst of crackle and a roaring discharge
    out += crackle(L, 900, 1800, 9500, tail=0.0007) * env(L, 0.002, 0.08) * 0.08
    out += band(noise(L), 220, 5000) * env(L, 0.003, 0.11) * 0.9
    out += band(noise(L), 70, 260) * env(L, 0.002, 0.07) * 0.6
    return highpass(punch(out, 1.5), 35)


def cutter_stop(v):
    """Power cut: the whine falls away, a relay drops, the hot optics tick as they cool."""
    seed('cutter_stop', v)
    L = 0.7
    n = int(L * SR)
    t = t_axis(L)
    f = 2930 * (0.25 + 0.75 * np.exp(-t / 0.09))
    out = np.sin(2 * np.pi * np.cumsum(f) / SR) * env(L, 0.001, 0.12) * 0.32
    out += band(noise(L), 300, 4000) * env(L, 0.001, 0.035) * 0.7                          # the discharge collapsing
    place(out, band(noise(0.02), 900, 5000) * env(0.02, 0.0004, 0.004), U(0.015, 0.03), 0.55)  # relay
    out += band(noise(L), 3000, 9000) * env(L, 0.05, 0.25) * 0.1                            # cooling hiss
    for _ in range(5):                                                                     # ticking optics
        d = 0.006
        place(out, band(noise(d), 3000, 9000) * env(d, 0.0002, 0.0012), U(0.12, 0.62), U(0.1, 0.3))
    return highpass(punch(out, 1.3), 40)


# ------------------------------------------------------------------ the blasts

def crack(dur, lo, gain=1.0):
    return highpass(noise(dur), lo) * env(dur, 0.00025, dur / 3) * gain


def expl_grenade(v):
    """A cased charge: the hardest crack in the bank, a tight bright body, and fragments whirring off."""
    seed('expl_grenade', v)
    L = 1.0
    n = int(L * SR)
    out = np.zeros(n)
    place(out, crack(0.007, 1400, 1.5), 0)
    out += band(noise(L), 160, 4200) * env(L, 0.0005, U(0.045, 0.055)) * 1.45
    out += thump(U(170, 190), 62, L, 0.05) * 0.9
    out += band(ms.pink(L), 45, 260) * env(L, 0.004, 0.08) * 0.22
    # fragments: short doppler zips flying past, then steel bits landing on the ground
    for _ in range(int(U(4, 7))):
        at = U(0.02, 0.18)
        d = U(0.05, 0.12)
        f0 = U(2400, 4200)
        zip_ = sweep(d, f0, f0 * U(0.45, 0.6), 1.0) * env(d, d * 0.4, d * 0.25)
        zip_ += band(noise(d), f0 * 0.6, f0 * 1.5) * env(d, d * 0.4, d * 0.25) * 0.6
        place(out, zip_, at, U(0.05, 0.12))
    for _ in range(int(U(14, 22))):
        at = U(0.12, 0.8)
        d = 0.05
        ping = ms.modes(d, [U(2500, 6500), U(4000, 9000)], [0.006, 0.004], [1.0, 0.5], 0.0)
        place(out, ping, at, U(0.02, 0.07) * np.exp(-(at - 0.12) / 0.35))
    for _ in range(18):  # grit and dirt falling back
        at = U(0.03, 0.6)
        grain = band(noise(0.012), 700, 6000) * env(0.012, 0.0004, 0.003)
        place(out, grain, at, U(0.05, 0.2) * np.exp(-at / 0.2))
    return highpass(punch(out, 1.7), 45)


def expl_rocket(v):
    """Warhead plus leftover propellant: a deep shove, a fiery whoomp swelling after it and a long rolling tail."""
    seed('expl_rocket', v)
    L = 1.6
    n = int(L * SR)
    out = np.zeros(n)
    place(out, crack(0.010, 900, 1.1), 0)
    out += band(noise(L), 55, 2200) * env(L, 0.0008, U(0.11, 0.13)) * 1.35
    out += thump(U(105, 118), 30, L, 0.17) * 2.0
    out += band(ms.pink(L), 25, 180) * env(L, 0.01, 0.32) * 0.55                    # rolling rumble
    # the propellant goes up a moment later: a soft-attack roar of burning fuel
    fire = band(ms.pink(L), 90, 1800) * env(L, 0.05, 0.22, hold=0.05) * slow(L, 14, 0.3)
    place(out, fire, U(0.015, 0.03), 0.9)
    out += crackle(L, 120, 1500, 7000, tail=0.001) * env(L, 0.03, 0.35) * 0.05     # burning bits
    for _ in range(26):
        at = U(0.02, L * 0.7)
        grain = band(noise(0.014), 500, 5000) * env(0.014, 0.0004, 0.0035)
        place(out, grain, at, U(0.06, 0.22) * np.exp(-at / 0.3))
    # the motor's own last breath: a short whoosh cut by the blast
    pre = band(noise(0.05), 400, 5000) * np.linspace(0, 1, int(0.05 * SR)) ** 2 * 0.25
    out = np.concatenate([pre, out])[:n]
    return highpass(punch(out, 1.55), 24)


def expl_plasma(v, heavy=False):
    """Plasma, not chemistry: an electric snap, the bubble's pressure collapse, a falling ionised whine, boiling metal."""
    seed('expl_plasmaheavy' if heavy else 'expl_plasma', v)
    p = 0.72 if heavy else 1.0
    L = 1.5 if heavy else 1.15
    n = int(L * SR)
    t = t_axis(L)
    out = np.zeros(n)
    # the discharge: a hard electrical snap and a burst of arcing, brighter than any explosive crack
    place(out, band(noise(0.004), 3000, 12000) * env(0.004, 0.0001, 0.0009), 0, 1.0)
    out += crackle(L, 1600, 2000, 11000, tail=0.0005) * env(L, 0.0005, 0.035 / p) * (0.08 if heavy else 0.12)
    # the bubble collapses: a soft-attack sub "thoom" (no crack front, no shock wave body)
    out += thump(95 * p, 26 * p, L, 0.16 / p) * env(L, 0.006, 99) * (1.7 if heavy else 1.4)
    out += band(noise(L), 70 * p, 520 * p) * env(L, 0.008, 0.09 / p) * 0.9
    # the ionised whine: a falling, slightly warbling tone with an FM edge
    f = (1050 * p) * np.exp(-t / (0.11 / p)) + 70 * p
    ph = 2 * np.pi * np.cumsum(f) / SR
    tone = np.sin(ph + 1.6 * np.sin(ph * 1.5)) * env(L, 0.002, 0.16 / p) * 0.42
    out += tone * (1 + 0.35 * np.sin(2 * np.pi * 31 * t))
    # the struck surface flash-boils: hiss and frying crackle, thinning out
    hiss = band(noise(L), 2800, 10000 * p) * env(L, 0.004, 0.25 / p) * slow(L, 20, 0.4) * (0.16 if heavy else 0.24)
    fry = crackle(L, 700, 1500, 9000, tail=0.0006) * env(L, 0.01, 0.3 / p) * 0.05
    out += hiss + fry
    # a little 60 Hz ionisation buzz dying away
    buzz = np.tanh(3 * np.sin(2 * np.pi * 60 * p * t)) * env(L, 0.01, 0.12 / p) * 0.12
    out += band(buzz, 55, 1500)
    return highpass(punch(out, 1.45), 22)


# ------------------------------------------------------------------ build

def save(name, x, peak):
    ms.save(name, x, peak)


def save_loop(name, x, peak):
    x = x / np.abs(x).max() * peak
    with wave.open(os.path.join(ms.OUT, name + '.wav'), 'wb') as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(SR)
        w.writeframes((np.clip(x, -1, 1) * 32767).astype('<i2').tobytes())


def build():
    os.makedirs(ms.OUT, exist_ok=True)
    total = 0
    save_loop('cutter_hum', cutter_hum(), 0.8)
    save_loop('cutter_burn', cutter_burn(), 0.8)
    total += 2
    for v in range(2):
        save(f'cutter_start_v{v + 1}', cutter_start(v), 0.85)
        save(f'cutter_stop_v{v + 1}', cutter_stop(v), 0.75)
        total += 2
    for v in range(TAKES):
        save(f'expl_grenade_v{v + 1}', expl_grenade(v), 0.9)
        save(f'expl_rocket_v{v + 1}', expl_rocket(v), 0.9)
        save(f'expl_plasma_v{v + 1}', expl_plasma(v), 0.9)
        save(f'expl_plasmaheavy_v{v + 1}', expl_plasma(v, heavy=True), 0.9)
        total += 4
    return total


# ------------------------------------------------------------------ preview (mixed as RobotSound.cpp mixes them)

class Mix:
    """The same numbers RobotSound.cpp uses for a held beam (FRobotSound::Beam)."""
    @staticmethod
    def hum(heat, twin):
        vol = (0.50 if twin else 0.42) * (0.85 + 0.15 * heat)
        pitch = (0.88 if twin else 1.0) * (1.0 + 0.05 * heat)
        return vol, pitch

    @staticmethod
    def burn(heat, metal, twin):
        vol = (0.32 + 0.68 * heat) * (1.0 if metal else 0.6) * (1.15 if twin else 1.0)
        pitch = (0.92 if twin else 1.0) * (0.9 + 0.22 * heat) * (1.0 if metal else 0.85)
        return vol, pitch

    START_VOL, STOP_VOL = 0.75, 0.6


def load(name):
    with wave.open(os.path.join(ms.OUT, name + '.wav'), 'rb') as w:
        return np.frombuffer(w.readframes(w.getnframes()), '<i2').astype(float) / 32767


def loop_curve(clip, vol, pitch):
    """Play a loop with time-varying volume and pitch (per-sample arrays), as the engine's pitch multiplier does."""
    phase = np.cumsum(pitch) % len(clip)
    return np.interp(phase, np.arange(len(clip)), clip, period=len(clip)) * vol


def smoothstep(x):
    x = np.clip(x, 0, 1)
    return x * x * (3 - 2 * x)


def beam_demo(seconds, metal, twin, moves=()):
    """Trigger held for `seconds`; the spot heats over HoldTime (1.8 s) and loses most heat when the aim moves."""
    lead, tail = 0.3, 0.9
    n = int((lead + seconds + tail) * SR)
    t = np.arange(n) / SR
    on = (t >= lead) & (t < lead + seconds)
    dwell = np.zeros(n)
    d = 0.0
    move_at = [int((lead + m) * SR) for m in moves]
    for i in range(n):
        if i in move_at:
            d *= 0.35
        d = d + 1 / SR if on[i] else 0.0
        dwell[i] = d
    heat = smoothstep(dwell / 1.8)
    # the game smooths its gains (FInterpTo 10 /s); a one-pole filter does the same here
    def follow(x, rate=10.0):
        y = np.zeros_like(x); a = 1 - np.exp(-rate / SR); s = 0.0
        for i in range(len(x)):
            s += (x[i] - s) * a; y[i] = s
        return y
    gate = follow(on.astype(float), 40.0)
    hv, hp = Mix.hum(heat, twin)
    bv, bp = Mix.burn(heat, metal, twin)
    out = loop_curve(load('cutter_hum'), follow(np.broadcast_to(hv, n).astype(float)) * gate, np.broadcast_to(hp, n))
    out += loop_curve(load('cutter_burn'), follow(np.broadcast_to(bv, n).astype(float)) * gate, np.broadcast_to(bp, n))
    s = load('cutter_start_v1') * Mix.START_VOL
    place(out, s, lead)
    e = load('cutter_stop_v1') * Mix.STOP_VOL
    place(out, e, lead + seconds)
    return out


def write_demo(path, x, gain):
    x = np.clip(x * gain, -1, 1)
    wav = path + '.wav'
    with wave.open(wav, 'wb') as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(SR)
        w.writeframes((x * 32767).astype('<i2').tobytes())
    try:
        subprocess.run(['ffmpeg', '-y', '-loglevel', 'error', '-i', wav, '-b:a', '192k', path + '.mp3'], check=True)
        os.remove(wav)
    except (OSError, subprocess.CalledProcessError):
        pass


def sequence(names, gap=0.9):
    parts = []
    for name in names:
        parts += [load(name), np.zeros(int(gap * SR))]
    return np.concatenate(parts)


def preview(out_dir, old_dir=None):
    os.makedirs(out_dir, exist_ok=True)
    demos = {}
    demos['01-cutter-on-armour-hold-4s'] = beam_demo(4.0, True, False)
    demos['02-cutter-on-armour-aim-moves'] = beam_demo(5.0, True, False, moves=(2.0, 3.4))
    demos['03-cutter-on-concrete-hold-3s'] = beam_demo(3.0, False, False)
    demos['04-twin-cutter-on-armour-hold-4s'] = beam_demo(4.0, True, True)
    if old_dir:
        keep = ms.OUT
        ms.OUT = old_dir
        demos['05-old-hits-rocket-grenade-plasma'] = sequence(['expl_medium_v1', 'expl_medium_v2', 'expl_plasma_v1'])
        ms.OUT = keep
    demos['06-new-hit-grenade-x3'] = sequence([f'expl_grenade_v{v + 1}' for v in range(TAKES)])
    demos['07-new-hit-rocket-x3'] = sequence([f'expl_rocket_v{v + 1}' for v in range(TAKES)])
    demos['08-new-hit-plasma-light-x3'] = sequence([f'expl_plasma_v{v + 1}' for v in range(TAKES)])
    demos['09-new-hit-plasma-heavy-x3'] = sequence([f'expl_plasmaheavy_v{v + 1}' for v in range(TAKES)])
    demos['10-new-hits-grenade-rocket-plasma-side-by-side'] = sequence(['expl_grenade_v1', 'expl_rocket_v1', 'expl_plasma_v1', 'expl_plasmaheavy_v1'])
    gain = 0.97 / max(np.abs(x).max() for x in demos.values())
    for name, x in demos.items():
        write_demo(os.path.join(out_dir, name), x, gain)
        print(f'{name:52s} {len(x) / SR:5.1f} s  peak {np.abs(x).max() * gain:5.2f}')


if __name__ == '__main__':
    if len(sys.argv) > 2 and sys.argv[1] == 'preview':
        preview(sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else None)
    else:
        print(f'{build()} beam and blast sounds written to {os.path.normpath(ms.OUT)}')
