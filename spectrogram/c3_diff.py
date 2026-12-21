"""Compare identical time/frequency regions using the C3 stroke list."""
from pathlib import Path
import sys
import numpy as np
from scope import RATE, read_audio, db

base = 'test_samples/yamaca-c3-'
notes = np.loadtxt(base+'studio-grand.txt')
n = 8192
times = np.arange(n//2, 10*RATE-n//2, 480)
freq = np.fft.rfftfreq(2*n, 1/RATE)
band = (freq>=90) & (freq<=1090)
hz = freq[band]
seconds = times/RATE
gap = np.full((len(seconds), len(hz)), np.inf)
crossing = np.zeros_like(gap, dtype=bool)
hit = np.zeros(len(seconds), bool)
for start, end, key, strength in notes:
    active = (seconds>=start) & (seconds<end+.25)
    onset = (seconds>=start) & (seconds<start+.09)
    hit |= onset
    # Each onset crosses the partials of earlier, still-held notes.
    for a, b, pitch, _ in notes:
        if a+.09 <= start < b:
            crossing[onset & (seconds<b)] |= abs(hz-pitch*np.maximum(1,np.rint(hz/pitch)))<=6
    distance = abs(hz - key*np.maximum(1, np.rint(hz/key)))
    gap[active] = np.minimum(gap[active], distance)
# These fixed regions don't depend on any render's brightness.
core = gap<=6
between = gap>14
inside = (gap>6) & (gap<=14)
masks = dict(all=np.ones_like(core), core=core, shoulders=inside, between=between, crossings=crossing,
             attack_core=core & hit[:,None], attack_between=between & hit[:,None],
             sustain_between=between & ~hit[:,None])
for lo, hi in [(90,250),(250,500),(500,800),(800,1090)]:
    masks[str(lo)] = between & (hz>=lo) & (hz<hi)
for lo,hi in [(0,1.8),(1.8,3.8),(3.8,5.5),(5.5,8.5),(8.5,10)]:
    masks[f'{lo}-{hi}s'] = between & ((seconds>=lo)&(seconds<hi))[:,None]


def image(path):
    audio = read_audio(path, 0, 10)
    if audio.shape[0] != RATE*10:
        raise ValueError('Expected a full ten seconds')
    frames = np.lib.stride_tricks.sliding_window_view(audio, n, axis=0)
    window = np.hanning(n)
    result = np.empty_like(gap)
    for pos in range(0, len(times), 64):
        sl = slice(pos,pos+64)
        fft = np.fft.rfft(frames[times[sl]-n//2]*window, 2*n)
        result[sl] = db(
            ((abs(fft[:, :, band])*2/window.sum())**2).mean(axis=1))
    return np.maximum(-100, result)


ref = image(base+'reference-10s.wav')
print('region              pixels     bias    MAE    p50    p90    p99    ref>6    test>6')
for path in [base+'studio-grand-v3.wav', *sys.argv[1:]]:
    print(Path(path).name)
    measured = image(path)
    for key, mask in masks.items():
        error = ref[mask]-measured[mask]
        q = np.percentile(ref[mask],[50,90,99])-np.percentile(measured[mask],[50,90,99])
        print(f'{key:<18} {len(error):7} {error.mean():7.2f} {abs(error).mean():6.2f}',
              ' '.join(f'{x:6.2f}' for x in q), f'{100*(error>6).mean():7.1f} {100*(error< -6).mean():7.1f}')
