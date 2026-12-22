"""Build a level-matched spatial comparison from the fitted two-second score."""
import base64
import json
from pathlib import Path
import subprocess

import numpy as np
from scope import RATE, read_audio

folder = Path('test_samples')
bench = Path('build/Release/stroke_performance_bench.exe')
score = Path(__file__).with_name('c3_fitted.txt')
bands = [20,150,250,500,800,1200,2000,5000]


def loudness(clip, target=-20):
    result = subprocess.run(['ffmpeg','-nostdin','-hide_banner','-f','f32le',
                             '-ar',str(RATE),'-ac','2','-i','-','-af',
                             'loudnorm=print_format=json','-f','null','-'],
                            input=clip.astype('<f4').tobytes(), capture_output=True,check=True)
    log = result.stderr.decode(errors='replace')
    stats = json.JSONDecoder().raw_decode(log[log.rindex('{'):])[0]
    gain = target-float(stats['input_i'])
    if not np.isfinite(gain):
        raise ValueError('Cannot measure integrated loudness for this signal')
    if gain+float(stats['input_tp'])>=0:
        raise ValueError('Insufficient peak headroom')
    return gain


def describe(audio, target=-20):
    mid = np.repeat(audio.mean(axis=1,keepdims=True),2,axis=1)
    hz = np.fft.rfftfreq(len(audio),1/RATE)
    spectrum = np.fft.rfft(audio,axis=0)
    def ratio(a,b):
        return round(float(20*np.log10(max(1e-12,np.linalg.norm(a))/max(1e-12,np.linalg.norm(b)))),2)
    balance, width = [], []
    for lo,hi in zip(bands,bands[1:]):
        l,r = spectrum[(hz>=lo)&(hz<hi)].T
        balance.append(ratio(r,l))
        width.append(ratio(l-r,l+r))
    return dict(balance=balance,width=width,gain=[loudness(audio,target),loudness(mid,target)],
                pcm=base64.b64encode(np.clip(np.rint(audio*32768),-32768,32767).astype('<i2').tobytes()).decode())


if __name__ == '__main__':
    clips = [read_audio(folder/'yamaca-c3.wav',0,2)]
    for mode in ['original','placement','depth','both','angled']:
        stem = folder/f'c3-seat-{mode}'
        if not stem.with_suffix('.wav').exists():
            command = [bench,'--score',score,'Studio Grand',stem,'2']
            if mode!='original':
                command.append(mode)
            subprocess.run(command,check=True)
        clips.append(read_audio(stem.with_suffix('.wav'),0,2))
    study = folder/'c3-study-final'
    if not study.with_suffix('.wav').exists():
        subprocess.run([bench,'--score',score,'C3 Study',study,'2'],check=True)
    clips.append(read_audio(study.with_suffix('.wav'),0,2))
    from fit_patch import probe
    clips.append(probe(bench,score,'C3 Study',2,{'Room mix':0}))
    takes = [describe(clip) for clip in clips]
    template = Path(__file__).with_name('seat.html').read_text(encoding='utf8')
    (folder/'c3-study.html').write_text(template.replace('/*TAKES*/',json.dumps(takes)),encoding='utf8')
    for take in takes:
        print(take['gain'],take['balance'],take['width'])
