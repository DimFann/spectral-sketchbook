"""Create a local, synchronized three-way listening test for the C3 passage."""
import base64
from pathlib import Path
import wave
import argparse

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--midrange', action='store_true', help='Compare the second and third Studio Grand revisions.')
midrange = parser.parse_args().midrange
folder = Path('test_samples')
tracks = []
versions = ['studio-grand-v2', 'studio-grand-v3'] if midrange else ['studio-grand', 'studio-grand-v2']
for name in ['reference-10s', *versions]:
    path = folder / f'yamaca-c3-{name}.wav'
    with wave.open(str(path)) as w:
        if (w.getframerate(), w.getnframes(), w.getnchannels()) != (48000, 480000, 2):
            raise ValueError(f'Expected ten seconds of 48 kHz stereo in {path}')
    tracks.append(base64.b64encode(path.read_bytes()).decode('ascii'))

html = """<!doctype html>
<meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>Studio Grand listening test</title>
<style>
body{margin:10vh auto;padding:0 5vw;max-width:810px;background:#0c1222;color:#f7f2ea;font:17px/1.5 system-ui}
h1{letter-spacing:-.04em;margin:0} p,small{color:#b5c2da}
section{display:flex;flex-wrap:wrap;gap:10px;margin:12px 0 30px}
button{cursor:pointer;border:1px solid #44516c;border-radius:9px;background:#19243b;color:inherit;padding:14px;font:inherit;flex:auto}
button:hover{border-color:#ffc785}button[aria-pressed=true],#play{background:#ffd28b;color:#131e35}
#play{width:130px}output{padding:16px;font-variant-numeric:tabular-nums}
progress{display:block;width:100%;accent-color:#ffc785;height:12px;margin:18px 0}
</style>
<small>SPECTRAL SKETCHBOOK &nbsp; / &nbsp; INSTRUMENT MODE</small>
<h1>Studio Grand listening test</h1>
<p>Switch sounds as the passage plays. All three clips share a clock and loop together. Levels are unchanged.</p>
<small>Sound</small>
<section id="sounds"><button>1 &nbsp; Yamaha C3</button><button>2 &nbsp; Earlier</button><button>3 &nbsp; Revised</button></section>
<small>Loop</small>
<section id="loops"><button>Full 10 s</button><button>Opening</button><button>High notes</button><button>Chords</button></section>
<progress max="10" value="0"></progress>
<button id="play">Play</button><output id="time">0.00 s</output>
<script>
const data=TRACKS;
const soundButtons=[...document.querySelectorAll('#sounds button')];
const loopButtons=[...document.querySelectorAll('#loops button')];
const play=document.querySelector('#play'), clock=document.querySelector('#time');
const ranges=[[0,10],[0,1.8],[1.8,4.7],[5.5,8.5]];
let context, buffers, gains=[], sources=[], selected=2, start=0, end=10, origin=0;
function mark(buttons,i){buttons.forEach((b,j)=>b.setAttribute('aria-pressed',i===j))}
function choose(i){
  selected=i; mark(soundButtons,i);
  gains.forEach((g,j)=>g.gain.setTargetAtTime(i===j?1:0,context.currentTime,.005));
}
function stop(){
  sources.forEach(s=>s.stop()); sources=[]; gains=[]; play.textContent='Play';
}
function begin(){
  stop(); origin=context.currentTime+.04;
  buffers.forEach((buffer,j)=>{
    const source=context.createBufferSource(), gain=context.createGain();
    source.buffer=buffer; source.loop=true; source.loopStart=start; source.loopEnd=end;
    gain.gain.value=j===selected?1:0;
    source.connect(gain).connect(context.destination); source.start(origin,start);
    sources.push(source); gains.push(gain);
  });
  play.textContent='Stop';
}
play.onclick=async()=>{
  if(sources.length) return stop();
  play.disabled=true;
  try{
    context ??= new AudioContext();
    await context.resume();
    buffers ??= await Promise.all(data.map(b=>context.decodeAudioData(Uint8Array.from(atob(b),c=>c.charCodeAt(0)).buffer)));
    begin();
  } catch(e){stop(); alert(e.message)}
  finally{play.disabled=false}
};
soundButtons.forEach((b,i)=>b.onclick=()=>choose(i));
loopButtons.forEach((b,i)=>b.onclick=()=>{
  mark(loopButtons,i); [start,end]=ranges[i]; if(sources.length) begin();
});
document.onkeydown=e=>{if(['1','2','3'].includes(e.key))choose(+e.key-1)};
choose(2); mark(loopButtons,0);
setInterval(()=>{
  const t=start+(sources.length?Math.max(0,context.currentTime-origin)%(end-start):0);
  document.querySelector('progress').value=t; clock.textContent=t.toFixed(2)+' s';
},40);
</script>"""
filename = 'c3-listen.html'
if midrange:
    filename = 'c3-midrange.html'
    html = html.replace('Earlier', 'Studio Grand v2').replace('Revised', 'Studio Grand v3')
    html = html.replace('High notes', 'Midrange').replace('[1.8,4.7]', '[0.7,3.6]')
(folder / filename).write_text(html.replace('TRACKS', repr(tracks)), encoding='utf8')
