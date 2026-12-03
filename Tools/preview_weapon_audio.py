#!/usr/bin/env python3
"""Write small, peak-matched BEFORE/silence/AFTER audio examples outside Content.

Baseline DSP comes from the chosen Git revision and the same CC0 source takes.
These are offline listening examples, not evidence of in-game audio rendering.
"""
import argparse
import json
from pathlib import Path
import subprocess
import numpy as np
import build_ballistic_audio as bank


def train(make, family, mk, tier, rate, seconds):
    out = np.zeros(round((seconds + .5) * bank.SR))
    for index, at in enumerate(np.arange(0, seconds, 1 / rate)):
        x = make(family, mk, index % (2 if tier else 4), tier)
        x = x * (.7 / max(abs(x).max(), 1.e-9))
        start = round(at * bank.SR)
        out[start:start + len(x)] += x
    return out


def motor_preview():
    t = np.arange(bank.SR * 6) / bank.SR
    # Reaper's shared physical ramp is .65s up, 1.35s coast. Hold for a
    # moment, release and re-engage mid-coast to expose continuity/pitch.
    speed = np.zeros(len(t))
    value = 0.
    for i, now in enumerate(t):
        drive = .2 <= now < 2. or 2.6 <= now < 3.6
        value = np.clip(value + (1 / .65 if drive else -1 / 1.35) / bank.SR, 0, 1)
        speed[i] = value
    pitch = .31 + .92 * speed
    loop = bank.motor(True)
    phase = np.cumsum(pitch)
    x = np.interp(phase % len(loop), np.arange(len(loop)), loop, period=len(loop))
    # Gain is raised only for the isolated motor audition; runtime is .25.
    return x * speed ** .75 * .95


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--baseline-ref', default='HEAD')
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    source = subprocess.check_output(['git', 'show', args.baseline_ref + ':Tools/build_ballistic_audio.py'], cwd=bank.ROOT.parent).decode('utf-8')
    namespace = {'__file__': str(bank.ROOT / 'build_ballistic_audio.py'), '__name__': 'baseline_audio'}
    exec(compile(source, 'baseline_ballistic_audio', 'exec'), namespace)
    def baseline(family, mk, take, tier):
        return namespace['make'](family, mk, take)
    metadata = {'comparison_order': 'before, 0.75 seconds silence, after', 'baseline_ref': args.baseline_ref,
                'method': 'Every source report is peak-matched to .7 before cadence rendering; one common final gain per comparison prevents clipping.',
                'runtime_render': False, 'examples': {}}
    cases = [('01_basicMg', 'mg', 0, 0, 8., .85),
             ('02_reaper_MK6_tierIII', 'minigun', 5, 3, 34., 1.15),
             ('03_cannon_MK6_tierIII', 'cannon', 5, 3, 2., 1.1)]
    for label, family, mk, tier, rate, seconds in cases:
        before = train(baseline, family, mk, tier, rate, seconds)
        after = train(bank.make, family, mk, tier, rate, seconds)
        gain = min(1., .82 / max(abs(before).max(), abs(after).max()))
        both = np.concatenate((before, np.zeros(round(.75 * bank.SR)), after)) * gain
        bank.save(args.output / (label + '_before_after.wav'), both)
        metadata['examples'][label] = {'rate': rate, 'peak': float(max(abs(both))),
                                      'before_rms': float(np.sqrt(np.mean((before * gain) ** 2))),
                                      'after_rms': float(np.sqrt(np.mean((after * gain) ** 2)))}
    bank.save(args.output / '04_rotary_drive_ramp_coast.wav', motor_preview())
    tiers = []
    for mk, tier in ((0, 0), (5, 0), (5, 2), (5, 3)):
        shot = bank.make('cannon', mk, 0, tier)
        shot *= .72 / max(float(abs(shot).max()), 1.e-9)
        tiers.extend((shot, np.zeros(round(.45 * bank.SR))))
    bank.save(args.output / '05_cannon_MK1_MK6_tierII_tierIII_equal_peak.wav', np.concatenate(tiers))
    metadata['bank_validation'] = bank.validate()
    (args.output / 'audio-review.json').write_text(json.dumps(metadata, indent=2) + '\n', encoding='utf-8')
    print(json.dumps(metadata, indent=2))


if __name__ == '__main__':
    main()
