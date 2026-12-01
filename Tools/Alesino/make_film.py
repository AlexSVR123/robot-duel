"""Joins the frames and the sound of a capture (rd.AlesinoFilm) into one AVI: Motion JPEG video with PCM sound,
written here directly (there is no ffmpeg on the build machine). Tools/Alesino/film_to_mp4.ps1 then lets Windows
transcode it to H.264 / AAC MP4. Also writes a small silent GIF preview.

  python -I Tools/Alesino/make_film.py <frames dir> <sound.wav or -> <out.avi> [fps=30] [width=1280] [quality=86]
"""
import io, os, struct, sys, wave
import numpy as np
from PIL import Image


def chunk(fourcc, data):
    return fourcc + struct.pack('<I', len(data)) + data + (b'\0' if len(data) & 1 else b'')


def lst(kind, data):
    return b'LIST' + struct.pack('<I', len(data) + 4) + kind + data


def load_sound(path, frames, fps):
    """16-bit stereo PCM at the file's rate, padded or cut to the film's length"""
    if not path or path == '-' or not os.path.exists(path):
        return 44100, np.zeros((int(frames / fps * 44100), 2), dtype='<i2')
    w = wave.open(path, 'rb')
    ch, rate, width, n = w.getnchannels(), w.getframerate(), w.getsampwidth(), w.getnframes()
    raw = w.readframes(n)
    if width == 2: x = np.frombuffer(raw, dtype='<i2').astype(np.float32) / 32768.0
    elif width == 3:
        b = np.frombuffer(raw, dtype=np.uint8).reshape(-1, 3)
        x = ((b[:, 0].astype(np.int32) | (b[:, 1].astype(np.int32) << 8) | (b[:, 2].astype(np.int8).astype(np.int32) << 16)) / 8388608.0).astype(np.float32)
    elif width == 4: x = np.frombuffer(raw, dtype='<i4').astype(np.float32) / 2147483648.0
    else: x = (np.frombuffer(raw, dtype=np.uint8).astype(np.float32) - 128.0) / 128.0
    x = x.reshape(-1, ch)
    if ch == 1: x = np.repeat(x, 2, axis=1)
    elif ch > 2:
        # front left / right, with the centre and the surrounds folded in
        l = x[:, 0] + (0.707 * x[:, 2] if ch > 2 else 0) + (0.5 * x[:, 4] if ch > 4 else 0)
        r = x[:, 1] + (0.707 * x[:, 2] if ch > 2 else 0) + (0.5 * x[:, 5] if ch > 5 else 0)
        x = np.stack([l, r], axis=1)
    want = int(frames / fps * rate)
    if len(x) < want: x = np.concatenate([x, np.zeros((want - len(x), 2), dtype=np.float32)])
    x = x[:want]
    peak = float(np.abs(x).max()) if len(x) else 0.0
    if peak > 0.98: x = x * (0.98 / peak)
    return rate, (np.clip(x, -1, 1) * 32767.0).astype('<i2')


def main():
    if len(sys.argv) < 4: print(__doc__); return 1
    src, snd, out = sys.argv[1], sys.argv[2], sys.argv[3]
    fps = float(sys.argv[4]) if len(sys.argv) > 4 else 30.0
    width = int(sys.argv[5]) if len(sys.argv) > 5 else 1280
    quality = int(sys.argv[6]) if len(sys.argv) > 6 else 86
    files = sorted(f for f in os.listdir(src) if f.lower().endswith(('.png', '.jpg', '.bmp')))
    if not files: print('no frames in', src); return 1
    first = Image.open(os.path.join(src, files[0]))
    height = int(round(first.height * width / first.width / 2.0)) * 2
    rate, pcm = load_sound(snd, len(files), fps)
    per = len(pcm) / len(files)
    movi, index, pos, biggest = [], [], 4, 0
    gif = []
    for i, f in enumerate(files):
        im = Image.open(os.path.join(src, f)).convert('RGB')
        if im.size != (width, height): im = im.resize((width, height), Image.LANCZOS)
        if i % 3 == 0 and len(gif) < 160: gif.append(im.resize((480, int(480 * height / width)), Image.BILINEAR))
        b = io.BytesIO()
        im.save(b, 'JPEG', quality=quality, subsampling=1, optimize=False)
        data = b.getvalue()
        biggest = max(biggest, len(data))
        c = chunk(b'00dc', data); movi.append(c); index.append((b'00dc', 0x10, pos, len(data))); pos += len(c)
        a = pcm[int(round(i * per)):int(round((i + 1) * per))].tobytes()
        if a:
            c = chunk(b'01wb', a); movi.append(c); index.append((b'01wb', 0x10, pos, len(a))); pos += len(c)
    movi_data = b''.join(movi)
    usec = int(round(1e6 / fps))
    rate_num, rate_den = (int(round(fps * 1000)), 1000) if abs(fps - round(fps)) > 1e-6 else (int(round(fps)), 1)
    avih = struct.pack('<14I', usec, biggest * int(fps + 1) + rate * 4, 0, 0x110, len(files), 0, 2, biggest, width, height, 0, 0, 0, 0)
    vstrh = b'vids' + b'MJPG' + struct.pack('<IHHIIIIIIII4H', 0, 0, 0, 0, rate_den, rate_num, 0, len(files), biggest, 0xFFFFFFFF, 0, 0, 0, width, height)
    vstrf = struct.pack('<IiiHH4sIiiII', 40, width, height, 1, 24, b'MJPG', width * height * 3, 0, 0, 0, 0)
    astrh = b'auds' + b'\0\0\0\0' + struct.pack('<IHHIIIIIIII4H', 0, 0, 0, 0, 4, rate * 4, 0, len(pcm), rate * 4, 0xFFFFFFFF, 4, 0, 0, 0, 0)
    astrf = struct.pack('<HHIIHH', 1, 2, rate, rate * 4, 4, 16)
    hdrl = lst(b'hdrl', chunk(b'avih', avih) + lst(b'strl', chunk(b'strh', vstrh) + chunk(b'strf', vstrf)) + lst(b'strl', chunk(b'strh', astrh) + chunk(b'strf', astrf)))
    idx = chunk(b'idx1', b''.join(k + struct.pack('<III', fl, off, sz) for k, fl, off, sz in index))
    body = hdrl + lst(b'movi', movi_data) + idx
    with open(out, 'wb') as fh:
        fh.write(b'RIFF' + struct.pack('<I', len(body) + 4) + b'AVI ' + body)
    print('%s: %d frames %dx%d at %.2f fps, sound %d Hz, %.1f MB' % (out, len(files), width, height, fps, rate, os.path.getsize(out) / 1e6))
    if gif:
        g = os.path.splitext(out)[0] + '-preview.gif'
        gif[0].save(g, save_all=True, append_images=gif[1:], duration=int(3000 / fps), loop=0, optimize=True)
        print('%s: %d frames, %.1f MB' % (g, len(gif), os.path.getsize(g) / 1e6))
    return 0


if __name__ == '__main__':
    sys.exit(main())
