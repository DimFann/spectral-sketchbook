"""Offline chord recovery using isolated strokes rendered by a piano preset."""
import argparse
import json
from pathlib import Path
import tempfile
import wave

import numpy as np

from fit_patch import compare, features, probe
from note_guess import MIDI, PITCH, RATE, HOP, detect, fit_strengths, focus, pcm, timeline
from scope import read_audio


def render_bank(renderer, preset):
    """One independent preview per key, reused for all clips in this run."""
    with tempfile.TemporaryDirectory() as tmp:
        score = Path(tmp)/'key.txt'
        bank = {}
        for key, hz in zip(MIDI, PITCH):
            score.write_text(f'0 1.5 {hz} .55\n')
            bank[int(key)] = probe(renderer, score, preset, 2, {})
    return bank


WINDOW = 5760


def spectrum(x):
    frame = np.zeros((WINDOW, x.shape[1]))
    frame[:len(x)] = x
    ft = np.fft.rfft(frame*np.hanning(WINDOW)[:,None], 9600, axis=0)
    return np.sqrt(np.mean(abs(ft[:801])**2, axis=1))


def templates(bank):
    rows = np.array([spectrum(bank[key][:WINDOW]) for key in MIDI])**.75
    return rows/np.maximum(np.linalg.norm(rows, axis=1, keepdims=True), 1e-10)


def attack(audio, start):
    pos = round(start*RATE)
    after = spectrum(audio[pos:pos+WINDOW])
    before = spectrum(audio[pos-WINDOW:pos]) if pos>=WINDOW else 0
    return np.maximum(after-.92*before, 0)**.75


def chord(target, rows, prior):
    """Forward selection with a lower cost for keys proposed by the detector."""
    scale = np.linalg.norm(target)
    if scale<1e-8:
        return []
    target = target/scale
    cost = np.array([.12 if k in prior else .235 for k in MIDI])
    # A template is unit length, so its positive projection squared is
    # the reduction in squared residual before refitting the other keys.
    chosen = []
    residual = target
    weights = []
    for _ in range(6):
        gain = rows @ residual
        score = gain**2-cost**2
        score[gain<=0] = -1
        for j in chosen:
            score[max(0,j-1):j+2] = -1
        best = int(score.argmax())
        if score[best]<=0:
            break
        chosen.append(best)
        basis = rows[chosen].T
        weights = np.linalg.lstsq(basis, target, rcond=None)[0].clip(0)
        residual = target-basis@weights
    return [j+21 for j,w in zip(chosen,weights) if w>cost[j]]


def release(mag, key, start, duration):
    # Track the added key independently of its chord companions.
    i = round(start*RATE/HOP)
    bins = np.rint(PITCH[key-21]*np.arange(1,5)*3840/RATE).astype(int)
    bins = bins[bins<mag.shape[1]-1]
    levels = np.maximum.reduce([mag[i:,bins+d] for d in (-1,0,1)])
    energy = np.linalg.norm(levels/np.sqrt(np.arange(1,len(bins)+1)),axis=1)
    threshold = .23*energy[:25].max()
    for j in range(14,len(energy),2):
        if energy[j:j+12].max()<threshold:
            return (i+j)*HOP/RATE
    return duration


def group_attacks(events):
    groups = []
    for event in events:
        if not groups or event['start']-groups[-1][0]['start']>.04:
            groups.append([])
        groups[-1].append(event)
    return groups


def refine(audio, events, rows, mag):
    groups = group_attacks(events)
    result = []
    last = {}
    for group in groups:
        start = group[0]['start']
        prior = {e['choices'][0]['midi']:e for e in group}
        if len(audio)/RATE-start<.09:
            result.extend(group)
            continue
        keys = chord(attack(audio,start),rows,prior)
        for key in keys:
            if key not in prior and (start-last.get(key,-1)<.095 or any(
                    0<e['start']-start<.085 and e['choices'][0]['midi']==key for e in events)):
                continue
            last[key] = start
            if key in prior:
                result.append(prior[key])
                continue
            source = group[0]
            end = release(mag, key, start, len(audio)/RATE)
            result.append(dict(source, proposed=True, end=end, choices=focus(source['choices'],key),
                               review=['Preset chord fit']))
    return sorted(result,key=lambda e:e['start'])


def combine(original, proposal):
    """Retain every original attack and add only the proposed new pitches."""
    return sorted(original+[e for e in proposal if e.get('proposed')],
                  key=lambda e:e['start'])


def score_rows(audio, events, previews):
    ordered = sorted(events, key=lambda e:e['start'])
    following = {}
    bounded = []
    for e in reversed(ordered):
        key = e['choices'][0]['midi']
        end = min(e['end'],following.get(key,e['end']))
        if end>e['start']:
            bounded.append(dict(e,end=end))
            following[key] = e['start']
    bounded.reverse()
    strengths = fit_strengths(audio, bounded, previews)
    return [[e['start'],e['end'],e['choices'][0]['hz'],s] for e,s in zip(bounded,strengths)]


def local_edits(original, proposal, losses, duration):
    """Select a score per attack using the next 200 ms of rendered error."""
    groups = group_attacks(original)
    selected = []
    for group in groups:
        start = group[0]['start']
        fitted = [e for e in proposal if start<=e['start']<=group[-1]['start']]
        alternatives = dict(original=group,assisted=fitted,combined=combine(group,fitted))
        # 100 ms windows at 10 ms intervals, centered 50 ms into each frame.
        i = max(0, round(100*start)-5)
        def cost(label):
            return losses[label][i:i+20].sum()+.0015*len(alternatives[label])/duration
        selected.extend(alternatives[min(losses,key=cost)])
    return selected or original


def reconstruct(audio, renderer, preset, bank, output, sensitivity=1., *, source=None, start=0):
    """Compare complete stroke renders, including release and room response."""
    starts, mag = timeline(audio,sensitivity)
    original = detect(audio,starts,mag)
    if not original:
        raise ValueError('No pitched attacks detected')
    proposal = refine(audio,original,templates(bank),mag)
    previews = {k:pcm(v) for k,v in bank.items()}
    ref = features(audio)
    duration = len(audio)/RATE
    output.mkdir(parents=True, exist_ok=False)
    trials = {}
    def pitches(events):
        return {(e['start'],e['choices'][0]['midi']) for e in events}
    baseline = pitches(original)

    losses = {}
    alternatives = dict(original=original, assisted=proposal, combined=combine(original,proposal))
    for label in [*alternatives, 'local']:
        events = (local_edits(original,proposal,losses,duration)
                  if label=='local' else alternatives[label])
        if not events:
            continue
        score = output/(label+'.txt')
        rows = score_rows(audio,events,previews)
        np.savetxt(score, rows, fmt='%.6f')
        y = probe(renderer,score,preset,duration,{})[:len(audio)]
        rendered = features(y)
        metrics = compare(ref,rendered)
        losses[label] = np.sum((ref[0]-rendered[0])**2,axis=1)/np.sum(ref[0]**2)
        # Penalize complexity per second, so a negligible improvement does
        # not justify adding more strokes to a short phrase.
        cost = metrics[0]+.0015*len(rows)/duration
        keys = pitches(events)
        trials[label] = dict(strokes=len(rows),error=float(metrics[0]),
                             added=sorted(keys-baseline),removed=sorted(baseline-keys),
                             texture_db=float(metrics[1]),balance_db=float(metrics[2]),
                             bias_db=metrics[3:].tolist(),cost=float(cost))
        with wave.open(str(output/(label+'.wav')),'wb') as f:
            f.setparams((2,2,RATE,0,'NONE',''))
            f.writeframes(np.clip(np.rint(y*32767),-32768,32767).astype('<i2').tobytes())
    winner = min(trials,key=lambda k:trials[k]['cost'])
    report = dict(source=source,start=start,preset=preset,duration=duration,sensitivity=sensitivity,
                  selected=winner,trials=trials)
    (output/'report.json').write_text(json.dumps(report,indent=2))
    (output/'selected.txt').write_bytes((output/(winner+'.txt')).read_bytes())
    return report


if __name__=='__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source',type=Path)
    parser.add_argument('--output',type=Path,required=True)
    parser.add_argument('--renderer',type=Path,default=Path('build/Release/stroke_performance_bench.exe'))
    parser.add_argument('--preset',default='C3 Close')
    parser.add_argument('--start',type=float,default=0)
    parser.add_argument('--duration',type=float,default=10)
    parser.add_argument('--sensitivity',type=float,default=1)
    args = parser.parse_args()
    if args.output.exists() or args.start<0 or not .1<=args.duration<=30 or not .1<=args.sensitivity<=5:
        parser.error('Choose a new output directory, nonnegative start, 0.1-30 s and sensitivity 0.1-5.')
    x = read_audio(args.source,args.start,args.duration)
    if len(x)<RATE*.1:
        parser.error('Need at least 100 ms of audio')
    bank = render_bank(args.renderer,args.preset)
    result = reconstruct(x,args.renderer,args.preset,bank,args.output,args.sensitivity,
                         source=args.source.name,start=args.start)
    print(json.dumps(result,indent=2))
