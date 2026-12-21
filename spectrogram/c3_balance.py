"""A local listening experiment. No project, score or preset is modified."""
import base64
import io
import json
from pathlib import Path
import wave
import numpy as np
from scope import RATE, read_audio, db

folder = Path('test_samples')
ref, synth = [read_audio(folder / f'yamaca-c3-{name}.wav', 0, 10)
              for name in ('reference-10s', 'studio-grand-v4')]
assert ref.shape == synth.shape == (480000, 2)
t = np.arange(len(synth)) / RATE
n = 8192
centers = np.arange(n//2, len(synth)-n//2, 480)
freq = np.fft.rfftfreq(2*n, 1/RATE)
bands = [465, 490, 522, 586]


def measure(audio):
    frames = np.lib.stride_tricks.sliding_window_view(audio, n, axis=0)
    win = np.hanning(n)
    levels = np.empty((len(centers), len(bands)))
    for i in range(0, len(centers), 48):
        sl = slice(i, i+48)
        ft = np.fft.rfft(frames[centers[sl]-n//2]*win, 2*n)
        p = (abs(ft)**2).mean(axis=1)/(n*(win@win))
        for j, hz in enumerate(bands):
            levels[sl, j] = p[:, abs(freq-hz)<=12].sum(axis=1)
    return levels


def adjust(hz, points):
    # Smooth, zero-phase extraction of the original stereo component.
    # The reference recording never enters this signal path.
    signal = np.pad(synth, ((RATE, RATE), (0, 0)))
    distance = abs(np.fft.rfftfreq(len(signal), 1/RATE)-hz)
    mask = .5+.5*np.cos(np.pi*np.clip((distance-10)/10, 0, 1))
    part = np.fft.irfft(np.fft.rfft(signal, axis=0)*mask[:, None], axis=0)[RATE:-RATE]
    gain = np.interp(t, *zip(*points))
    return part*(10**(gain[:, None]/20)-1)


def encode(audio):
    if np.max(abs(audio)) >= 1:
        raise ValueError('Listening example would clip')
    data = io.BytesIO()
    with wave.open(data, 'wb') as stream:
        stream.setparams((2, 2, RATE, 0, 'NONE', ''))
        stream.writeframes(np.rint(audio*32768).astype('<i2').tobytes())
    return base64.b64encode(data.getvalue()).decode('ascii')


lower = adjust(522, [(0,-10),(2,-10),(2.1,0),(5.4,0),(5.5,-6),(6.6,-6),(6.7,0)])
upper = adjust(586, [(0,7),(2,7),(2.1,0),(5.4,0),(5.5,6),(5.8,6),
                     (5.94,-5),(6.23,-5),(6.34,-7),(6.6,-7),(6.7,0)])
examples = [ref, synth, synth+lower, synth+upper, synth+lower+upper]
if __name__ == '__main__':
    levels = np.stack([measure(x) for x in examples])
    print('Mean band power (dBFS), columns', bands)
    for a,b in [(0,2),(5.5,6.6),(5.5,5.85),(5.85,6.25),(6.25,6.6)]:
        inside = (centers-n//2>=round(a*RATE)) & (centers+n//2<=round(b*RATE))
        print(a,b, np.round(db(levels[:,inside].mean(axis=1)),1))
    template = Path(__file__).with_name('balance.html').read_text(encoding='utf8')
    page = template.replace('/*LEVELS*/',json.dumps(db(levels).round(2).tolist()))
    page = page.replace('/*WAVS*/',json.dumps([encode(x) for x in examples]))
    (folder/'c3-balance.html').write_text(page, encoding='utf8')
