#!/usr/bin/env python3
"""Build the recorded ballistic gun bank. Requires numpy; no audio editor/plugins.

Run python Tools/build_ballistic_audio.py. Sources and CC0 credits are in
Tools/AudioSources/Ballistic. Each file contains ONE shot, including rotary guns.
"""
from pathlib import Path
import wave
import numpy as np

SR=44100
ROOT=Path(__file__).resolve().parent
SOURCES=ROOT/'AudioSources'/'Ballistic'
OUT=ROOT.parent/'Content'/'Audio'
FAMILIES=('mg','minigun','hmg','cannon','shotgun','needler')

def read(name):
    with wave.open(str(SOURCES/(name+'.wav')),'rb') as w:
        assert (w.getnchannels(),w.getsampwidth(),w.getframerate())==(1,2,SR)
        return np.frombuffer(w.readframes(w.getnframes()),'<i2').astype(float)/32768.

def band(x,lo,hi):
    n=1<<int(np.ceil(np.log2(max(2,len(x)*2))))
    f=np.maximum(np.fft.rfftfreq(n,1/SR),1)
    gain=1/np.sqrt(1+(lo/f)**4)/np.sqrt(1+(f/hi)**8)
    return np.fft.irfft(np.fft.rfft(x,n)*gain,n)[:len(x)]

def fit(x,n,pitch=1.):
    return np.interp(np.arange(n)*pitch,np.arange(len(x)),x,left=0,right=0)

def make(family,mk,take):
    # Genuine alternate discharges keep each weapon recognizable without the
    # machine-gun repetition of one noise sample or wild per-shot pitch shifts.
    rng=np.random.default_rng(90500+FAMILIES.index(family)*1000+mk*10+take)
    profiles={
        'mg':('rifle',4,1.03,.205,105,14000,.040,.78),
        'minigun':('rotary',4,1.00,.115,130,14500,.023,.68),
        'hmg':('rifle',4,.86,.280,68,12500,.060,.82),
        'cannon':('cannon',2,.78,.440,42,10500,.100,.86),
        'shotgun':('shotgun_a' if take<2 else 'shotgun_b',2,.95,.335,70,12000,.072,.84),
        'needler':('precision',2,1.08,.160,220,15500,.026,.74),
    }
    src,count,pitch,length,lo,hi,decay,peak=profiles[family]
    n=round(length*SR)
    t=np.arange(n)/SR
    p=pitch*(1-.022*mk)*(1+rng.uniform(-.006,.006))
    raw=fit(read(f'{src}_{take%count+1:02}'),n,p)
    direct=band(raw,lo,hi)
    # Remove the field reflections from the repeating shot. No slap delay,
    # convolution reverb, musical oscillator or ringing casing layer is added.
    gate=np.exp(-np.maximum(0,t-.012)/(decay*(1+.035*mk)))
    out=direct*gate
    # Parallel low-mid compression makes the recorded chamber pressure audible
    # behind the sub-millisecond crack on ordinary speakers. Keep the transient
    # branch intact instead of turning the entire report into a clipped buzz.
    window=np.ones(round(.003*SR))/round(.003*SR)
    envelope=np.sqrt(np.convolve(direct*direct,window,mode='same')+1.e-8)
    density=band(direct/(.035+envelope),max(55,lo),1900)
    out+=density*gate*(.20+.012*mk)
    if family in ('hmg','cannon'):
        pressure=fit(read(f'heavy_{take%4+1:02}'),n,.78-.018*mk)
        out+=band(pressure,45,650)*np.exp(-t/(.060+.006*mk))*(.45+.045*mk)
    else:
        out+=band(raw,80,900)*np.exp(-t/(.035+.003*mk))*(.16+.035*mk)
    # A compact real recorded pressure slap supplies the mechanical mass; do
    # not duplicate a complete gunshot at a delay that sounds like extra fire.
    if mk:
        out+=band(raw,250,1700)*np.exp(-t/.016)*(.025*mk)
    out=band(out,35,18000)
    out-=np.mean(out)
    out=np.tanh(out*1.12)
    out*=min(.91,peak+.006*mk)/max(float(abs(out).max()),1.e-9)
    out[:9]*=np.linspace(0,1,9)
    fade=min(round(.018*SR),n//5)
    out[-fade:]*=np.linspace(1,0,fade)
    return out

def build_bank(out=OUT):
    out=Path(out);out.mkdir(parents=True,exist_ok=True)
    total=0
    for family in FAMILIES:
        for mk in range(6):
            for take in range(4):
                x=make(family,mk,take)
                with wave.open(str(out/f'fire_{family}_mk{mk+1}_v{take+1}.wav'),'wb') as w:
                    w.setparams((1,2,SR,0,'NONE','not compressed'))
                    w.writeframes(np.round(x*32767).astype('<i2').tobytes())
                total+=1
    return total

if __name__=='__main__':
    print(f'{build_bank()} recorded gun reports written to {OUT}')
