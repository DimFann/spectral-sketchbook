"""Compare piano attacks by pitch first and then by level, using actual stroke renders."""
import argparse
import base64
import io
import json
from pathlib import Path
import tempfile
import wave
import csv
from scope import read_audio

import numpy as np

from fit_patch import probe
from note_guess import HOP, RATE, name, rank, timeline, fresh_peaks, spectrum

NFFT = 16384
FREQ = np.fft.rfftfreq(NFFT,1/RATE)[:2049]


def window(n):
    fade = min(n//2,round(.008*RATE))
    w = np.ones(n)
    ramp = np.sin(np.linspace(0,np.pi/2,fade))**2
    w[:fade],w[-fade:] = ramp,ramp[::-1]
    return w[:,None]


def isolate(audio, start, length):
    """Attenuate power already present before the attack, preserving stereo phase."""
    raw = audio[start:start+length]
    n = len(raw)
    taper = window(n)
    after = np.fft.rfft(raw*taper,NFFT,axis=0)
    power = np.mean(abs(after)**2,axis=1)
    history = []
    for gap in (0,n//2,n):
        end = start-gap
        if end<n:
            break
        ft = np.fft.rfft(audio[end-n:end]*taper,NFFT,axis=0)
        history.append(np.mean(abs(ft)**2,axis=1))
    if not history:
        return raw*taper
    kernel = np.array([1,2,3,2,1])/9
    old = np.convolve(np.max(history,axis=0),kernel,'same')
    new = np.convolve(power,kernel,'same')
    mask = np.maximum(0,1-old/(new+1e-12))
    return np.fft.irfft(after*mask[:,None],NFFT,axis=0)[:n]


def attacks(audio,start,end,sensitivity):
    starts,_ = timeline(audio,sensitivity)
    candidates=[]
    for frame in starts:
        t = frame*HOP/RATE
        if not start<=t<end:
            continue
        n=frame*HOP
        f,a,res=fresh_peaks(audio,n,n+round(.105*RATE))
        raw=audio[n:n+round(.105*RATE)]
        isolated=isolate(audio,n,len(raw))
        share=float(np.linalg.norm(isolated)/max(np.linalg.norm(raw),1e-9))
        mag=spectrum(isolated,NFFT)[:len(FREQ)]
        peaks=np.flatnonzero((mag[1:-1]>mag[2:]) & (mag[1:-1]>=mag[:-2]))+1
        peaks=peaks[(peaks>8) & (mag[peaks]>.075*mag.max())]
        if not len(peaks) or share<.16:
            continue
        peaks=peaks[np.argsort(-mag[peaks])[:20]]
        options,_=rank(FREQ[peaks],mag[peaks],RATE/len(raw))
        if len(f):
            more,_=rank(f,a,res)
            options.extend(c for c in more if c['midi'] not in {v['midi'] for v in options})
        # Count a rapid bloom of the same pitch only once.
        if candidates and t-candidates[-1]['start']<.12:
            last=candidates[-1]
            if t-last['start']<.07 or last['options'][0]['midi']==options[0]['midi']:
                last['merged'].append(t)
                continue
        candidates.append(dict(start=t,share=round(share,3),options=options,
                               peaks=FREQ[peaks[:8]].round(1).tolist(),merged=[]))
    return candidates

# A short attack has no unique "perceived pitch" or integrated loudness.
# Frequency weighting and compression below are listening proxies.
def level(audio):
    f=np.fft.rfftfreq(len(audio),1/RATE)
    q=f*f
    w=1.2589*(12200**2*q*q)/((q+20.6**2)*(q+12200**2)*np.sqrt((q+107.7**2)*(q+737.9**2)))
    power=np.mean(abs(np.fft.rfft(audio,axis=0))**2,axis=1)
    return float(10*np.log10(max(1e-14,2*np.sum(power*w*w)/len(audio)**2)))


def profile(audio):
    mag=spectrum(audio,NFFT)[:len(FREQ)]
    # Emphasize resolved ridges while retaining weaker partials.
    p=np.maximum(mag-.02*mag.max(),0)**.68
    p[:8]=0
    return p/max(np.linalg.norm(p),1e-12)


def pitch_search(target,options,preview):
    goal=profile(target)
    choices=[]
    for option in options:
        hz=option['hz']
        template=profile(preview(hz,.45))
        def match(cents):
            p=np.interp(FREQ/2**(cents/1200),FREQ,template,right=0)
            return float(goal@p/max(np.linalg.norm(p),1e-12))
        # Keep one best fit per key. Use interpolation only to search.
        offset=1200*np.log2(hz/440)-100*(option['midi']-69)
        cents=max(range(-50,51,2),key=lambda c:match(c-offset)-.015*(c/50)**2)
        tuned=round(float(hz*2**((cents-offset)/1200)),3)
        closeness=match(cents-offset)
        choices.append(dict(note=option['note'],hz=tuned,similarity=round(closeness,4),
                            score=round(closeness+.12*option['weight'],4)))
    return sorted(choices,key=lambda v:-v['score'])


def harmonic_balance(audio,hz):
    # Compare higher partials with the local fundamental, not total energy.
    mag=spectrum(audio,NFFT)[:len(FREQ)]
    power=[]
    for k in range(1,7):
        if k*hz>FREQ[-1]-40:
            break
        mask=abs(FREQ-k*hz)<min(.35*hz,max(12,.01*k*hz))
        power.append(float(mag[mask]@mag[mask]))
    if len(power)<2:
        return None
    return 10*np.log10((sum(power[1:])+1e-12)/(power[0]+1e-12))


def fit(target,event,bench,preset,path):
    n=len(target)
    def preview(hz,strength):
        path.write_text(f'0 {n/RATE:.6f} {hz:.5f} {strength:.6f}\n')
        return probe(bench,path,preset,n/RATE,{})*window(n)

    candidates=pitch_search(target,event['options'],preview)
    hz=candidates[0]['hz']
    goal=level(target)
    baseline=preview(event['options'][0]['hz'],.45)
    # Verify the interpolation against a real render at the original pitch.
    coarse=next(o['hz'] for o in event['options'] if o['note']==candidates[0]['note'])
    goal_shape=profile(target)
    hz,initial=max([(coarse,preview(coarse,.45)),(hz,preview(hz,.45))],
                   key=lambda pair:profile(pair[1])@goal_shape)
    # Rerender at every pressure, since it also changes harmonic balance.
    low,high=.005,1.
    best=(abs(level(initial)-goal),.45,initial)
    for strength in [1.,None,None,None,None,None,None,None]:
        if strength is None:
            strength=(low+high)/2
        take=preview(hz,strength)
        delta=level(take)-goal
        if abs(delta)<best[0]:
            best=(abs(delta),strength,take)
        if delta<0:
            low=strength
        else:
            high=strength
        if abs(delta)<.08 or low==high:
            break
    error,strength,take=best
    gain=goal-level(initial)
    adjusted=initial*10**(gain/20)
    reference_balance=harmonic_balance(target,hz)
    def bias(clip):
        if reference_balance is not None:
            return round(float(harmonic_balance(clip,hz)-reference_balance),2)
    result=dict(preset=preset,note=candidates[0]['note'],hz=hz,
                strength=round(strength,5),target_db=round(goal,2),
                gain_db=round(gain,2),pressure_error_db=round(level(take)-goal,2),
                gain_harmonics_db=bias(adjusted),pressure_harmonics_db=bias(take),
                gain_similarity=round(float(profile(adjusted)@profile(target)),4),
                pressure_similarity=round(float(profile(take)@profile(target)),4),
                initial_similarity=round(float(profile(baseline)@profile(target)),4),
                candidates=candidates)
    return result,adjusted,take


def analyze(audio,start,end,sensitivity,bench,presets):
    events=attacks(audio,start,end,sensitivity)
    with tempfile.TemporaryDirectory() as folder:
        for i,event in enumerate(events):
            t=event['start']
            next_time=events[i+1]['start'] if i+1<len(events) else len(audio)/RATE
            n=round(t*RATE)
            length=min(round(.105*RATE),round((next_time-t)*RATE),len(audio)-n)
            if length<.04*RATE:
                continue
            target=isolate(audio,n,length)
            raw=audio[n:n+length]*window(length)
            event['seconds']=round(length/RATE,4)
            event['results']=[]
            clips=[raw,target]
            for preset in presets:
                result,matched,pressure=fit(target,event,bench,preset,Path(folder)/'note.txt')
                clips.extend([matched,pressure])
                event['results'].append(result)
            review=[]
            if len({r['note'] for r in event['results']})>1:
                review.append('Different keys')
            if min((r['candidates'][0]['score']-r['candidates'][1]['score']
                   for r in event['results'] if len(r['candidates'])>1),default=1)<.11:
                review.append('Close alternatives')
            if min(r['gain_similarity'] for r in event['results'])<.72:
                review.append('Weak match')
            if t+event['seconds']>end:
                review.append('Uses following audio')
            if event['merged']:
                review.append('Merged peaks')
            event['review']=review
            yield event,clips

def encode(clip,trim):
    with io.BytesIO() as data:
        with wave.open(data,'wb') as out:
            out.setparams((clip.shape[1],2,RATE,0,'NONE',''))
            out.writeframes(np.rint(clip*trim*32767).astype('<i2').tobytes())
        return base64.b64encode(data.getvalue()).decode()


def synthesize(bench,preset,rows,seconds):
    with tempfile.TemporaryDirectory() as folder:
        path=Path(folder)/'phrase.txt'
        np.savetxt(path,rows,fmt='%.6f')
        return probe(bench,path,preset,seconds,{})


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('audio')
    parser.add_argument('--start',type=float,default=0)
    parser.add_argument('--duration',type=float,default=2)
    parser.add_argument('--sensitivity',type=float,default=4)
    parser.add_argument('--bench',default='build/Release/stroke_performance_bench.exe')
    parser.add_argument('--presets',nargs='+',default=['C3 Study','Treble End Grand'])
    parser.add_argument('--output',required=True,type=Path)
    args=parser.parse_args()
    if not (0<=args.start and .1<=args.duration<=10 and .1<=args.sensitivity<=5):
        parser.error('Use a nonnegative start, 0.1 to 10 seconds and sensitivity from 0.1 to 5')
    # Extra context on both sides protects the first and last attacks.
    offset=max(0,args.start-.5)
    start=args.start-offset
    audio=read_audio(args.audio,offset,start+args.duration+.3)
    if len(audio)/RATE-start<.1:
        parser.error('Too little audio in the selected interval')
    end=min(len(audio)/RATE,start+args.duration)
    events=[]
    clips=[]
    args.output.mkdir(exist_ok=False,parents=True)
    for event,group in analyze(audio,start,end,args.sensitivity,args.bench,args.presets):
        event['start']=round(event['start']+offset,5)
        event['merged']=[round(t+offset,5) for t in event['merged']]
        events.append(event)
        clips.append(group)
        print(event['start'],*(r['note'] for r in event['results']),flush=True)
    if not events:
        parser.error('No pitched attacks found')
    # Diagnostic phrases start empty. Guess a short hold up to the next
    # strike of the same key. These guesses do not estimate pedal state.
    ref=audio[round(start*RATE):round(end*RATE)]
    phrases=[ref]
    for j,preset in enumerate(args.presets):
        rows=[]
        for i,e in enumerate(events):
            r=e['results'][j]
            t=e['start']-args.start
            repeat=next((item['start']-args.start for item in events[i+1:]
                         if item['results'][j]['note']==r['note']),args.duration)
            rows.append([t,min(t+.55,repeat,len(ref)/RATE),r['hz'],r['strength']])
        np.savetxt(args.output/f'pressure-{j+1}.txt',rows,fmt='%.6f',header=preset)
        phrases.append(synthesize(args.bench,preset,rows,len(ref)/RATE))
    report=dict(file=Path(args.audio).name,start=args.start,duration=len(ref)/RATE,
                presets=args.presets,sensitivity=args.sensitivity,events=events)
    (args.output/'measurements.json').write_text(json.dumps(report,indent=2))
    with (args.output/'matches.csv').open('w',newline='') as out:
        fields=['start','review','preset','note','hz','gain_db','strength','pressure_error_db',
                'initial_similarity','gain_similarity','pressure_similarity',
                'gain_harmonics_db','pressure_harmonics_db','target_db']
        writer=csv.DictWriter(out,fields,extrasaction='ignore')
        writer.writeheader()
        for event in events:
            for result in event['results']:
                writer.writerow(dict(result,start=event['start'],review=' / '.join(event['review'])))
    trim=.82/max(1,max(abs(a).max() for group in clips for a in group))
    report['clips']=[[encode(a,trim) for a in group] for group in clips]
    rms=[np.sqrt(np.mean(a**2)) for a in phrases]
    if min(rms)<1e-8:
        parser.error('Silent reference or phrase')
    matched=[a/r for a,r in zip(phrases,rms)]
    headroom=.82/max(abs(a).max() for a in matched)
    report['phrases']=[encode(a,headroom) for a in matched]
    template=Path(__file__).with_name('bounce.html').read_text(encoding='utf8')
    payload=json.dumps(report).replace('<',r'\u003c')
    (args.output/'listen.html').write_text(template.replace('/*DATA*/',payload),encoding='utf8')


if __name__=='__main__':
    main()
