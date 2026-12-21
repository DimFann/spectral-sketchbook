"""Compare midrange texture, movement and levels for aligned ten-second previews."""
import sys
import numpy as np
from scope import RATE, read_audio, db

base = 'test_samples/yamaca-c3-'
paths = [base+'reference-10s.wav', base+'studio-grand-v2.wav', *sys.argv[1:]]
size = 8192
freq = np.fft.rfftfreq(2*size, 1/RATE)
window = np.hanning(size)
ref = None
for path in paths:
    audio = read_audio(path, 0, 10)
    frames = np.lib.stride_tricks.sliding_window_view(audio, size, axis=0)[::960]
    fft = np.fft.rfft(frames*window, 2*size)
    power = np.mean(abs(fft)**2, axis=1)*2/(2*size*(window@window))
    if ref is None:
        ref = power
    print(path, 'RMS, peak', round(float(db(np.mean(audio**2))),2),round(float(db(np.max(audio**2))),2))
    for a,b in [(90,720), (720,2000), (250,500), (500,1000), (2000,4000), (4000,8000)]:
        mask = (freq>=a)&(freq<b)
        p = power[:,mask]
        # Measure change in spectral shape over 100 ms, independent of volume.
        norm = np.sqrt(p/p.sum(axis=1,keepdims=True).clip(1e-16))
        movement = np.median(np.linalg.norm(norm[5:]-norm[:-5],axis=1))
        contrast = np.median(db(np.median(p,axis=1))-db(p.mean(axis=1)))
        error = np.mean(abs(db(p.sum(axis=1))-db(ref[:,mask].sum(axis=1))))
        print(f'{a:4}-{b:4} level {db(p.sum(axis=1).mean()):6.2f}   texture {contrast:6.2f}   movement {movement:.3f}   level MAE {error:.2f}')
