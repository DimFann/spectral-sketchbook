"""Turn a keyed-instrument excerpt into an editable score and one fitted preset."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import csv
import json
from pathlib import Path
import subprocess
import tempfile

import numpy as np

from fit_patch import difference, probe
from key_metrics import evaluate, measurements, passages
from preset_fit import reconstruct, render_bank
from scope import RATE, read_audio

BASES = ['C3 Close','C3 Treble End','C3 Showroom','Studio Grand','Upright Piano',
         'Felt Piano','Electric Piano','Harpsichord','Pipe Organ','Reed Piano',
         'Tonewheel Organ','Classic Piano','Concert Grand','Warm Grand','Bright Grand']


def proposals(base):
    """Search voicing, then string/envelope decay, then independent room paths."""
    if base in ('Electric Piano','Reed Piano'):
        color, decay = 'Bell amount','Decay'
    elif base=='Harpsichord':
        color, decay = 'Pick position','Sustain'
    elif base in ('Pipe Organ','Tonewheel Organ'):
        color, decay = 'Registration','Attack'
    else:
        color, decay = 'Hammer','Sustain'
    yield 'tone', [{color:v,'Brightness':b} for v,b in
                   [(.18,.35),(.42,.55),(.68,.78),(.86,.85),(.38,.82)]]
    if base.startswith('C3') or base.endswith('Grand'):
        yield 'decay', [dict(Sustain=s,Pedal=p,Release=r,Resonance=m) for s,p,r,m in
                        [(1.35,.1,.32,.34),(1.65,.14,.38,.53),(2.4,.22,.4,.38),(3.4,.32,.55,.61)]]
        yield 'touch', [dict(Expression=e,Impact=i) for e,i in [(.25,.03),(.48,.11),(.8,.06)]]
    else:
        times = [.005,.03,.08,.14] if decay=='Attack' else [.55,1.25,2.2,3.5]
        yield 'decay', [{decay:t} for t in times]
    yield 'room', [{'Room mix':m,'Room size':s,'Damping':d,'Room width':w} for m,s,d,w in
                   [(0,4,.55,.7),(.35,2.8,.65,.9),(.48,4.6,.57,1),(.32,11.4,.5,.75),
                    (.53,11.4,.64,1),(.72,11.4,.28,1)]]
    yield 'mic', [{'Mic side':p,'Distance':d,'Mic width':w} for p,d,w in
                  [(0,.76,1),(1,.76,.8),(1,3,.55),(-1,1.5,.8)]]


def fit(x, score, renderer, output, workers, bases=BASES):
    ref = measurements(x,score)
    stereo = np.std(x[:,0]-x[:,1])>1e-5*np.std(x)
    trials = []
    def render(candidate):
        base,params = candidate
        y = probe(renderer,output/'score.txt',base,len(x)/RATE,params)
        stats = measurements(y,score)
        metrics,_,_ = evaluate(ref,stats,score,stereo)
        return dict(base=base,controls=params,metrics=metrics,segments=passages(ref,stats),
                    clipped=int(np.count_nonzero(abs(y)>=1))),y

    def cost(t):
        return (bool(t['clipped']),t['metrics']['loss'])

    with ThreadPoolExecutor(workers) as pool:
        def stage(name, candidates):
            for trial,y in pool.map(render,candidates):
                trial.update(stage=name,index=len(trials))
                np.save(output/f"{len(trials)}.npy",y)
                trials.append(trial)
            best = min(trials,key=cost)
            print(name,best['base'],round(best['metrics']['loss'],4),flush=True)
            return best
        initial = best = stage('factory',[(base,{}) for base in bases])
        if best['clipped']:
            raise ValueError('Every factory render clipped. Lower the score strengths.')
        for name,options in proposals(initial['base']):
            # Mono gives no placement evidence. Keep the factory perspective.
            if not stereo and name in ('mic','room'):
                continue
            best = stage(name,[(initial['base'],best['controls']|option) for option in options])
    return initial,best,trials,ref


def export(renderer,output,selected,name):
    with tempfile.TemporaryDirectory() as tmp:
        prefs = Path(tmp)/'patch.ini'
        args = [renderer,'--write-preset',selected['base'],name,prefs]
        for label,v in selected['controls'].items():
            args.extend([label,str(v)])
        subprocess.run(args,check=True)
        row = next(line for line in prefs.read_bytes().splitlines() if line.startswith(b'instrument.custom='))
        (output/'preset.ini').write_bytes(row+b'\n')


def run(args):
    if not args.renderer.is_file():
        raise FileNotFoundError('Build stroke_performance_bench or specify --renderer')
    x = read_audio(args.source,args.start,args.duration)
    x = x[:len(x)//480*480]
    if len(x)<RATE or not np.all(np.isfinite(x)) or np.max(abs(x))<1e-5:
        raise ValueError('Select at least one second of audible audio.')
    if x.shape[1]==1:
        x = np.repeat(x,2,axis=1)
    out = args.output
    out.mkdir(parents=True,exist_ok=False)
    if args.score:
        score = np.loadtxt(args.score,ndmin=2)
    else:
        print('Estimating the score...',flush=True)
        bank = render_bank(args.renderer,args.transcriber)
        reconstruct(x,args.renderer,args.transcriber,bank,out/'transcription',
                    source=args.source.name,start=args.start)
        del bank
        score = np.loadtxt(out/'transcription/selected.txt',ndmin=2)
    if (score.shape[1]!=4 or not np.isfinite(score).all() or np.any(score[:,0]<0)
            or np.any(score[:,1]<=score[:,0]) or np.any(score[:,0]>=len(x)/RATE)
            or np.any(score[:,2:]<=0) or np.any(score[:,3]>1)):
        raise ValueError('Expected clip-relative start, lift, Hz, strength per line.')
    np.savetxt(out/'score.txt',score,fmt='%.6f')
    with tempfile.TemporaryDirectory(dir=out) as tmp:
        # Keep previews in a temporary workspace until the notebook is assembled.
        work = Path(tmp)
        (work/'score.txt').write_bytes((out/'score.txt').read_bytes())
        initial,best,trials,ref = fit(x,score,args.renderer,work,args.workers,args.base or BASES)
        export(args.renderer,out,best,args.name)
        report = dict(source=args.source.name,start=args.start,duration=len(x)/RATE,
                      stereo_evidence=bool(np.std(x[:,0]-x[:,1])>1e-5*np.std(x)),
                      transcriber=None if args.score else args.transcriber,
                      score=str(args.score) if args.score else 'automatic',name=args.name,
                      baseline=initial['index'],selected=best['index'],trials=trials)
        (out/'report.json').write_text(json.dumps(report,indent=2,allow_nan=False))
        finish(x,score,ref,work,out,report)
        expected = np.load(work/f"{best['index']}.npy")
    subprocess.run([args.renderer,'--preset-score',out/'score.txt',out/'preset.ini',
                    out/'project',str(len(x)/RATE)],check=True)
    actual = read_audio(out/'project.wav',0,len(x)/RATE)
    # The score exporter can omit trailing digital silence.
    actual = np.pad(actual,((0,len(x)-len(actual)),(0,0)))
    error = float(np.max(abs(expected-actual)))
    if error>3/32768:
        raise ValueError(f'Export differs from fitted preview by {error:.6f}')
    report['project_max_error'] = error
    (out/'report.json').write_text(json.dumps(report,indent=2,allow_nan=False))


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('source',type=Path)
    p.add_argument('--output',required=True,type=Path)
    p.add_argument('--renderer',type=Path,default=Path('build/Release/stroke_performance_bench.exe'))
    p.add_argument('--score',type=Path,help='Optional fixed four-column score in Hz')
    p.add_argument('--start',type=float,default=0)
    p.add_argument('--duration',type=float,default=10)
    p.add_argument('--name',default='Key study')
    p.add_argument('--workers',type=int,choices=[1,2,3,4],default=2)
    p.add_argument('--base',action='append',choices=BASES,help='Limit the search to these factory voices (repeatable)')
    p.add_argument('--transcriber',default='C3 Close',choices=BASES)
    args = p.parse_args()
    if not (1<=args.duration<=10 and args.start>=0 and 0<len(args.name.encode())<=63
            and args.name.strip() and '#' not in args.name and args.name not in BASES
            and not any(c in args.name for c in '\r\n\0')):
        p.error('Use 1-10 s, a nonnegative start and a single-line name of up to 63 bytes.')
    run(args)


def shortlist(trials, initial, best):
    """Keep the factory baseline, winner and contrasting alternatives."""
    picks = [initial]
    if best!=initial:
        picks.append(best)
    ordered = sorted((t for t in trials if not t['clipped']),key=lambda t:t['metrics']['loss'])
    seen = {t['stage'] for t in picks}
    for trial in ordered:
        if trial['stage'] not in seen:
            picks.append(trial)
            seen.add(trial['stage'])
    for trial in ordered:
        if trial not in picks:
            picks.append(trial)
    if len(picks)<6:
        raise ValueError('Too few clean renders. Reduce score pressure and retry.')
    return picks[:6]


def summary(report, out):
    """Flag tradeoffs even when the aggregate cost improves."""
    base,fit = (report['trials'][report[k]] for k in ('baseline','selected'))
    lines = ['# Keyed preset comparison','',
             f"Factory voice **{base['base']}**. Selected trial {fit['index']}.",
             'All comparisons share the same stroke score. Lower errors are better.',
             '', '| Error | Factory | Selected | Change |','|---|---:|---:|---:|']
    def row(label,a,b):
        lines.append(f'| {label} | {a:.4f} | {b:.4f} | {b-a:+.4f} |')
    for key,value in base['metrics'].items():
        if key!='bias_db' and (key!='side_db' or report['stereo_evidence']):
            row(key,value,fit['metrics'][key])
    for i,(a,b) in enumerate(zip(base['segments'],fit['segments'])):
        row(f"{2*i} to {min(2*i+2,report['duration'])} s",a,b)
    if not report['stereo_evidence']:
        lines.extend(['','Mono input. The factory microphone and room settings were retained.'])
    lines.extend(['','## Largest attack differences','',
                  'Positive means louder than the reference. Check the indicated frequency and time in after.png before changing the instrument. Other notes can share these bins.',''])
    attacks = np.loadtxt(out/'after-attacks.csv',delimiter=',',skiprows=1,ndmin=2)
    # Rank large mismatches only when the target contains that component.
    candidates = []
    for i,entry in enumerate(attacks):
        for j,value in enumerate(entry[4:]):
            if np.isfinite(value) and report['attack_support'][i][j]:
                candidates.append((abs(value),entry[0],entry[2],j+1,value))
    for _,t,hz,n,value in sorted(candidates,reverse=True)[:8]:
        lines.append(f'- {t:.3f} s, key at {hz:.1f} Hz, partial {n} near {n*hz:.1f} Hz, {value:+.1f} dB')
    lines.extend(['','Review the original and fitted renders in [the notebook](review.html). Check [before](before.png) and [after](after.png) for timing errors. Orange indicates missing energy and blue excess energy.'])
    (out/'summary.md').write_text('\n'.join(lines)+'\n',encoding='utf8')


def finish(x,score,ref,work,out,report):
    from c3_seat import describe
    from listening_review import write_review
    trials = report['trials']
    initial,best = (trials[report[k]] for k in ('baseline','selected'))
    def audio(t):
        return np.load(work/f"{t['index']}.npy")
    for name,t in [('before',initial),('after',best)]:
        y = audio(t)
        difference(x,y,out/(name+'.png'))
        _,hits,envelope = evaluate(ref,measurements(y,score),score)
        np.savetxt(out/(name+'-attacks.csv'),np.column_stack([score,hits]),delimiter=',',
                   header='start,lift,hz,pressure,fundamental_db,second_db,third_db',comments='',fmt='%.6f')
        np.savetxt(out/(name+'-levels.csv'),np.column_stack([np.arange(len(envelope))*.05,envelope]),
                   delimiter=',',header='start,level_difference_db',comments='',fmt='%.4f')
    with (out/'segments.csv').open('w',newline='') as f:
        writer = csv.writer(f)
        writer.writerow(['start','end','factory_error','fitted_error','change'])
        for i,(a,b) in enumerate(zip(initial['segments'],best['segments'])):
            writer.writerow([2*i,min(2*i+2,len(x)/RATE),a,b,b-a])
    report['attack_support'] = (ref[3]>-45).tolist()
    summary(report,out)
    picks = shortlist(trials,initial,best)
    names = ['Recording']
    descriptions = [f"{report['source']} from {report['start']} seconds"]
    for trial in picks:
        label = 'Factory' if trial==initial else trial['stage'].capitalize()
        if trial==best:
            label = 'Selected' if best!=initial else 'Factory win'
        names.append(f"{label} {trial['index']}")
        settings = ', '.join(f'{k} {v}' for k,v in trial['controls'].items())
        descriptions.append(trial['base']+' / '+(settings or 'factory controls'))
    # The same LUFS target applies to all clips, including quieter presets.
    clips = [x]+[audio(t) for t in picks]
    clips = [c/max(1.,float(np.max(abs(c)))/.99) for c in clips]
    for level in (-20,-26,-32,-38):
        try:
            takes = [describe(c,level) for c in clips]
            break
        except ValueError as exc:
            if 'headroom' not in str(exc) or level==-38:
                raise
    title = report['name']+' | '+report['source']
    test = dict(title=report['name'],names=names,descriptions=descriptions,takes=takes)
    write_review(out,[test],duration=len(x)//480,title=title,level=level)
    print('Selected',best['base'],best['controls'],flush=True)


if __name__=='__main__':
    main()
