"""Offline onset detection, polyphonic pitch ranking and listening page."""
import argparse
import base64
import json
from io import BytesIO
from PIL import Image
from pathlib import Path
import subprocess
import sys
import tempfile

import numpy as np
from scope import RATE, read_audio

HOP = 240
MIDI = np.arange(21, 109)
PITCH = 440 * 2.**((MIDI-69)/12)


def name(midi):
    return 'C C# D D# E F F# G G# A A# B'.split()[midi%12]+str(midi//12-1)


def spectrum(samples, size):
    taper = np.hanning(len(samples)).astype('f')
    ft = np.fft.rfft(samples*taper[:, None], size, axis=0)
    return np.sqrt(np.mean(abs(ft)**2, axis=1)) * (2/max(taper.sum(), 1))


def timeline(x, sensitivity):
    # Transient detection uses a shorter window than pitch tracking.
    window = 3840
    padded = np.pad(x, ((window//2, window//2), (0, 0)))
    frames = np.lib.stride_tricks.sliding_window_view(padded, window, axis=0)[::HOP]
    frames = frames[:(len(x)+HOP-1)//HOP]
    taper = np.hanning(window).astype('f')
    rows = []
    for k in range(0, len(frames), 64):
        ft = np.fft.rfft(frames[k:k+64]*taper, axis=2)
        rows.append(np.sqrt(np.mean(abs(ft[:, :, :640])**2, axis=1))*(2/taper.sum()))
    mag = np.concatenate(rows)
    env = np.pad(abs(x).max(axis=1), (0, len(mag)*HOP-len(x))).reshape(-1,HOP).max(axis=1)
    if env.max()<1e-5:
        return [], mag
    first = int(np.flatnonzero(env>=.022*env.max())[0])
    compressed = np.log1p(mag/max(mag.max()*.005, 1e-7))
    rise = np.maximum(0,compressed[4:]-compressed[:-4]).sum(axis=1)
    flux = np.pad(rise, (2,2))
    # Use local prominence so a single loud attack doesn't hide soft repeats.
    threshold = max(.013*flux.max(), .42*np.median(flux))/sensitivity
    peaks = np.flatnonzero((flux[1:-1]>flux[:-2]) & (flux[1:-1]>=flux[2:]))+1
    selected = [first]
    for i in sorted(peaks, key=lambda k:-flux[k]):
        if i <= first+7 or i >= len(mag)-3 or any(abs(i-j)<10 for j in selected):
            continue
        local = flux[max(0,i-28):i+29]
        base = max(flux[max(0,i-13):i].min(),flux[i+1:i+14].min())
        if flux[i]-base < max(threshold, .75*np.median(local)/sensitivity):
            continue
        if env[i:i+6].max() < .012*env.max():
            continue
        if env[i]<.005*env.max():
            i += int(np.argmax(env[i:i+6]>.005*env.max()))
        selected.append(int(i))
    return sorted(selected), mag


def fresh_peaks(x, start, stop):
    length = min(6240, max(3360,stop-start), len(x)-start)
    # Pad before a truncated last strike to retain its short attack.
    lo = max(0,start-min(480, length//6))
    post = x[lo:min(len(x), start+length)]
    size = 16384
    after = spectrum(post, size)
    before = spectrum(x[max(0,lo-4800):lo],size) if lo>=1200 else np.zeros_like(after)
    peaks = np.flatnonzero((after[1:-1]>after[:-2]) & (after[1:-1]>=after[2:]))+1
    peaks = peaks[(peaks>=8) & (peaks<3000)]
    if len(peaks)==0:
        return [], [], []
    # Ignore a ringing partial when little new energy arrived nearby.
    radius = max(2, round(size/len(post)*.65))
    old = np.maximum.reduce([before[np.clip(peaks+i,0,len(before)-1)] for i in range(-radius,radius+1)])
    history = 9600 if np.max(before)>.01*after.max() else 0
    for end in range(lo-1920, max(4799,lo-history), -1920):
        past = spectrum(x[end-4800:end],size)
        old = np.maximum(old, .94*past[peaks])
    amp = after[peaks]
    attack = np.maximum(amp-old,0)
    keep = attack > max(.025*attack.max(),(.12 if length<2400 else .025)*amp.max(),1e-6)
    peaks, attack = peaks[keep], attack[keep]
    l,m,r = [np.log(np.maximum(1e-10, after[peaks+i])) for i in (-1,0,1)]
    shift = .5*(l-r)/np.minimum(l+r-2*m,-1e-8)
    freq = (peaks+shift)*RATE/size
    order = np.argsort(-attack)[:36]
    return freq[order], attack[order], RATE/len(post)


def rank(freq, amp, resolution):
    # Match observed peaks to one harmonic family at a time. Allow modest
    # tuning deviations and string stiffness. Keep one result per piano key.
    tuning = 2**(np.arange(-40,41,10)/1200)
    bases = PITCH[:,None,None,None]*tuning[None,:,None,None]
    orders = np.maximum(1,np.rint(freq/bases))
    stretch = np.array([0.,.00015])[None,None,:,None]
    predicted = orders*bases*np.sqrt(1+stretch*(orders**2-1))
    spread = np.maximum(resolution*.29, freq*.003)
    closeness = np.exp(-.5*((freq-predicted)/spread)**2)*(orders<=24)
    # Prevent a single sinusoid from promoting every subharmonic equally.
    weights = (amp/amp.max())**.62
    votes = closeness*weights/np.sqrt(orders)
    fundamental = (votes*(orders==1)).max(axis=-1)
    scores = votes.sum(axis=-1)*(.72+.28*np.minimum(1,fundamental*2))
    pair = np.minimum((votes*(orders==2)).max(axis=-1), (votes*(orders==3)).max(axis=-1))
    scores += .85*pair*((closeness>.5).sum(axis=-1)>=3)*(1-np.minimum(1,fundamental*2))
    scores *= 1-.11*(np.arange(-40,41,10)[None,:,None]/40)**2
    # A bass note can account for several apparent upper notes. Require
    # evidence outside both the octave and the third harmonic series.
    strong = (closeness>.63) & (weights>.31) & (orders<=22)
    count = strong.sum(axis=-1)
    dense = ((count>=7) & ((strong & (orders%2==1)).sum(axis=-1)>=2)
             & ((strong & (orders%3!=0)).sum(axis=-1)>=3))
    scores += dense*(closeness*weights*strong).sum(axis=-1)*.44*(1-np.minimum(1,fundamental*2))
    best = scores.reshape(len(MIDI),-1).argmax(axis=1)
    strengths = scores.reshape(len(MIDI),-1).max(axis=1)
    ids = np.argsort(-strengths)[:5]
    relative = np.exp(5*(strengths[ids]/max(strengths[ids[0]],1e-8)-1))
    relative /= relative.sum()
    result = []
    for k,prob in zip(ids,relative):
        ti = int(best[k])//2
        result.append(dict(note=name(int(MIDI[k])), midi=int(MIDI[k]), hz=round(float(bases[k,ti,0,0]),2),
                           weight=round(float(prob),5)))
    ti,si = divmod(int(best[ids[0]]),2)
    covered = closeness[ids[0],ti,si]>.16
    return result, covered


def ridge_growth(mag, frame, following, freq):
    # Check that energy rises near this attack and stays up across several
    # frames. Stop at the next attack to avoid borrowing a later note.
    bins = np.clip(np.rint(freq*3840/RATE).astype(int),1,mag.shape[1]-2)
    lo, hi = max(0,frame-17), min(frame+21, following)
    traces = np.maximum.reduce([mag[lo:hi,bins+d] for d in (-1,0,1)])
    early = traces[:max(0,frame-4-lo)]
    prior = np.median(early,axis=0) if len(early) else 0.
    late = traces[min(len(traces)-1,frame-lo+4):]
    sustained = np.median(late,axis=0)
    return np.clip((sustained-prior)/np.maximum(traces.max(axis=0),1e-9),0,1)


def extract(x, sensitivity=1.):
    return detect(x, *timeline(x,sensitivity))


def octave_evidence(freq, amp):
    # Look for two newly excited fundamentals, retaining the lower one's
    # odd harmonics as evidence against an ordinary harmonic series.
    midi = np.rint(69+12*np.log2(freq/440)).astype(int)
    level = {}
    for k, a in zip(midi, amp/amp.max()):
        if 21<=k<=108:
            level[k] = max(a, level.get(k,0))
    pairs = []
    for k, low in level.items():
        high = level.get(k+12,0)
        if low < .065 or high < .15 or max(low,high)<.75:
            continue
        odd = max(level.get(k+19,0), level.get(k+28,0))
        pairs.append((low+high-.5*odd, int(k), high/low, odd))
    return max(pairs) if pairs else None


def octave_runs(attacks):
    # Require repeated evidence across different pitches. A single loud
    # second harmonic does not establish two independently played keys.
    anchors = {}
    for i, (_,freq,amp,_,_,pair) in enumerate(attacks):
        if pair and pair[2]>.62 and pair[3]<.36:
            anchors[i] = pair[1]
    for i, (frame,freq,amp,_,_,_) in enumerate(attacks):
        indices = [j for j in range(i-4,i+5) if j in anchors and
                   abs(attacks[j][0]-frame)*HOP/RATE <= 2.5]
        local = [anchors[j] for j in indices]
        # A stable harmonic ratio across a melody suggests one timbre.
        ratios = [attacks[j][5][2] for j in indices]
        if not ratios or max(ratios)<1.45*min(ratios):
            continue
        if len(local)<3 or len(set(local))<2:
            continue
        center = np.median(local)
        if sum(abs(k-center)<=7 for k in local)<3:
            continue
        keys = np.rint(69+12*np.log2(freq/440)).astype(int)
        strongest = int(keys[np.argmax(amp)])
        low = strongest+12*round((center-strongest)/12)
        if not (21<=low<=96 and low<=strongest<=low+12):
            continue
        lower = amp[keys==low].max(initial=0)
        upper = amp[keys==low+12].max(initial=0)
        if min(lower,upper)<.035*amp.max():
            continue
        # Below A3 a weak fundamental often accompanies loud partials.
        if low<57 or (len(local)<4 and upper<lower):
            continue
        # In an ascending line the dominant peak can become the new top
        # while its own second partial is still visible.
        if low==strongest and amp[keys==low-12].max(initial=0)>.04*amp.max() and upper<.4*lower:
            low -= 12
        yield i,low


def stereo_octave(x, frame, pair):
    """A clear difference in stereo placement can separate an isolated pair."""
    if x.shape[1]!=2 or not pair:
        return False
    pitch = PITCH[pair[1]-21]
    block = x[frame*HOP:frame*HOP+3840]
    if len(block)<2400:
        return False
    t = np.arange(len(block))/RATE
    bands = abs(np.exp(-2j*np.pi*pitch*np.outer([1,2],t)) @
                (np.hanning(len(block))[:,None]*block))
    pan = (bands[:,0]-bands[:,1])/(bands.sum(axis=1)+1e-10)
    return min(pan)<-.25 and max(pan)>.25 and abs(pan[0]-pan[1])>.95


def focus(choices, key):
    # Rank support for a separate voice conditionally on the chord.
    chosen = next((c for c in choices if c['midi']==key), None)
    rest = [c.copy() for c in choices if c['midi']!=key][:4]
    if chosen is None:
        chosen = dict(note=name(key),midi=key,hz=round(float(PITCH[key-21]),2),weight=0.)
    total = sum(c['weight'] for c in rest)
    lead = max((c['weight'] for c in rest),default=0.)+.01
    weight = round(max(chosen['weight'], lead/(total+lead)),5)
    for c in rest:
        c['weight'] = round((1-weight)*c['weight']/total,5) if total else 0.
    return [dict(chosen,weight=weight),*rest]


def key_attacks(x):
    """Fit simultaneous piano spectra, then look for a new rise per key."""
    win = 5760
    if len(x)<win:
        return
    frames = np.lib.stride_tricks.sliding_window_view(
        np.pad(x,((win//2,win//2),(0,0))),win,axis=0)[::2*HOP]
    taper = np.hanning(win)
    rows = []
    for i in range(0,len(frames),64):
        ft = np.fft.rfft(frames[i:i+64]*taper,9600)
        rows.append(np.sqrt(np.mean(abs(ft[:,:,:800])**2,axis=1)))
    y = np.concatenate(rows)
    k = PITCH[:,None,None]
    n = np.arange(1,16)[None,:,None]
    mid = k*n*(1+.00006*(n*n-1))
    partials = np.exp(-.5*((np.arange(800)*5-mid)/np.hypot(5.4,.008*mid))**2)
    bass = np.clip((170-k)/115,0,1)
    weights = n**(.45*bass-.92)*np.exp(-(n-1)/8)*np.where(n==1,1-.75*bass,1)
    bank = (partials*weights).sum(1)
    bank /= np.maximum(np.linalg.norm(bank,axis=1,keepdims=True),1e-10)
    support = y@bank.T
    gram = bank@bank.T
    a = support.copy()
    for _ in range(16):
        a *= support/(a@gram+.01*y.max()+1e-6)
    scale = a.max()
    if not scale:
        return
    a /= scale
    # Local competition suppresses neighboring keys and small carrier ripples.
    for i,j in zip(*np.where((a[1:-1]>a[:-2]) & (a[1:-1]>=a[2:]) & (a[1:-1]>.066))):
        i += 1
        v = a[i,j]
        lo = max(0,i-10)
        if v < .22*a[lo:i+4].max():
            continue
        minimum = a[lo:i,j].min()
        repeat = minimum>.32*v
        if repeat and (v<.17 or minimum>.64*v or a[max(0,lo-8):lo+1,j].max()<.5*v):
            continue
        if v < a[i,max(0,j-1):j+2].max():
            continue
        start = i
        while start>lo and a[start,j]>minimum+.22*(v-minimum):
            start -= 1
        yield int(start*2),int(j+21),float(v),repeat


def recover(x, events, mag):
    original = list(events)
    extra = sorted(key_attacks(x), key=lambda e:-e[2])
    for frame,key,power,repeat in extra:
        if key<36 or frame>=len(mag)-7:
            continue
        close = [e for e in original if abs(e['frame']-frame)<=12]
        if repeat and not any(18<frame-e['frame']<=160 and e['choices'][0]['midi']==key
                              for e in original):
            continue
        if not close:
            if power<.14 or repeat:
                continue
            freq,amp,res = fresh_peaks(x,frame*HOP,(frame+21)*HOP)
            if not len(freq):
                continue
            choices,_ = rank(freq,amp,res)
            close = [dict(frame=frame,choices=choices,amplitude=float(amp.max()),peaks=freq[:6].tolist())]
        nearby = [e['choices'][0]['midi'] for e in events if abs(e['frame']-frame)<=18]
        if any(key==k for k in nearby) or any(abs(key-k)==1 for k in [e['choices'][0]['midi'] for e in close]):
            continue
        if not repeat and any((key-k) in (12,19,24,28,31,36) for k in nearby) and power<.32:
            continue
        if any(k-key==12 for k in nearby) and power<.105:
            continue
        closest = min(close,key=lambda e:abs(e['frame']-frame))
        # A template can fit a subharmonic of unrelated keys. Require a
        # real peak near the inferred fundamental, including on retriggers.
        center = round(PITCH[key-21]*3840/RATE)
        width = max(1,round(.016*center))
        band = mag[frame+1:frame+15].mean(0)
        amplitude = band[center-width:center+width+1].max()
        if amplitude < .06*band.max() or amplitude < max(band[center-width-1],band[center+width+1]):
            continue
        if not repeat and power<.19 and not any(abs(1200*np.log2(f/PITCH[key-21]))<50 for e in close for f in e['peaks']):
            continue
        choices = focus(closest['choices'],key)
        events.append(dict(closest, frame=frame, start=round(frame*HOP/RATE,4),choices=choices,
                           review=['Possible restrike' if repeat else 'Overlapping key'], amplitude=closest['amplitude']*power))
    events.sort(key=lambda e:e['frame'])


def detect(x, starts, mag):
    attacks = []
    floor = .008*mag.max() if len(mag) else 0
    for frame, following in zip(starts, starts[1:]+[len(mag)]):
        freq,amp,res = fresh_peaks(x,frame*HOP,following*HOP)
        if not len(freq):
            continue
        growth = ridge_growth(mag,frame,following,freq)
        if len(x)-frame*HOP < .065*RATE and not np.any(growth>.35):
            continue
        amp = amp*(.24+.76*growth)
        if amp.max()<floor and not (len(freq)==1 and growth[0]>.7 and amp.max()>.004*mag.max()):
            continue
        attacks.append((frame,freq,amp,res,growth,octave_evidence(freq,amp)))

    events = []
    runs = dict(octave_runs(attacks))
    recent = {}
    for index, (frame,freq,amp,res,growth,pair) in enumerate(attacks):
        initial = amp.max()
        chord = []
        for slot in range(5):
            candidates, covered = rank(freq,amp,res)
            top = candidates[0]
            if slot:
                hits = covered & (amp>.10*initial)
                if not np.any(hits & (growth>.32)):
                    break
                if amp.max()<.27*initial or not hits.any() or (hits.sum()<2 and amp.max()<.52*initial):
                    break
                if any(abs(k-top['midi'])<=1 for k,_,_,_ in chord):
                    break
            main = covered & (amp>.15*initial)
            review = []
            if not np.any(main & (growth>.58)):
                review.append('Overlapping sustain')
            if len(x)-frame*HOP < .065*RATE:
                review.append('Clipped attack')
            peaks = np.round(freq[np.argsort(-amp)[:6]],1).tolist()
            low = runs.get(index)
            if slot==0 and low is None and pair and top['midi'] in (pair[1],pair[1]+12) and stereo_octave(x,frame,pair):
                low = pair[1]
            if slot==0 and low is not None and abs(low-top['midi'])<=12:
                for key in (low, low+12):
                    chord.append((key,focus(candidates,key),review+['Possible octave'],peaks))
                if top['midi']<low-5 and np.count_nonzero(covered)>=5:
                    chord.append((top['midi'],candidates,review,peaks))
            else:
                chord.append((top['midi'],candidates,review,peaks))
            if not covered.any() or covered.all():
                break
            freq,amp,growth = freq[~covered],amp[~covered],growth[~covered]
        for key,candidates,review,peaks in chord:
            prev = recent.get(key)
            if prev is not None and (frame-prev)*HOP/RATE < .095:
                # Two flux peaks can describe one hammer. Keep a rapid
                # repetition if the fundamental decayed between strikes.
                center = round(PITCH[key-21]*3840/RATE)
                trace = mag[prev:frame+5,center-1:center+2].max(axis=1)
                dip = len(trace)>10 and trace[4:-4].min()<.6*min(trace[:4].max(),trace[-4:].max())
                if not dip:
                    continue
            recent[key] = frame
            if candidates[0]['weight']<.5:
                review.append('Split vote')
            events.append(dict(review=review,frame=frame,start=round(frame*HOP/RATE,4),
                               choices=candidates,amplitude=float(initial),peaks=peaks))
    if events:
        recover(x,events,mag)
    # Estimate audible tails using only the partials of the leading hypothesis.
    # Keep overlapping pitches and stop a repeated key at the next strike.
    maximum = max((e['amplitude'] for e in events),default=1)
    for i,e in enumerate(events):
        frame = e.pop('frame')
        hz = e['choices'][0]['hz']
        bins = np.rint(hz*np.arange(1,5)*3840/RATE).astype(int)
        bins = bins[bins<mag.shape[1]-1]
        partials = np.maximum.reduce([mag[:,bins+d] for d in (-1,0,1)])
        energy = np.linalg.norm(partials/np.sqrt(np.arange(1,len(bins)+1)),axis=1)
        peak = energy[frame:frame+25].max()
        limit = next((r['frame'] for r in events[i+1:] if r['choices'][0]['midi']==e['choices'][0]['midi']), len(mag))
        end = limit
        for j in range(frame+14,limit,2):
            if energy[j:j+12].max()<.23*peak:
                end = j
                break
        e['end'] = round(min(len(x)/RATE, end*HOP/RATE),4)
        e['strength'] = round(.24+.46*np.sqrt(e.pop('amplitude')/maximum),3)
        e['edge'] = bool(len(x)-frame*HOP < .065*RATE)
    return events


def pcm(x):
    return base64.b64encode(np.clip(np.rint(x*32768), -32768, 32767).astype('<i2').tobytes()).decode()


def spectrogram_png(mag):
    # Use the detector's own time-frequency grid, with log-spaced rows.
    bins = np.geomspace(4800, 25, 400)*3840/RATE
    lo = bins.astype(int)
    values = mag[:, lo]*(1-(bins-lo)) + mag[:, lo+1]*(bins-lo)
    level = 20*np.log10(np.maximum(values.T/max(values.max(),1e-8),1e-5))
    palette = np.array([[7,13,26],[22,34,65],[80,67,121],[221,114,89],[255,228,148]])
    rgb = np.stack([np.interp(level,[-64,-44,-28,-14,0],c) for c in palette.T],axis=-1)
    out = BytesIO()
    Image.fromarray(rgb.astype('uint8')).save(out,format='PNG')
    return base64.b64encode(out.getvalue()).decode()


def piano_bank(events, renderer):
    # Provide nearby source keys for freely retuned previews.
    keys = sorted(set(range(21,109,6)) | {108} | {c['midi'] for e in events for c in e['choices']})
    bank = {}
    with tempfile.TemporaryDirectory() as folder:
        for key in keys:
            stem = Path(folder)/str(key)
            score = stem.with_suffix('.txt')
            score.write_text(f'0 2 {440*2**((key-69)/12):.5f} 0.55\n')
            subprocess.run([renderer, '--score', score, 'Studio Grand', stem, '2'],
                           capture_output=True, check=True,
                           creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0))
            bank[key] = pcm(read_audio(stem.with_suffix('.wav'), 0, 2))
    return bank


def fit_strengths(audio, events, bank):
    """Estimate piano stroke strengths jointly from overlapping preview spectra."""
    hop, half = 960, 1920
    window = np.hanning(2*half)

    def features(samples):
        frames = np.lib.stride_tricks.sliding_window_view(samples, 2*half, axis=0)[::hop]
        power = np.mean(abs(np.fft.rfft(frames*window))**2, axis=1)
        return power[:, :321]

    target = features(np.pad(audio, ((half,half),(0,0))))
    residual = target.copy()
    weight = 1/(target+.02*target.max()+1e-9)
    tracks = []
    # Store only frames that overlap each stroke, aligned to the reference hop.
    for event in events:
        c = event['choices'][0]
        speed = c['hz']/(440*2**((c['midi']-69)/12))
        key = bank[c['midi']]
        # Keep the original mid-channel fitting model separate from stereo playback.
        stereo = np.frombuffer(base64.b64decode(key), '<i2').reshape(-1,2)
        sample = np.rint(stereo.mean(axis=1))/32768/.55
        start = round(event['start']*RATE)
        length = min(len(audio)-start, round((event['end']-event['start'])*RATE),
                     int(len(sample)/speed))
        t = np.arange(length)
        y = np.interp(t*speed, np.arange(len(sample)), sample)*np.minimum(1,(length-t)/2400)
        first = max(0,(start-half)//hop)
        offset = half+start-first*hop
        track = features(np.pad(y[:,None], ((offset,2*half),(0,0))))[:len(target)-first]
        region = slice(first, first+len(track))
        weighted = track*weight[region]
        denom = max(1e-9, np.sum(weighted*track))
        power = event['strength']**2
        residual[region] -= power*track
        tracks.append((region,track,weighted/denom))

    # Approximate independent phases by adding powers. Coordinate descent
    # lets an earlier stroke account for sustain under a later attack.
    powers = np.array([e['strength']**2 for e in events])
    for _ in range(6):
        for i,(region,track,gradient) in enumerate(tracks):
            if events[i]['edge']:
                continue
            delta = np.sum(gradient*residual[region])
            updated = np.clip(powers[i]+delta, (.1*events[i]['strength'])**2, 1.)
            residual[region] -= (updated-powers[i])*track
            powers[i] = updated
    return np.sqrt(powers)


def generate(source, output, start=0, duration=2, sensitivity=1, renderer=None, selections=None):
    if not (0 <= start and 0 < duration <= 30 and .1 <= sensitivity <= 5):
        raise ValueError('Choose a nonnegative start, up to 30 seconds and sensitivity from 0.1 to 5.')
    output = Path(output).with_suffix('.html')
    report = output.with_suffix('.json')
    if output.exists() or report.exists():
        raise FileExistsError('Choose a new name for the HTML and JSON files.')
    audio = read_audio(source, start, duration)
    if len(audio)<RATE*.05:
        raise ValueError('Select at least 50 ms of audio.')
    starts, mag = timeline(audio, sensitivity)
    events = detect(audio, starts, mag)
    if not events:
        raise ValueError('No pitched events detected in this interval.')
    data = dict(file=Path(source).name, start=start, duration=len(audio)/RATE, rate=RATE,
                channels=audio.shape[1], sensitivity=sensitivity, events=events,
                weightMeaning='Relative support among five candidates, uncalibrated')
    bank = piano_bank(events, renderer) if renderer else {}
    if bank:
        for event, strength in zip(events, fit_strengths(audio, events, bank)):
            event['pianoStrength'] = round(float(strength), 5)
    page = Path(__file__).with_name('notes.html').read_text(encoding='utf8')
    payload = dict(data, reference=pcm(audio), piano=bank,
                   map=spectrogram_png(mag), selections=selections)
    output.write_text(page.replace('/*PAYLOAD*/', json.dumps(payload).replace('<',r'\u003c')),encoding='utf8')
    report.write_text(json.dumps(data,indent=2), encoding='utf8')
    return output


def gui():
    import tkinter as tk
    from tkinter import filedialog, messagebox, simpledialog, ttk
    from concurrent.futures import ThreadPoolExecutor
    import webbrowser

    root = tk.Tk()
    root.withdraw()
    source = filedialog.askopenfilename(title='Choose a recording')
    if not source:
        return
    start = simpledialog.askfloat('Note Guess','Start in seconds',initialvalue=0,minvalue=0)
    if start is None:
        return
    duration = simpledialog.askfloat('Note Guess','Duration in seconds',initialvalue=2,minvalue=.05,maxvalue=30)
    if duration is None:
        return
    output = filedialog.asksaveasfilename(title='New listening test',defaultextension='.html',
                                          filetypes=[('Listening test','*.html')])
    if not output:
        return
    renderer = Path(sys.executable).with_name('stroke_performance_bench.exe') if getattr(
        sys,'frozen',False) else Path('build/Release/stroke_performance_bench.exe')
    if not renderer.exists() or not messagebox.askyesno('Note Guess','Include Studio Grand previews? This takes longer.'):
        renderer = None
    root.title('Note Guess')
    ttk.Label(root,text='Finding notes and preparing previews...',padding=16).pack()
    bar = ttk.Progressbar(root,mode='indeterminate')
    bar.pack(fill='x')
    bar.start()
    root.deiconify()
    with ThreadPoolExecutor(1) as worker:
        job = worker.submit(generate, source, output, start, duration, renderer=renderer)

        def poll():
            if not job.done():
                root.after(100,poll)
                return
            try:
                webbrowser.open(job.result().resolve().as_uri())
            except Exception as error:
                messagebox.showerror('Note Guess',str(error))
            root.destroy()
        root.after(100,poll)
        root.mainloop()


if __name__ == '__main__':
    if len(sys.argv)==1:
        gui()
    else:
        parser = argparse.ArgumentParser(description=__doc__)
        parser.add_argument('source')
        parser.add_argument('-o','--output',required=True)
        parser.add_argument('--start',type=float,default=0)
        parser.add_argument('--duration',type=float,default=2)
        parser.add_argument('--sensitivity',type=float,default=1)
        parser.add_argument('--renderer',help='Optional stroke_performance_bench executable for Studio Grand')
        generate(**vars(parser.parse_args()))
