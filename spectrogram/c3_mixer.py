"""Build a single offline page with the first second of each v4 piano stroke."""
import base64
import json
from pathlib import Path
import subprocess
import tempfile
import numpy as np
from scope import RATE, read_audio

folder = Path('test_samples')
bench = Path('build/Release/stroke_performance_bench.exe')
source = folder/'yamaca-c3-studio-grand.txt'
rows = [r for r in source.read_text().splitlines() if r.strip() and not r.startswith('#')
        and float(r.split()[0]) < 1]
notes = []
tracks = []
with tempfile.TemporaryDirectory() as temp:
    for i, row in enumerate(rows):
        start, end, hz, strength = map(float, row.split())
        midi = round(69 + 12*np.log2(hz/440))
        key = 'C C# D D# E F F# G G# A A# B'.split()[midi%12]+str(midi//12-1)
        notes.append(dict(key=key, ms=round(1000*start), hz=hz, strength=strength))
        path = Path(temp)/str(i)
        score = path.with_suffix('.txt')
        score.write_text(row+'\n')
        subprocess.run([bench, '--score', score, 'Studio Grand', path, '1'], check=True)
        clip = read_audio(path.with_suffix('.wav'), 0, 1)
        tracks.append(np.pad(clip, ((0,RATE-len(clip)),(0,0))))

original = read_audio(folder/'yamaca-c3-studio-grand-v4.wav', 0, 1)
reference = read_audio(folder/'yamaca-c3-reference-10s.wav', 0, 1)
# Independent quantization can contribute up to one PCM unit per track.
error = np.max(abs(sum(tracks)-original))*32768
if error > len(rows):
    raise ValueError(f'Check the score or engine version. Peak difference is {error} PCM units.')
if np.max(sum(abs(x) for x in tracks))*10**((6-8)/20) >= 1:
    raise ValueError('Not enough mixer headroom')
print('Reconstruction error in PCM units:', error)
audio = [base64.b64encode(np.rint(x*32768).astype('<i2').tobytes()).decode('ascii')
         for x in [reference, *tracks]]
html = Path(__file__).with_name('mixer.html').read_text(encoding='utf8')
html = html.replace('/*NOTES*/', json.dumps(notes)).replace('/*AUDIO*/', json.dumps(audio))
(folder/'c3-mixer.html').write_text(html, encoding='utf8')
