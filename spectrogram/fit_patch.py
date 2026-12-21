"""Compare preset controls on a fixed score, with no pitch or timing changes."""
import argparse
from pathlib import Path
import subprocess
import tempfile
import wave

import numpy as np
from scope import RATE, read_audio, render


def features(audio):
    if len(audio)<4800:
        raise ValueError('Select at least 100 ms of source audio')
    # Match RMS before computing paired spectra. Retain both channels.
    rms = np.sqrt(np.mean(audio**2))
    if rms < 1e-7:
        raise ValueError('No signal to compare')
    frames = np.lib.stride_tricks.sliding_window_view(audio/rms,4800,axis=0)[::480]
    mag = abs(np.fft.rfft(frames*np.hanning(4800),9600))[:,:,:801]
    mono = np.sqrt((mag**2).mean(axis=1))
    bands = [(5,25),(25,50),(50,100),(100,200),(200,400),(400,800)]
    levels = np.array([10*np.log10(np.maximum(1e-12,(mag[:,:,lo:hi]**2).sum(axis=(0,2))))
                       for lo,hi in bands])
    return mono, levels


def compare(ref, candidate):
    a, left = ref
    b, right = candidate
    diff = right-left
    error = np.sqrt(np.sum((a-b)**2)/np.sum(a**2))
    balance = np.abs(diff[:,1]-diff[:,0]).mean()
    bias = diff.mean(axis=1)
    # Compare texture in the audible parts of the spectrum.
    floor = a.max()*10**(-50/20)
    texture = np.abs(20*np.log10((a+floor)/(b+floor))).mean()
    return np.array([error,texture,balance,*bias])


def probe(bench,score,preset,seconds,controls):
    with tempfile.TemporaryDirectory() as folder:
        target = Path(folder)/'preview.f32'
        cmd = [bench,'--preview-score',score,preset,target,str(seconds)]
        for name,value in controls.items():
            cmd.extend([name,str(value)])
        subprocess.run(cmd,check=True)
        return np.fromfile(target,'<f4').reshape(-1,2)


def difference(reference, candidate, output):
    """Give Spectrogram an aligned, RMS-matched pair with common peak protection."""
    output = Path(output).with_suffix('.png')
    if output.exists() or output.with_suffix('.json').exists():
        raise FileExistsError('Choose a new PNG and JSON output name')
    candidate = candidate * np.sqrt(np.mean(reference**2)/np.mean(candidate**2))
    peak = max(1.,abs(reference).max(),abs(candidate).max())
    with tempfile.TemporaryDirectory() as folder:
        paths = []
        for name, audio in [('reference',reference),('matched-preset',candidate)]:
            path = Path(folder)/(name+'.wav')
            with wave.open(str(path),'wb') as wav:
                wav.setparams((audio.shape[1],2,RATE,0,'NONE',''))
                wav.writeframes(np.rint(audio*32767/peak).astype('<i2').tobytes())
            paths.append(path)
        render(paths,output,duration=len(reference)/RATE,window=4096,low=25,high=4000,diff=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('reference')
    parser.add_argument('score')
    parser.add_argument('preset')
    parser.add_argument('--diff',metavar='PNG',help='Save the final RMS-matched comparison as PNG and JSON')
    parser.add_argument('--bench',default='build/Release/stroke_performance_bench.exe')
    parser.add_argument('--duration',type=float,default=2)
    parser.add_argument('--start',type=float,default=0)
    parser.add_argument('--set',nargs=2,action='append',default=[],metavar=('LABEL','VALUE'))
    args = parser.parse_args()
    if not .1<=args.duration<=30 or args.start<0:
        parser.error('Choose a nonnegative start and 0.1 to 30 seconds')
    x = read_audio(args.reference,args.start,args.duration)
    ref = features(x)
    print('error,texture_dB,balance_dB,25-125,125-250,250-500,500-1000,1000-2000,2000-4000')
    for controls in ([{},dict(args.set)] if args.set else [{}]):
        y = probe(args.bench,args.score,args.preset,len(x)/RATE,controls)
        print(','.join(f'{n:.4f}' for n in compare(ref,features(y))))
    if args.diff:
        difference(x,y,args.diff)
