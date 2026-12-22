import csv, json, re
from pathlib import Path
import numpy as np
from scipy.ndimage import maximum_filter1d
d=Path(__file__).resolve().parent
def midi(s):
 a,b,c=re.fullmatch(r'([A-G])([b#]?)([0-8])',s).groups()
 return (int(c)+1)*12+'C D EF G A B'.index(a)+{'b':-1,'':0,'#':1}[b]
r=np.load('build/ref.npy')[0]
peaks=np.where(r==maximum_filter1d(r,5,axis=0),r,0.)
def check(t,z,w=6):
 i=round(100*t)
 v=peaks[i-w:i+w+1,midi(z)-21]
 return int(i-w+v.argmax()),round(float(v.max()),2)
clips=[]
for l in (d/'score.txt').read_text().splitlines():
 if not l or l.startswith('#'):continue
 if l.startswith(':'):
  slug,start,title=l[1:].split(' ',2)
  clip=dict(id=slug,title=title,start_s=float(start),duration_s=10,notes=[])
  clips.append(clip)
  group=0
 elif l.startswith('@'):
  page,system,bar=map(int,l[1:].split('.'))
 else:
  s,*keys=l.split()
  group+=1
  for k in keys:
   t=float(s)
   guide={(240.89,'Eb5'):241.,(440.91,'G4'):440.99,(444.52,'Bb5'):444.60,(444.77,'Bb6'):445.,(558.97,'F#4'):559.15,(442.63,'Eb2'):442.69}.get((t,k),t)
   i,score=check(guide,k)
   quality='supported' if score>=.45 else 'review'
   if score<.45:i=round(100*guide)
   ms=i*10-round(1000*clip['start_s'])
   assert 0<=ms<10000
   clip['notes'].append(dict(onset_ms=ms,source_s=i/100,group=group,pitch=k,midi=midi(k),pdf=page,system=system,bar=bar,alignment=quality))
   if quality=='review': print(slug,t,k,score)
for c in clips:
 c['notes'].sort(key=lambda e:(e['onset_ms'],e['midi']))
 print(c['id'],len(c['notes']),len(set((e['midi'],e['onset_ms']) for e in c['notes'])))
(d/'annotations.json').write_text(json.dumps(clips,indent=2))
for line in csv.DictReader((d/'pages.csv').open()):
 print(line['pdf_page'],[check(float(line['anchor_s']),k,16) for k in line['cue'].split()])
