"""Recreate the score-page and 10 s WAVs with FFmpeg. Verify against a single uninterrupted decode."""
import csv
import json
from pathlib import Path
import subprocess
import tempfile
import wave

ROOT = Path(__file__).resolve().parent
RATE = 48000

def main():
    pages = list(csv.DictReader((ROOT/'pages.csv').open()))
    clips = json.loads((ROOT/'annotations.json').read_text())
    (ROOT/'pages').mkdir(exist_ok=True)
    (ROOT/'clips').mkdir(exist_ok=True)
    ff = ['ffmpeg', '-nostdin', '-v', 'error', '-y']
    with tempfile.TemporaryDirectory() as temp:
        src = Path(temp)/'uninterrupted.wav'
        subprocess.run(ff+['-i',next(ROOT.glob('*.mp3')),'-map','0:a:0','-c:a','pcm_s16le',src],check=True)
        with wave.open(str(src)) as w:
            assert (w.getframerate(),w.getnchannels(),w.getsampwidth())==(RATE,2,2)
            total=w.getnframes()
            def split(start,end,path):
                subprocess.run(ff+['-i',src,'-af',f'atrim=start_sample={start}:end_sample={end},asetpts=PTS-STARTPTS',
                                   '-c:a','pcm_s16le',path],check=True)
                with wave.open(str(path)) as v:
                    assert v.getnframes()==end-start
                    w.setpos(start)
                    assert w.readframes(end-start)==v.readframes(end-start)
            cuts=[round(float(p['cut_s'])*RATE) for p in pages]+[total]
            assert cuts[0]==0 and all(a<b for a,b in zip(cuts,cuts[1:]))
            for p,a,b in zip(pages,cuts,cuts[1:]):
                split(a,b,ROOT/'pages'/f"pdf-{int(p['pdf_page']):02d}.wav")
            print('Contiguous page split verified against',total,'stereo samples per channel.')
            for c in clips:
                a=round(c['start_s']*RATE)
                assert c['duration_s']==10
                assert all(0<=n['onset_ms']<10000 and 21<=n['midi']<=108 for n in c['notes'])
                split(a,a+10*RATE,ROOT/'clips'/(c['id']+'.wav'))
                with (ROOT/'clips'/(c['id']+'.csv')).open('w',newline='') as out:
                    table=csv.DictWriter(out,fieldnames=c['notes'][0].keys())
                    table.writeheader()
                    table.writerows(c['notes'])
            print(len(clips),'verified ten-second clips')

if __name__=='__main__':
    main()
