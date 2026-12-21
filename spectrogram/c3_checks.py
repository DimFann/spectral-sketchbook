"""Additional local checks on the Yamaha passage. Run from the repository root."""
from scope import RATE, read_audio, db
import numpy as np
import sys

base = 'test_samples/yamaca-c3'
reference = read_audio(base+'-reference-10s.wav', 0, 10)
studio = read_audio(base+'-studio-grand.wav', 0, 10)
assert reference.shape == studio.shape == (480000, 2)
assert np.array_equal(reference, read_audio(base+'.wav', 0, 10))
additional = [read_audio(path, 0, 10) for path in sys.argv[1:]]
clips = np.stack([reference, studio, *additional])
rms = np.sqrt(np.mean(clips.reshape(len(clips), 100, -1)**2, axis=2))
print('100 ms RMS correlation', np.corrcoef(rms)[0, 1:])


def spectrum(start, end):
    segment = clips[:, round(start*RATE):round(end*RATE)]
    w = np.hanning(segment.shape[1])
    size = max(RATE, len(w))
    power = abs(np.fft.rfft(segment*w[None, :, None], size, axis=1))**2
    return np.fft.rfftfreq(size, 1/RATE), power.mean(axis=2)*2/(size*(w@w))


def band(f, power, lo, hi):
    return db(power[:, (f >= lo) & (f < hi)].sum(axis=1))


np.set_printoptions(precision=2)
print('Reference, Studio Grand, then', sys.argv[1:], 'in dBFS')
print('RMS', db(np.mean(clips**2, axis=(1,2))), 'peak', db(np.max(clips**2, axis=(1,2))))
for t, pitch in [(1.977, 1760), (3.959, 1866)]:
    for offset in [.05, .15, .25, .35]:
        f, p = spectrum(t+offset-.05, t+offset+.05)
        print(round(t+offset, 3), pitch, 'core', band(f, p, pitch-25, pitch+25),
              'second partial region', band(f, p, pitch*2-40, pitch*2+80))
for a,b in [(0, 1.8), (2.1, 3.7), (4.1, 4.7), (5.5, 8.5), (8.9, 9.6)]:
    f,p = spectrum(a,b)
    print(a,b,'90-500',band(f,p,90,500),'2-4k',band(f,p,2000,4000),
          '4-8k',band(f,p,4000,8000))
for a,b in [(2.1,2.5),(4.06,4.34),(6.1,6.5)]:
    f,p = spectrum(a,b)
    for row in p:
        peaks = np.flatnonzero((row[1:-1]>row[:-2]) & (row[1:-1]>row[2:]))+1
        peaks = peaks[(f[peaks]>80)&(f[peaks]<2000)]
        print(a, 'dominant Hz', f[peaks[row[peaks].argsort()[-10:][::-1]]])

for t, pitch in [(1.977, 1760), (3.959, 1866)]:
    for offset in [.05, .15, .25, .35]:
        f, p = spectrum(t+offset-.05, t+offset+.05)
        distance = abs(f-pitch)
        flank = db(p[:, (distance >= 30) & (distance < 75)].sum(axis=1))
        print(round(t+offset, 3), 'flanks', flank, 'relative', flank-band(f,p,pitch-25,pitch+25))
f, p = spectrum(3.67, 3.9)
print('Before next strike', band(f,p,1735,1785))
