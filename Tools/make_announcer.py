"""Make the announcer's voice lines (Content/Audio/Announcer/*.wav, issue #146).

The lines are our own short calls, read by an open text-to-speech model and then
reshaped into a deep, commanding arena voice. Nothing here comes from another game's
announcer.

Voice: Kokoro-82M (Apache-2.0, https://huggingface.co/hexgrad/Kokoro-82M) through the
kokoro-onnx package (MIT). Three English male styles (am_onyx, am_fenrir, am_michael)
are blended into one voice of our own, so the result is no single stock voice.

Delivery: the WORLD vocoder (pyworld, MIT; WORLD itself modified BSD) takes the read
apart into pitch, spectral envelope and breath, and puts it back together:
  - a low voice: about 68 Hz at rest, formants 20% lower (a bigger chest and throat);
  - the stress on the first syllable: the highest, loudest and longest part of the line,
    the rest steps down and hurries;
  - effort that grows with the size of the moment (LINES: 0 calm .. 3 near a shout),
    and a heavy sinking delivery for bad news ("down");
  - density: less breath noise, two slightly detuned doubles, a quiet octave-below layer,
    tube-like saturation, an exciter, parallel compression and a peak limiter;
  - the room of a large hall.

Setup, once:

    python -m venv .venv && .venv/bin/pip install kokoro-onnx soundfile numpy scipy pyworld "setuptools<81"
    curl -LO https://github.com/thewh1teagle/kokoro-onnx/releases/download/model-files-v1.0/kokoro-v1.0.onnx
    curl -LO https://github.com/thewh1teagle/kokoro-onnx/releases/download/model-files-v1.0/voices-v1.0.bin

Run:

    .venv/bin/python Tools/make_announcer.py --model kokoro-v1.0.onnx --voices voices-v1.0.bin
    .venv/bin/python Tools/make_announcer.py ... --only kill,payback      # a few lines again
    .venv/bin/python Tools/make_announcer.py ... --preview preview.wav    # every line in a row

The game reads Content/Audio/Announcer/<id>.wav at run time (RobotAnnouncer.cpp); a line
that is missing is simply not spoken. 44.1 kHz, 16-bit mono, peaks at -1 dBFS.
"""
from pathlib import Path
import argparse
import sys
import warnings

import numpy as np
import soundfile as sf
from scipy import signal

warnings.filterwarnings("ignore", message=".*pkg_resources.*")
import pyworld as pw  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "Content" / "Audio" / "Announcer"
RATE = 44100

# id -> (text, delivery speed, intensity 0..3, mood). The id is the file name and the key the game uses
# (FRobotHitCallouts::VoiceLine). Keep the calls short: the fight goes on under them. Intensity follows the size of the
# moment: a single kill punches, a run of kills and the top streak are close to a shout. "down" is for bad news.
LINES = {
    "engage": ("Engage!", 1.0, 2.0, "hype"),
    "kill": ("Scrapped!", 1.0, 1.0, "hype"),
    "multi2": ("Double scrap!", 1.04, 2.0, "hype"),
    "multi3": ("Triple scrap!", 1.04, 2.5, "hype"),
    "multi4": ("Scrap storm!", 1.0, 3.0, "hype"),
    "first": ("First strike!", 1.02, 2.0, "hype"),
    "streak3": ("Heavy metal!", 1.0, 2.0, "hype"),
    "streak5": ("War machine!", 1.0, 2.5, "hype"),
    "streak7": ("Doomsday!", 0.96, 3.0, "hype"),
    "streak_end": ("Streak broken!", 1.04, 1.5, "hype"),
    "payback": ("Payback!", 1.0, 2.0, "hype"),
    "last_standing": ("Last one standing!", 1.06, 2.5, "hype"),
    "held_line": ("Held the line!", 1.02, 2.0, "hype"),
    "point_taken": ("Point secured!", 1.04, 1.5, "hype"),
    "point_lost": ("Point lost!", 1.02, 1.0, "down"),
    "burst2": ("Shredding!", 1.0, 1.5, "hype"),
    "burst3": ("Meltdown!", 0.98, 2.5, "hype"),
    "arm_off": ("Arm off!", 1.0, 1.0, "hype"),
    "leg_off": ("Leg down!", 1.0, 1.0, "hype"),
    "gun_off": ("Gun down!", 1.0, 1.0, "hype"),
    "disarmed": ("Disarmed!", 1.0, 1.5, "hype"),
    "cockpit": ("Cockpit breach!", 1.04, 1.5, "hype"),
    "victory": ("Victory!", 0.96, 3.0, "hype"),
    "defeat": ("Defeat!", 0.96, 1.0, "down"),
}

BLEND = {"am_onyx": 0.45, "am_fenrir": 0.35, "am_michael": 0.20}
BASE_SPEED = 1.12        # a quick, clipped read
BASE_HZ = 68.0           # the voice at rest
FORMANT = 0.80           # formants this much lower: a bigger chest and throat
FP = 5.0                 # WORLD frame period, ms


def synth(kokoro, text, speed):
    style = sum(kokoro.get_voice_style(name) * weight for name, weight in BLEND.items())
    audio, rate = kokoro.create(text, voice=style.astype(np.float32), speed=BASE_SPEED * speed, lang="en-us")
    return np.asarray(audio, dtype=np.float64), rate


# ---------------------------------------------------------------- delivery (WORLD)

def voiced_runs(f0, min_len=4, gap=3):
    """Stretches of voiced frames, short gaps bridged."""
    runs, i, n = [], 0, len(f0)
    while i < n:
        if f0[i] > 0:
            j = i
            while j < n and f0[j] > 0:
                j += 1
            if runs and i - runs[-1][1] <= gap:
                runs[-1][1] = j
            else:
                runs.append([i, j])
            i = j
        else:
            i += 1
    return [r for r in runs if r[1] - r[0] >= min_len]


def interp(points, u):
    xs, ys = zip(*points)
    return np.interp(u, xs, ys)


def warp(pos, arr):
    """arr (frames first) read at fractional frame positions."""
    i0 = np.floor(pos).astype(int)
    i1 = np.minimum(i0 + 1, len(arr) - 1)
    w = pos - i0
    if arr.ndim == 2:
        w = w[:, None]
    return (1 - w) * arr[i0] + w * arr[i1]


def deliver(x, fs, intensity, mood):
    """The read, re-spoken: low, stressed on the first syllable, with effort that follows intensity (0..3)."""
    level = float(intensity) / 3.0
    x = np.ascontiguousarray(x, dtype=np.float64)
    f0, t = pw.harvest(x, fs, f0_floor=50, f0_ceil=400, frame_period=FP)
    sp = pw.cheaptrick(x, f0, t, fs)
    ap = pw.d4c(x, f0, t, fs)
    n = len(f0)
    runs = voiced_runs(f0)
    voiced = f0 > 0
    if not runs:
        return x
    idx = np.arange(n)
    semis = np.zeros(n)
    semis[voiced] = 12 * np.log2(f0[voiced])
    # keep a little of the model's own movement, without its falling statement
    slope, offset = np.polyfit(idx[voiced], semis[voiced], 1)
    detail = np.clip(semis - (slope * idx + offset), -3, 3) * 0.3
    base = 12 * np.log2(BASE_HZ)
    # the first syllable ends at the first dip in loudness after a quarter of the line
    start, end = runs[0][0], runs[-1][1]
    span = max(1, end - start)
    energy = np.convolve(np.log(np.sum(sp, axis=1) + 1e-12), np.ones(5) / 5, mode="same")
    lo, hi = start + int(.22 * span), start + int(.55 * span)
    cut = lo + int(np.argmin(energy[lo:hi])) if hi > lo + 2 else start + int(.4 * span)
    ub = (cut - start) / span
    u = np.clip((idx - start) / span, 0, 1)
    first = idx < cut
    if mood == "hype":
        accent, fall, lift = 2.5 + 3.5 * level, 3.0 + 3.0 * level, 0.3 + 1.0 * level
        target = lift + interp([(0, accent * .7), (ub * .2, accent), (ub * .85, accent * .9),
                                (min(1, ub + .06), accent * .3), (1, accent * .3 - fall)], u)
        stretch = np.where(first, 1.0 + .3 * level, .88)
        gain_db = np.where(first, 3.0, -2.5)
        effort = np.where(first, level, .45 * level)
    else:  # down: a heavy, sinking line
        target = interp([(0, .5), (ub, 0.0), (min(1, ub + .06), -2.0), (1, -6.0)], u)
        stretch = np.where(first, 1.1, .95)
        gain_db = np.where(first, 2.0, -1.5)
        effort = np.zeros(n)
    new_semis = np.where(voiced, base + target + detail, 0.0)
    # time: the stressed syllable takes its time, the rest hurries
    pos, p = [], 0.0
    while p < n - 1:
        pos.append(p)
        p += 1.0 / stretch[int(p)]
    pos = np.array(pos)
    sp2, ap2 = warp(pos, sp), warp(pos, ap)
    i0 = np.floor(pos).astype(int)
    i1 = np.minimum(i0 + 1, n - 1)
    near = np.round(pos).astype(int)
    w = pos - i0
    semis2 = np.where(voiced[i0] & voiced[i1], (1 - w) * new_semis[i0] + w * new_semis[i1],
                      np.where(voiced[near], new_semis[near], 0.0))
    f02 = signal.medfilt(np.where(semis2 > 0, 2 ** (semis2 / 12.0), 0.0), 3)
    eff, gdb = warp(pos, effort), warp(pos, gain_db)
    on = f02 > 0
    ap2[on] = ap2[on] ** 1.7  # less breath noise: a denser source
    freqs = np.linspace(0, fs / 2, sp2.shape[1])
    env = np.empty_like(sp2)
    for j in range(len(sp2)):
        e = eff[j]
        row = np.interp(freqs / (FORMANT * (1.0 + 0.04 * e)), freqs, sp2[j])  # a strained voice opens a little
        db = e * (7.0 * np.clip((freqs - 500) / 2500, 0, 1) + 2.0) + gdb[j]   # effort: a flatter, louder spectrum
        env[j] = row * 10 ** (db / 10.0)
    if mood != "hype":
        env *= 10 ** ((-4.0 * np.clip((freqs - 1500) / 4000, 0, 1)) / 10.0)  # darker
    voice = pw.synthesize(f02, env, ap2, fs, FP)
    # several throats in one voice: two quieter doubles, slightly detuned and late; and chest weight an octave below
    out = np.zeros(len(voice) + int(fs * .03))
    out[:len(voice)] += voice
    for cents, ms, mix in ((+9, 14, .45), (-9, 23, .35)):
        double = pw.synthesize(np.where(on, f02 * 2 ** (cents / 1200), 0.0), env, ap2, fs, FP)
        pad = int(fs * ms / 1000)
        m = min(len(double), len(out) - pad)
        out[pad:pad + m] += mix * double[:m]
    sub = pw.synthesize(np.where(on, f02 / 2, 0.0), env, ap2, fs, FP)
    sub = signal.sosfilt(signal.butter(4, 200, "lowpass", fs=fs, output="sos"), sub)
    m = min(len(sub), len(out))
    out[:m] += 0.35 * sub[:m]
    return out


# ---------------------------------------------------------------- the sound around it

def biquad(kind, f0, q=0.707, gain_db=0.0):
    """RBJ cookbook biquad as second-order sections."""
    a = 10 ** (gain_db / 40.0)
    w0 = 2 * np.pi * f0 / RATE
    alpha = np.sin(w0) / (2 * q)
    c = np.cos(w0)
    if kind == "peak":
        b = [1 + alpha * a, -2 * c, 1 - alpha * a]
        den = [1 + alpha / a, -2 * c, 1 - alpha / a]
    elif kind == "lowshelf":
        s = 2 * np.sqrt(a) * alpha
        b = [a * ((a + 1) - (a - 1) * c + s), 2 * a * ((a - 1) - (a + 1) * c), a * ((a + 1) - (a - 1) * c - s)]
        den = [(a + 1) + (a - 1) * c + s, -2 * ((a - 1) + (a + 1) * c), (a + 1) + (a - 1) * c - s]
    elif kind == "highshelf":
        s = 2 * np.sqrt(a) * alpha
        b = [a * ((a + 1) + (a - 1) * c + s), -2 * a * ((a - 1) + (a + 1) * c), a * ((a + 1) + (a - 1) * c - s)]
        den = [(a + 1) - (a - 1) * c + s, 2 * ((a - 1) - (a + 1) * c), (a + 1) - (a - 1) * c - s]
    else:
        raise ValueError(kind)
    b = np.array(b) / den[0]
    den = np.array(den) / den[0]
    return np.concatenate([b, den])[None, :]


def tone(x):
    sos = np.vstack([
        signal.butter(2, 45, "highpass", fs=RATE, output="sos"),
        biquad("lowshelf", 160, gain_db=6.0),
        biquad("peak", 85, q=1.0, gain_db=3.5),      # chest
        biquad("peak", 380, q=1.1, gain_db=-3.0),    # less boxiness
        biquad("peak", 1300, q=0.8, gain_db=2.5),    # body of the vowels
        biquad("peak", 2600, q=0.9, gain_db=5.0),    # presence: cuts through gunfire
        biquad("highshelf", 8000, gain_db=-3.0),
        signal.butter(4, 11000, "lowpass", fs=RATE, output="sos"),
    ])
    return signal.sosfilt(sos, x)


def saturate(x, amount):
    """Tube-like: odd and some even harmonics."""
    x = x / (np.max(np.abs(x)) + 1e-9)
    y = np.tanh(amount * (x + 0.18 * x * x)) / np.tanh(amount)
    return y - np.mean(y)


def exciter(x, mix):
    band = signal.butter(2, 1800, "highpass", fs=RATE, output="sos")
    hi = signal.sosfilt(band, x)
    hi = signal.sosfilt(band, np.tanh(4.0 * hi / (np.max(np.abs(hi)) + 1e-9)))
    return x + mix * hi * np.max(np.abs(x))


def metal(x, mix=0.16):
    """A short resonant comb in parallel: a faint metallic throat, still a human voice."""
    d = int(RATE * 0.0021)
    y = np.copy(x)
    for i in range(d, len(y)):
        y[i] = x[i] + 0.5 * y[i - d]
    y = signal.sosfilt(signal.butter(2, [300, 4000], "bandpass", fs=RATE, output="sos"), y)
    y *= np.max(np.abs(x)) / (np.max(np.abs(y)) + 1e-9)
    return x + mix * y


def compress(x, threshold_db=-20.0, ratio=4.0, attack=0.004, release=0.09):
    env = np.zeros_like(x)
    a_att = np.exp(-1.0 / (attack * RATE))
    a_rel = np.exp(-1.0 / (release * RATE))
    level = 0.0
    sq = x * x
    for i in range(len(x)):
        coef = a_att if sq[i] > level else a_rel
        level = coef * level + (1 - coef) * sq[i]
        env[i] = level
    db = 10 * np.log10(env + 1e-12)
    over = np.maximum(0.0, db - threshold_db)
    gain = 10 ** (-(over - over / ratio) / 20.0)
    return x * gain


def hall_ir(seconds=1.5, rt60=1.35, seed=146):
    rng = np.random.default_rng(seed)
    n = int(seconds * RATE)
    t = np.arange(n) / RATE
    tail = rng.standard_normal(n) * np.exp(-6.91 * t / rt60)
    tail = signal.sosfilt(signal.butter(2, [180, 5200], "bandpass", fs=RATE, output="sos"), tail)
    tail[: int(0.028 * RATE)] = 0.0  # pre-delay
    tail /= np.max(np.abs(tail)) + 1e-9
    ir = 0.35 * tail
    # early reflections off the arena walls, and the long slap of the far stand
    for ms, g in ((11, 0.42), (19, 0.33), (31, 0.27), (47, 0.22), (63, 0.17), (190, 0.16), (330, 0.07)):
        ir[int(ms * RATE / 1000)] += g
    ir[0] = 0.0
    return ir


def space(x, wet=0.2):
    w = signal.fftconvolve(x, hall_ir())
    w *= np.max(np.abs(x)) / (np.max(np.abs(w)) + 1e-9)
    y = np.zeros(len(w))
    y[: len(x)] += x
    return y + wet * w


def finish(x, peak_db=-1.0):
    # keep the start crisp, let the hall ring out, then cut the silence
    thresh = 10 ** (-60 / 20.0) * np.max(np.abs(x))
    loud = np.nonzero(np.abs(x) > thresh)[0]
    if len(loud):
        start = max(0, loud[0] - int(0.004 * RATE))
        x = x[start: loud[-1] + 1]
    fade = min(len(x), int(0.08 * RATE))
    x[-fade:] *= np.linspace(1.0, 0.0, fade) ** 2
    x[: int(0.003 * RATE)] *= np.linspace(0.0, 1.0, int(0.003 * RATE))
    x *= 10 ** (peak_db / 20.0) / (np.max(np.abs(x)) + 1e-9)
    return np.clip(x, -1.0, 1.0)


def limit(x, depth_db, attack=0.0015, release=0.05):
    """A look-ahead peak limiter: the loudest peaks come down by up to depth_db, so the voice sits denser."""
    x = x / (np.max(np.abs(x)) + 1e-9)
    ceiling = 10 ** (-depth_db / 20.0)
    a = np.abs(x)
    look = int(attack * RATE)
    ahead = np.concatenate([a[look:], np.zeros(look)])
    rel = np.exp(-1.0 / (release * RATE))
    env = np.zeros_like(a)
    lvl = 0.0
    for i in range(len(a)):
        target = max(ahead[i], a[i])
        lvl = target if target > lvl else rel * lvl + (1 - rel) * target
        env[i] = lvl
    gain = np.minimum(1.0, ceiling / (env + 1e-9))
    gain = signal.sosfiltfilt(signal.butter(1, 400, "lowpass", fs=RATE, output="sos"), gain)
    return x * gain


def process(raw, rate, intensity, mood):
    level = intensity / 3.0
    y = deliver(raw, rate, intensity, mood)
    x = signal.resample_poly(y, RATE, rate)
    x = tone(x)
    x = saturate(x, 3.2 + 1.8 * level)
    x = exciter(x, 0.2 + 0.1 * level)
    x = metal(x, mix=0.12 + 0.05 * level)
    # parallel compression: a crushed copy under the voice fills it in
    crushed = compress(x, threshold_db=-34.0, ratio=10.0, attack=0.002, release=0.06)
    x = x + 0.55 * crushed * np.max(np.abs(x)) / (np.max(np.abs(crushed)) + 1e-9)
    x = compress(x, threshold_db=-22.0 - 3.0 * level, ratio=5.0 + 2.0 * level)
    x = limit(x, 7.0)
    x = space(x, wet=0.18 + 0.08 * level)
    return finish(x)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--model", required=True, help="kokoro-v1.0.onnx")
    p.add_argument("--voices", required=True, help="voices-v1.0.bin")
    p.add_argument("--only", default="", help="comma-separated line ids")
    p.add_argument("--out", default=str(OUT))
    p.add_argument("--preview", default="", help="also write every line in a row to this .wav")
    a = p.parse_args()
    from kokoro_onnx import Kokoro
    kokoro = Kokoro(a.model, a.voices)
    ids = [i for i in a.only.split(",") if i] or list(LINES)
    unknown = [i for i in ids if i not in LINES]
    if unknown:
        sys.exit(f"unknown line ids: {', '.join(unknown)}")
    out = Path(a.out)
    out.mkdir(parents=True, exist_ok=True)
    reel = []
    for i in ids:
        text, speed, intensity, mood = LINES[i]
        raw, rate = synth(kokoro, text, speed)
        y = process(raw, rate, intensity, mood)
        sf.write(out / f"{i}.wav", y, RATE, subtype="PCM_16")
        print(f"{i:14s} {len(y) / RATE:5.2f} s  {text}")
        reel += [y, np.zeros(int(0.45 * RATE))]
    if a.preview:
        sf.write(a.preview, np.concatenate(reel), RATE, subtype="PCM_16")


if __name__ == "__main__":
    main()
