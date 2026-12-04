"""Make the announcer's voice lines (Content/Audio/Announcer/*.wav, issue #146).

The lines are our own short calls, read by an open text-to-speech model and then
processed into an arena voice: lower and bigger, a little metal in the throat, a
compressed and driven tone, and the room of a large hall. Nothing here comes from
another game's announcer.

Voice: Kokoro-82M (Apache-2.0, https://huggingface.co/hexgrad/Kokoro-82M) through the
kokoro-onnx package (MIT). The two English male styles am_fenrir and am_michael are
blended into one voice of our own, so the result is no single stock voice.

Setup, once:

    python -m venv .venv && .venv/bin/pip install kokoro-onnx soundfile numpy scipy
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

import numpy as np
import soundfile as sf
from scipy import signal

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "Content" / "Audio" / "Announcer"
RATE = 44100

# id -> (text, delivery speed). The id is the file name and the key the game uses
# (FRobotHitCallouts::VoiceLine). Keep the calls short: the fight goes on under them.
LINES = {
    "engage": ("Engage!", 1.0),
    "kill": ("Scrapped!", 1.0),
    "multi2": ("Double scrap!", 1.04),
    "multi3": ("Triple scrap!", 1.04),
    "multi4": ("Scrap storm!", 1.0),
    "first": ("First strike!", 1.02),
    "streak3": ("Heavy metal!", 1.0),
    "streak5": ("War machine!", 1.0),
    "streak7": ("Doomsday!", 0.96),
    "streak_end": ("Streak broken!", 1.04),
    "payback": ("Payback!", 1.0),
    "last_standing": ("Last one standing!", 1.06),
    "held_line": ("Held the line!", 1.02),
    "point_taken": ("Point secured!", 1.04),
    "point_lost": ("Point lost!", 1.02),
    "burst2": ("Shredding!", 1.0),
    "burst3": ("Meltdown!", 0.98),
    "arm_off": ("Arm off!", 1.0),
    "leg_off": ("Leg down!", 1.0),
    "gun_off": ("Gun down!", 1.0),
    "disarmed": ("Disarmed!", 1.0),
    "cockpit": ("Cockpit breach!", 1.04),
    "victory": ("Victory!", 0.96),
    "defeat": ("Defeat!", 0.96),
}

BLEND = {"am_fenrir": 0.55, "am_michael": 0.45}
PITCH_SEMITONES = -2.5   # lower by resampling: deeper and bigger, a touch slower
BASE_SPEED = 1.1         # the model reads a little fast; the pitch drop slows it again


def synth(kokoro, text, speed):
    style = sum(kokoro.get_voice_style(name) * weight for name, weight in BLEND.items())
    audio, rate = kokoro.create(text, voice=style.astype(np.float32), speed=BASE_SPEED * speed, lang="en-us")
    return np.asarray(audio, dtype=np.float64), rate


def pitch_down(x, rate):
    """Resample so the line plays lower and slower at RATE: formants move down with the pitch (a bigger voice)."""
    factor = 2.0 ** (-PITCH_SEMITONES / 12.0)  # > 1: more samples
    target = int(round(len(x) * factor * RATE / rate))
    return signal.resample_poly(x, target, len(x)) if target > 0 else x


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
        signal.butter(2, 75, "highpass", fs=RATE, output="sos"),
        biquad("lowshelf", 160, gain_db=3.0),
        biquad("peak", 420, q=1.2, gain_db=-2.0),   # less boxiness
        biquad("peak", 2900, q=0.9, gain_db=4.0),   # presence: cuts through gunfire
        biquad("highshelf", 9000, gain_db=-2.5),
        signal.butter(4, 11500, "lowpass", fs=RATE, output="sos"),
    ])
    return signal.sosfilt(sos, x)


def metal(x, mix=0.16):
    """A short resonant comb in parallel: a faint metallic throat, still a human voice."""
    d = int(RATE * 0.0021)
    y = np.copy(x)
    for i in range(d, len(y)):
        y[i] = x[i] + 0.5 * y[i - d]
    y = signal.sosfilt(signal.butter(2, [300, 4000], "bandpass", fs=RATE, output="sos"), y)
    y *= np.max(np.abs(x)) / (np.max(np.abs(y)) + 1e-9)
    return x + mix * y


def drive(x, amount=2.0):
    x = x / (np.max(np.abs(x)) + 1e-9)
    return np.tanh(amount * x) / np.tanh(amount)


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


def process(raw, rate):
    x = pitch_down(raw, rate)
    x = tone(x)
    x = metal(x)
    x = drive(x)
    x = compress(x)
    x = space(x)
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
        text, speed = LINES[i]
        raw, rate = synth(kokoro, text, speed)
        y = process(raw, rate)
        sf.write(out / f"{i}.wav", y, RATE, subtype="PCM_16")
        print(f"{i:14s} {len(y) / RATE:5.2f} s  {text}")
        reel += [y, np.zeros(int(0.45 * RATE))]
    if a.preview:
        sf.write(a.preview, np.concatenate(reel), RATE, subtype="PCM_16")


if __name__ == "__main__":
    main()
