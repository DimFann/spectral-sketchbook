"""Compare attacks and spaces between them on a fixed piano stroke score."""
import numpy as np

from fit_patch import features, compare
from scope import RATE


def db(power):
    return 10*np.log10(np.maximum(power, 1e-10))


def measurements(x, score):
    """Normalize once per phrase. Retain the relative dynamics of every window."""
    spec = features(x)
    x = x/np.sqrt(np.mean(x*x))
    # Stereo energy and width per 50 ms, including very quiet windows.
    frames = x[:len(x)//2400*2400].reshape(-1,2400,2)
    power = np.mean(frames**2,axis=(1,2))
    side = np.mean(((frames[:,:,0]-frames[:,:,1])*.5)**2,axis=1)
    energy = db(power)
    width = np.clip(db(side)-db(power),-40,0)
    # Measure the fundamental and first two overtones separately. A matched
    # fundamental can still conceal a much too bright second harmonic.
    attacks = []
    for start,_,hz,_ in score:
        pos = round(start*RATE)
        y = x[pos:pos+5760]
        if len(y)<2880:
            attacks.append([np.nan]*3)
            continue
        ft = np.fft.rfft(y*np.hanning(len(y))[:,None],9600,axis=0)/len(y)
        z = np.mean(abs(ft)**2,axis=1)
        levels = []
        for f in (hz,2*hz,3*hz):
            center,rad = round(f/5),max(4,round(f*.012/5))
            levels.append(db(z[max(1,center-rad):center+rad+1].sum()) if f<8000 else np.nan)
        attacks.append(levels)
    # Track high-frequency definition separately from the 0-4 kHz comparison.
    high = np.fft.rfft(frames*np.hanning(2400)[None,:,None],axis=1)[:,200:400]
    return spec,energy,width,np.array(attacks),db(np.mean(abs(high)**2,axis=(1,2)))


def evaluate(reference, candidate, score, stereo=True):
    a,energy,width,peaks,air = reference
    b,other,side,hits,top = candidate
    error,texture,balance,*bias = compare(a,b)
    # Avoid rewarding additional energy in silence or overweighting noises.
    active = energy>-45
    quiet = energy<=np.percentile(energy,25)
    times = (np.arange(len(energy))+.5)*.05
    age = times[:,None]-score[:,0]
    early = ((age>=0)&(age<.12)).any(axis=1)
    def mae(delta, mask):
        values = delta[mask & np.isfinite(delta)]
        return float(np.minimum(abs(values),20).mean()) if values.size else 0.
    delta = hits-peaks
    audible = peaks>-45
    attack = mae(delta[:,0],audible[:,0])
    overtones = mae(delta[:,1:],audible[:,1:])
    dynamics = mae(other-energy,active)
    tails = mae(other-energy,(~early)&active)
    gaps = mae(other-energy,quiet)
    spatial = mae(side-width,active) if stereo else 0.
    air_error = mae(top-air,active&(air>-45))
    # Relative magnitude error plus bounded dB penalties. Spatial differences
    # are weak evidence of position, never a request to maximize width.
    loss = (error+.018*texture+.009*attack+.008*overtones+.008*dynamics+
            .006*tails+.004*gaps+.003*spatial+.003*air_error)
    stats = dict(loss=float(loss),error=float(error),texture_db=float(texture),
                 balance_db=float(balance),attack_db=attack,overtones_db=overtones,
                 dynamics_db=dynamics,between_db=tails,quiet_db=gaps,
                 side_db=spatial,air_db=air_error,bias_db=list(map(float,bias)))
    return stats,delta,other-energy


def passages(reference, candidate):
    """Use the whole-take normalization when reporting local regressions."""
    a,b = reference[0][0],candidate[0][0]
    rows = []
    for i in range(0,len(a),200):
        x,y = a[i:i+200],b[i:i+200]
        rows.append(float(np.linalg.norm(x-y)/max(1e-9,np.linalg.norm(x))))
    return rows
