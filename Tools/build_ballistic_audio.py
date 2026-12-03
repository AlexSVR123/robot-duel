#!/usr/bin/env python3
"""Rebuild the recorded ballistic bank and seamless rotary drives with numpy.

The CC0 source takes, provenance and hashes live in AudioSources/Ballistic.
One file is one discharge: no burst, delayed shot, indoor reverb or sub-bass
oscillator is baked into a report. Fusion tier and MK are separate dimensions.
Run with --validate for numerical checks, or --output PATH for a review render.
"""
from functools import lru_cache
from pathlib import Path
import argparse
import json
import wave
import numpy as np

SR = 44100
ROOT = Path(__file__).resolve().parent
SOURCES = ROOT / 'AudioSources' / 'Ballistic'
OUT = ROOT.parent / 'Content' / 'Audio'
FAMILIES = ('mg', 'minigun', 'hmg', 'cannon', 'shotgun', 'needler')
PROFILES = {
    # recording, takes, pitch, seconds, HP, LP, pressure decay, peak
    'mg': ('rifle', 4, 1.02, .205, 105, 14500, .032, .76),
    'minigun': ('rotary', 4, 1.00, .115, 140, 15000, .019, .65),
    'hmg': ('rifle', 4, .85, .280, 75, 13000, .048, .80),
    'cannon': ('cannon', 2, .77, .440, 55, 11500, .078, .85),
    'shotgun': ('shotgun_a', 2, .94, .335, 85, 13000, .057, .82),
    'needler': ('precision', 2, 1.10, .160, 220, 16000, .022, .72),
}


@lru_cache(maxsize=None)
def read(name):
    path = SOURCES / (name + '.wav')
    if path.read_bytes()[:7] == b'version':
        raise RuntimeError(f'{path} is a Git LFS pointer. Materialize only Tools/AudioSources/Ballistic/*.wav first.')
    with wave.open(str(path), 'rb') as w:
        assert (w.getnchannels(), w.getsampwidth(), w.getframerate()) == (1, 2, SR)
        return np.frombuffer(w.readframes(w.getnframes()), '<i2').astype(float) / 32768.


def band(x, lo, hi):
    n = 1 << int(np.ceil(np.log2(max(2, len(x) * 2))))
    f = np.maximum(np.fft.rfftfreq(n, 1 / SR), 1)
    gain = 1 / np.sqrt(1 + (lo / f) ** 4) / np.sqrt(1 + (f / hi) ** 8)
    return np.fft.irfft(np.fft.rfft(x, n) * gain, n)[:len(x)]


def fit(x, n, pitch=1.):
    return np.interp(np.arange(n) * pitch, np.arange(len(x)), x, left=0, right=0)


def density(x, lo, hi):
    """Parallel compression confined to the body; the attack stays unflattened."""
    window = np.ones(round(.003 * SR)) / round(.003 * SR)
    rms = np.sqrt(np.convolve(x * x, window, mode='same') + 1.e-8)
    return band(np.tanh(x / (.045 + rms)), lo, hi)


def finish(x, peak):
    x = band(x, 38, 18000)
    x -= np.mean(x)
    x = np.tanh(x * 1.05)
    x *= peak / max(float(abs(x).max()), 1.e-9)
    x[:9] *= np.linspace(0, 1, 9)
    fade = min(round(.018 * SR), len(x) // 5)
    x[-fade:] *= np.linspace(1, 0, fade)
    # Fade changes the mean slightly. Remove it with a window that is zero at
    # both endpoints, keeping a quiet tail and exactly zero sample boundaries.
    window = np.sin(np.linspace(0, np.pi, len(x))) ** 2
    x -= np.mean(x) * window / np.mean(window)
    return x * min(1., peak / max(float(abs(x).max()), 1.e-9))


def make(family, mk, take, tier=0):
    rng = np.random.default_rng(90500 + FAMILIES.index(family) * 1000 + mk * 10 + take)
    src, count, pitch, length, lo, hi, decay, peak = PROFILES[family]
    if family == 'shotgun' and take >= 2:
        src = 'shotgun_b'
    n = round(length * SR)
    t = np.arange(n) / SR
    strength = mk / 5.
    fusion = max(0, tier - 1)
    pitch *= (1 - .060 * strength - .028 * fusion) * (1 + rng.uniform(-.006, .006))
    raw = fit(read(f'{src}_{take % count + 1:02}'), n, pitch)
    # Distinct attack, chamber body, bolt mass and short outdoor bloom. All
    # layers start together; the recorded crack keeps the firing cadence clear.
    crack = band(raw, 1700, hi) * np.exp(-t / .008)
    gate = np.exp(-np.maximum(0, t - .009) / (decay * (1 + .14 * strength)))
    out = band(raw, lo, hi) * gate * .72 + crack * .65
    body = density(raw, max(95, lo), 2300)
    out += body * gate * (.40 + .15 * strength + .11 * fusion)
    bloom = band(raw, 350, 3600) * (1 - np.exp(-t / .002)) * np.exp(-t / (decay * 1.35))
    out += bloom * (.20 + .25 * strength)
    if family in ('hmg', 'cannon', 'shotgun') or fusion:
        heavy = fit(read(f'heavy_{take % 4 + 1:02}'), n, .85 - .05 * strength - .025 * fusion)
        # Pressure lives in the low mids, so a laptop can reproduce its weight.
        # Rotary pressure must die within its inter-shot period to avoid a drone.
        body_decay = min(decay * 1.2, .027) if family == 'minigun' else decay * 1.25
        out += density(heavy, 90 if family != 'minigun' else 160, 1500) * np.exp(-t / body_decay) * (.21 + .11 * strength + .13 * fusion)
        out += band(heavy, 65, 360) * np.exp(-t / (body_decay * .8)) * (.16 + .08 * strength)
    if fusion:
        # Separate recorded large-bore material gives II/III an audible chamber
        # and breech identity at the SAME peak ceiling as the shop/MK gun.
        chamber = fit(read(f'cannon_{take % 2 + 1:02}'), n, .97 - .07 * fusion)
        out += density(chamber, max(130, lo), 3400) * np.exp(-t / (decay * .78)) * (.15 + .13 * fusion)
        out += band(chamber, 2200, 9000) * np.exp(-t / .005) * (.12 + .09 * fusion)
    return finish(out, peak)


def motor(heavy=False):
    """Two seconds of periodic gears, armature and bearing air at reference RPM.

    Every oscillator and noise bin is periodic. No edge fade/gap is inserted:
    runtime pitch follows actual barrel speed through acceleration and coast.
    """
    n = SR * 2
    t = np.arange(n) / SR
    rng = np.random.default_rng(80402 + heavy)
    f = np.fft.rfftfreq(n, 1 / SR)
    white = np.fft.rfft(rng.normal(size=n))
    # Periodic filtered noise avoids a repeated loop seam and a tonal sci-fi whine.
    air = np.fft.irfft(white / np.sqrt(1 + (np.maximum(f, 1) / 3300) ** 8)
                       / np.sqrt(1 + (300 / np.maximum(f, 1)) ** 6), n)
    air /= max(np.std(air), 1.e-9)
    gear_hz = 36 if heavy else 48
    gear_phase = 2 * np.pi * gear_hz * t
    gears = sum(np.sin(gear_phase * h + .12 * h) / h ** .7 for h in (1, 2, 3, 5, 7, 9))
    armature = sum(np.sin(2 * np.pi * (132 if heavy else 168) * h * t + .3 * h) / h for h in (1, 2, 3, 4))
    chatter = (.62 + .38 * np.sin(gear_phase)) ** 3
    out = gears * .22 + armature * .15 + air * (.13 + .17 * chatter)
    out = np.tanh(out * 1.1)
    out -= np.mean(out)
    out *= .48 / max(abs(out).max(), 1.e-9)
    # Cut at a low-energy crossing to minimize the discrete sample-to-sample
    # change at refill. Rolling preserves all integer-period phase relationships.
    seam = int(np.argmin(abs(out) + abs(np.roll(out, 1))))
    return np.roll(out, -seam)


def save(path, x):
    with wave.open(str(path), 'wb') as w:
        w.setparams((1, 2, SR, 0, 'NONE', 'not compressed'))
        w.writeframes(np.round(x * 32767).astype('<i2').tobytes())


def build_bank(out=OUT):
    out = Path(out)
    out.mkdir(parents=True, exist_ok=True)
    total = 0
    for family in FAMILIES:
        for mk in range(6):
            for tier, count in ((0, 4), (2, 2), (3, 2)):
                for take in range(count):
                    suffix = f'_tier{tier}' if tier else ''
                    save(out / f'fire_{family}_mk{mk + 1}{suffix}_v{take + 1}.wav', make(family, mk, take, tier))
                    total += 1
    save(out / 'rotary_motor.wav', motor())
    save(out / 'rotary_motor_heavy.wav', motor(True))
    return total + 2


def validate(out=OUT):
    """Fast deterministic numerical gate; subjective/game mix review is separate."""
    out = Path(out)
    report = {'clips': 0, 'max_peak': 0., 'max_dc': 0., 'minimum_tier_difference': 1., 'loops': {}}
    for family in FAMILIES:
        for mk in range(6):
            base = None
            for tier, count in ((0, 4), (2, 2), (3, 2)):
                takes = []
                for take in range(count):
                    suffix = f'_tier{tier}' if tier else ''
                    path = out / f'fire_{family}_mk{mk + 1}{suffix}_v{take + 1}.wav'
                    with wave.open(str(path), 'rb') as w:
                        assert (w.getnchannels(), w.getsampwidth(), w.getframerate()) == (1, 2, SR), path
                        x = np.frombuffer(w.readframes(w.getnframes()), '<i2').astype(float) / 32768.
                    assert abs(len(x) / SR - PROFILES[family][3]) < 1 / SR, path
                    assert 0.60 <= max(abs(x)) <= .851, path
                    assert abs(np.mean(x)) < .00002, path
                    assert x[0] == 0 and x[-1] == 0, path
                    assert np.max(abs(x[-round(.004 * SR):])) < .015, path
                    assert np.max(abs(x[:round(.003 * SR)])) > .05, path
                    report['max_peak'] = max(report['max_peak'], float(max(abs(x))))
                    report['max_dc'] = max(report['max_dc'], float(abs(np.mean(x))))
                    report['clips'] += 1
                    takes.append(x)
                corr = np.corrcoef(takes[0], takes[1])[0, 1]
                assert corr < .98, (family, mk, tier, 'repeated takes', corr)
                if tier == 0:
                    base = takes[0]
                else:
                    difference = float(np.sqrt(np.mean((takes[0] - base) ** 2)) / np.sqrt(np.mean(base ** 2)))
                    assert difference > .12, (family, mk, tier, 'fusion must change timbre', difference)
                    report['minimum_tier_difference'] = min(report['minimum_tier_difference'], difference)
    for name in ('rotary_motor', 'rotary_motor_heavy'):
        with wave.open(str(out / (name + '.wav')), 'rb') as w:
            assert (w.getnchannels(), w.getsampwidth(), w.getframerate(), w.getnframes()) == (1, 2, SR, SR * 2)
            x = np.frombuffer(w.readframes(w.getnframes()), '<i2').astype(float) / 32768.
        step = abs(x[0] - x[-1])
        assert step < .005 and abs(np.mean(x)) < .00002 and max(abs(x)) <= .481, name
        assert step < np.percentile(abs(np.diff(x)), 90), name
        report['loops'][name] = {'seconds': len(x) / SR, 'peak': float(max(abs(x))), 'dc': float(abs(np.mean(x))), 'seam_step': float(step)}
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, default=OUT)
    parser.add_argument('--validate', action='store_true')
    args = parser.parse_args()
    print(f'{build_bank(args.output)} ballistic reports/rotary loops written to {args.output}')
    if args.validate:
        print(json.dumps(validate(args.output), indent=2))
