"""Offline, loudness-matched C3 listening test. No changes to the instrument."""
import json
import subprocess

import numpy as np
from scipy.ndimage import uniform_filter1d, gaussian_filter1d
from c3_balance import examples, synth, ref, RATE, encode, folder, Path, db

loops = [(0, 2), (5.5, 6.6), (0, 10)]
target = -20.


def loudness(clip):
    cmd = ['ffmpeg', '-nostdin', '-hide_banner', '-f', 'f32le', '-ar', str(RATE),
           '-ac', '2', '-i', '-', '-af', 'loudnorm=print_format=json', '-f', 'null', '-']
    run = subprocess.run(cmd, input=clip.astype('<f4').tobytes(), capture_output=True, check=True)
    log = run.stderr.decode(errors='replace')
    stats = json.JSONDecoder().raw_decode(log[log.rindex('{'):])[0]
    return float(stats['input_i']), float(stats['input_tp'])


def slope(x, left, right):
    v = np.clip((x-left)/(right-left), 0, 1)
    return v*v*(3-2*v)


def deltas(x):
    # Two independent, stereo-linked changes from the v4 preview alone.
    n, hop = 4096, 512
    window = np.hanning(n)
    hz = np.fft.rfftfreq(n, 1/RATE)
    padded = np.pad(x, ((n,n),(0,0)))
    frames = np.lib.stride_tricks.sliding_window_view(padded, n, axis=0)[::hop]
    ft = np.fft.rfft(frames*window)
    power = np.mean(abs(ft)**2, axis=1)*2/(n*(window@window))
    local = uniform_filter1d(power, 19, axis=1).clip(min=0)
    prominence = gaussian_filter1d(db(power)-db(local), 2, axis=0)
    body = power[:,(hz>=350)&(hz<1000)].sum(axis=1)
    strong = slope(db(gaussian_filter1d(body, 16)), -19.5, -16)[:,None]
    # Ease exposed peaks on quieter strokes, leaving more energy around them.
    region = slope(hz,100,185)*(1-slope(hz,500,660))
    cut = -region*(.15+(4.6-2.8*strong)*slope(prominence, 3, 10))
    # Stronger playing brings out higher orders. Avoid lifting the quiet
    # opening's top end or exaggerating the isolated treble strikes.
    upper = slope(hz,630,1050)*(1-slope(hz,1340,1740))
    presence = slope(hz,1750,2400)*(1-slope(hz,3600,5000))
    lift = (.25+3.5*strong)*upper+4*strong**2*presence

    def apply(gain):
        out = np.zeros_like(padded, dtype=float)
        weight = np.zeros(len(padded))
        for i, frame in enumerate(ft):
            idx = slice(i*hop, i*hop+n)
            out[idx] += (np.fft.irfft(frame*(10**(gain[i]/20)-1))*window).T
            weight[idx] += window**2
        return out[n:-n]/weight[n:-n,None]
    return apply(cut), apply(lift)


def segment(x, loop):
    a,b = loop
    return x[round(a*RATE):round(b*RATE)]


def band_levels(x):
    size = 8192
    win = np.hanning(size)
    frames = np.lib.stride_tricks.sliding_window_view(x, size, axis=0)[::960]
    p = (abs(np.fft.rfft(frames*win, 2*size))**2).mean(axis=(0,1))/(size*(win@win))
    hz = np.fft.rfftfreq(2*size, 1/RATE)
    return [round(float(db(p[(hz>=a)&(hz<b)].sum())),2)
            for a,b in [(150,350),(350,450),(450,550),(550,700),(700,1000),
                        (1000,1500),(1500,2000),(2000,4000)]]


if __name__ == '__main__':
    low, high = deltas(synth)
    takes = [ref, synth, examples[4], synth+low, synth+high, synth+low+high, examples[4]+high]
    report = []
    for loop in loops:
        rows = []
        for take in takes:
            clip = segment(take, loop)
            level, peak = loudness(clip)
            trim = target-level
            assert peak+trim < -1
            rows.append(dict(lufs=level, gain=round(trim,2), bands=band_levels(clip)))
        print(loop, 'LUFS / gain / raw band levels')
        for row in rows:
            print(row['lufs'], row['gain'], row['bands'])
        report.append(rows)
    html = Path(__file__).with_name('tone.html').read_text(encoding='utf8')
    html = html.replace('/*REPORT*/', json.dumps(report)).replace('/*WAVS*/', json.dumps([encode(x) for x in takes]))
    (folder/'c3-tone.html').write_text(html, encoding='utf8')
