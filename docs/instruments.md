# Instrument mode (WIP)

Choose **Mode > Instrument (WIP)**. The Brush panel becomes Instrument and its **Instrument (WIP)** dropdown selects a synthesized sound. One gesture is one voice: horizontal position sets time, vertical position sets pitch, and pressure sets strength. Sustained voices follow the gesture's timeline extent, then release; drums and struck sounds trigger once at the earliest timeline point, then decay. Every instrument selector and parameter has a tooltip explaining its effect in plain language. Brush shape/eraser, Size, Hardness, Erase and pressure controls also explain their Instrument-mode behavior. Hover the preset names for a description. The waveform/pan barrel itself continues to have no tooltips; its labels and readout remain the guide.

## Sound families

| Instrument | Useful controls | Character |
| --- | --- | --- |
| Bass | Brightness, Attack, Release, Drive | Held sub/synth bass; the barrel chooses smooth sine through richer waves. |
| Kick | Brightness, Decay, Punch, Click, Drive | Bass-drum impact and pitch drop; long decay gives an 808-like tail. |
| Pluck | Brightness, Decay, Drive | A picked synth note with a quickly darkening tail. |
| Closed Hat | Brightness, Decay, Metal | A short high-frequency noise/metallic tick. |
| Open Hat | Brightness, Decay, Metal | A longer sizzling hat; independent hits, without automatic choking. |
| Snare | Brightness, Decay, Noise, Punch | Pitched body mixed with a filtered noisy rattle. |
| Clap | Brightness, Decay, Spread | Three rapid noise bursts followed by a decaying tail. |
| Tom | Brightness, Decay, Punch, Drive | Round pitched drum with a smaller downward pitch sweep. |
| Lead | Brightness, Attack, Release, Detune, Vibrato, Drive | A held synth melody sound. |
| Pad | Brightness, Attack, Release, Detune | A soft swelling synth texture. |
| Bell | Brightness, Decay, Overtones | A struck sound ranging from tuned to uneven metallic partials. |
| Electric Piano | Brightness, Decay, Bell amount, Drive | Rounded body and brighter tine-like attack. |
| Wind | Brightness, Attack, Release, Reed, Breath, Vibrato | Flute-, clarinet-, and sax-like variations. |
| Brass | Brightness, Attack, Release, Bite, Breath, Vibrato | Horn-, trombone-, and trumpet-like variations. |
| Noise / FX | Brightness, Attack, Release, Noise mix, Noise color | Wind, hiss, and tonal/noise textures. |

Wind and brass are adjustable synthesized approximations, not sampled acoustic instruments or full physical models. The WIP label reflects that the palette and voicing are still being refined.

## Starting points

Use these as approximate settings, then draw at the desired note and adjust by ear:

| Sound | Starting settings |
| --- | --- |
| Tight kick | Decay 0.2 s, Punch 0.7, Click 0.2; draw the body around 50-70 Hz. |
| Long 808-like bass hit | Kick with Decay 1.5 s, Punch 0.3, Click 0.05, Drive 0.1. |
| Closed/open hats | Closed Hat around 0.09 s; Open Hat around 0.65 s. Increase Metal for ring and Brightness for sharper hiss. Height transposes the metallic tones and the broadband noise together. |
| Snare | Noise 0.75, Decay 0.25 s; body pitch around 180-250 Hz. |
| Tight/wide clap | Spread around 0.006 s for tight bursts, 0.02 s for a wider flam. |
| Flute-like wind | Reed 0, Breath 0.08, Brightness 0.4, Attack 0.04 s. |
| Clarinet-like wind | Reed 0.5, Breath 0.08, Brightness 0.45, Attack 0.025 s. |
| Sax-like wind | Reed 0.9, Breath 0.3, Brightness 0.7, Attack 0.03 s. |
| Horn-like brass | Bite 0.1, Brightness 0.35, Attack 0.12 s. |
| Trombone-like brass | Bite 0.5, Brightness 0.55, Attack 0.07 s. |
| Trumpet-like brass | Bite 0.9, Brightness 0.85, Attack 0.015 s. |

## Drawing and sound controls

Selecting a preset loads useful control defaults and a default waveform while retaining the current pan. The barrel always controls the tonal component and stereo balance. Hats, snare, clap, wind and brass also use generated noise or additional partials, so waveform changes can be more subtle. Noise / FX at Noise mix 1 is entirely noise; its waveform control becomes audible as Noise mix is reduced. These roles are explained in the parameter tooltips.

Brightness removes or admits high frequencies. Attack is the rise time; Release is the fade after a sustained note's endpoint. Decay is the approximate time for a triggered hit to become nearly silent. Punch changes the initial pitch sweep, not overall volume. Drive adds soft saturation. Detune spreads two oscillators up to 25 cents either side of the drawn pitch; Vibrato adds a fading-in 5.5 Hz pitch wobble up to 35 cents deep (100 cents is a semitone). Time controls use seconds of audio on the timeline, independent of pen drawing speed.

Drawing height also transposes the dominant noise bands in hats, snare, clap and Noise / FX, and the breath component in wind/brass. Hats follow octave moves without the earlier broad low/high tuning clamps. A4 (440 Hz) is the reference tuning for hats, clap, wind/brass breath and Noise / FX; snare noise uses a 180 Hz body reference. These sounds occupy a band of frequencies rather than one pure tone. Upper components are limited by the audio sample rate.

Noise is generated deterministically for each gesture. Enabling Randomize Phase gives new strokes a different stable phase/noise pattern; it never changes existing strokes. Repeated pointer events do not retrigger or stack a voice. Every exposed instrument setting is saved as a brush preference. Preset IDs 0/1/2 remain Bass/Kick/Pluck for older preferences. Projects retain complete per-gesture sound settings and seeds; generated audio is reconstructed rather than stored. Mode conversion continues to retain stereo audio and the existing warning.

Instrument strokes save their canonical path and sound recipe. Generated PCM and spectral erase masks are runtime caches only. The current UI does not yet expose editing an earlier gesture's individual sound parameters. Settings affect new strokes; use Undo and redraw to change an earlier voice. Size/Hardness shape spectral erasing, not pitch spread. The original Notes and Spectrum drawing modes retain their separate behavior.
