# Instrument mode

Choose **Mode > Instrument**, then choose **Type** and **Preset** in the docked Instrument panel. Try **Keys > Concert Grand**, **Keys > Pipe Organ** and **Keys > Harpsichord** with the same stroke. The piano rings and damps, the organ holds, and the harpsichord starts with a short pluck. The waveform and pan barrel remains in its own panel.

- Use the arrows to step through a family. **Audition** plays a short example through the playback device with the current waveform, pan and volume. It leaves the timeline, export and undo history alone.
- **Pin** puts a preset at the top of every preset menu. **Save as** stores a named copy of the current sound and waveform in local preferences. Pan stays independent. Returning to a type during a session recalls its last adjustments.
- An asterisk marks changes. **Reset** restores the selected sound and waveform. Double-click a slider to restore its saved value or Ctrl-click to enter a number. Expand **Fine controls** on more complex voices.
- Each gesture starts one voice. Height controls pitch. **Hold** follows the horizontal duration and releases at the end. **1 hit** starts at the earliest point and decays. Enable pressure for dynamics. All **1 hit** sounds, acoustic piano and picked strings use the strongest pressure reached anywhere in the stroke for the whole strike. A firmer press can bring up a soft start, and lifting the pen keeps that strength. Other held sounds, including organ, bowed strings, brass and pads, follow pressure throughout the stroke. Turn off pressure to draw at full strength.
- On the new modeled voices, **Barrel mix** blends the modeled sound with the selected waveform. Set it to zero for the model alone or one for the barrel oscillator through the voice envelope and filter. **Expression** changes the effect of light pressure on harmonic color where available.

## Room and recording

Open **Room and recording** in Instrument mode. These controls are available across the instrument families. They affect auditions and new strokes. To change an existing sound, replace its stroke sound or replay its score. **Save as** stores the recording setup with the instrument. **Reset recording** restores only this section of the selected preset.

- **Mic side** blends in a perspective from the bass end at -1 or the treble end at +1. Zero bypasses placement. The first pitch sets the position for the whole gesture, including glides. The model maps the pitches from A0 to C8 along a 1.22 m source. This is a creative approximation for instruments without a keyboard.
- **Distance** is measured from the near end in meters. Greater distance softens the attack and decreases separation. **Mic width** spreads positions around the barrel pan. The barrel remains the master pan, including at hard left and right. On grand pianos the perspective also adjusts soundboard resonance and reflection width.
- **Room mix** adds a pair of damped, cross-fed reflections after the instrument voice. At zero, only the preset's own sound remains. **Room size** sets the spacing of the reflections, **Damping** controls high-frequency loss and decay, and **Room width** sets the added stereo spread. Higher mix can raise peaks and a large room can extend the tail. Room width at zero centers only the new reflections.
- Try **Keys > Treble End Grand** for the original take 6 and **Keys > C3 Study** for the retuned version. The [recording and tuning guide](instrument-recording-tuning.md) includes listening comparisons, measurements and a workflow for other instruments.

Stroke lists preserve gesture times, pitches and strengths. They omit recording settings, so use the same preset when replaying one. A project preserves the resolved sound of each stroke. Added room reflections require a build with room support.

## Grand piano

**Keys > Steinway B** uses the same editable modal grand engine as C3 Close. It has a softer hammer, a shorter natural decay and wider reflections. For a ringing chord, extend the stroke or increase Pedal. The [Model B listening study](steinway-b-study.md) explains how it was fitted.

Try **Keys > Studio Grand** for a clear, focused attack. **Concert Grand** has a longer, fuller sound. **Warm Grand** uses softer hammers and a little pedal. **Bright Grand** emphasizes the strike, while **Intimate Grand** narrows the stereo field. **Unison Grand** retains the preceding bass and hammer response. **Stage Grand** keeps the previous steady midrange. **Bridge Grand** preserves the earlier short damper response. **Room Grand** preserves the earlier room response and linear release. **Dry Grand** retains the first multi-string grand. **Classic Piano** retains the original simpler piano. To hear the revised sound after an upgrade, explicitly select Concert Grand or Studio Grand. Existing strokes stay on their recorded engine.

**Hammer** changes both the contact noise and the upper partials. **Resonance** blends in the soundboard. **Pedal** lifts the dampers for this gesture, extending the release by up to three seconds and adding sympathetic ringing at related pitches. In Fine controls, use **Sustain** for held-string decay, **Unison** for the spread between strings and **Stereo width** for the body reflections. With the microphone and additional room disabled, minimum width is mono. The barrel still sets pan and blends in its oscillator through **Barrel mix**.

The current grand splits treble notes into a quick attack and a longer ringing component. Above 800 Hz the release gradually extends to twice the slider value at 1600 Hz. Pedal time is added separately. Firm strokes on the lower and middle keys bring out higher partials. Reduce **Hammer** to soften these or **Resonance** to reduce the body and room sound. In the lower and middle registers the offset strings decay more slowly and the soundboard spreads some energy around the played frequencies during sustain. Lower **Unison** to reduce beating or **Resonance** to reduce this spread. The added string motion falls away for notes beginning at 1200 Hz and above. Low keys now excite more upper partials, and the hammer transmits a short impulse into the body even on treble notes. **Resonance** controls its strength. See the [difference maps](c3-evaluation-v4.md) for the same gestures and controls.

### Comparing the texture

The revised grand varies the hammer spectrum across the keyboard and briefly settles in pitch after the strike. Unequal string decay keeps the lower modes audible as a note rings. A seeded, filtered excitation drives the soundboard and decays with the note. Four cross-fed, damped reflection paths spread energy in time and stereo. Lower **Resonance** for less of the body response and diffuse texture. Lower **Hammer** for less edge. The reference WAV is used only for acoustic measurements.

At key-up the new grand damps upper modes faster, varies the losses between strings and spreads a little of the delayed string energy into nearby frequencies. The reflections ring through the end of the release and taper smoothly. These changes affect playback and the resulting spectrogram.

The following measurements predate the new release model. The [listening fixture](testing.md#reference-texture-comparison) uses seven gestures repeated with identical timing and pressure for each model. In a comparison against the opening of the Yamaha C3 recording, the body of the original grand faded especially quickly. The figures below measure the change in RMS level between 0.1-1.4 s and 2.5-3.1 s of each section in the 90-720 Hz band. A fifth-order Butterworth bandpass was applied to the mono sum.

| Sound | Body level change | Median 90-600 Hz bin relative to total frame power |
| --- | ---: | ---: |
| C3 recording | -7.5 dB | -35.8 dB |
| Dry Grand | -19.1 dB | -55.7 dB |
| Concert Grand | -8.3 dB | -45.2 dB |
| Studio Grand | -8.5 dB | -46.5 dB |

The bin measurement uses the median over frames from 0.1-3.7 s with an 8,192-sample Hann window and 960-sample hop at 48 kHz. It describes how much quieter the typical bin is than the whole frame. It includes harmonics, reflection tails, pitch movement, and recording noise. It does not isolate those causes. The recording has different playing dynamics, note timings and room acoustics. The synthesized comparison brings the low-mid decay closer while retaining less energy between peaks. This is a tuning reference, not a claim of matching a particular instrument.

## Playing a list with one preset

Select **Keys > Studio Grand**, click **Reset** and center pan. Open **Stroke list...** and paste the contents of `test_samples/yamaca-c3-studio-grand.txt` if available, or try **Example**. Each line becomes an editable stroke with the same controls, waveform and pan and a fixed phase seed. Use start and end in seconds, pitch in Hz or a note name, and strength above zero through 1.

```text
0 1.25 C3 0.55
0.15 1.1 G3 0.48
0.3 1.4 329.63 0.62
```

Overlap rows for chords. **Add strokes** keeps the existing layer contents. To try a different preset on a passage, choose it, click **Read layer**, then check **Replace all current layer contents** and click **Replace layer**. The worker builds the batch in the background. Escape cancels it and Undo restores the previous layer after completion.

**Read layer** extracts timing, pitch and strength from up to 1,000 straight, constant-strength instrument strokes. Curves and complex edits cannot be listed. Replacement resets individual sounds, pan and phase and restores full releases even on a trimmed ending. Notes including tails must fit within 120 seconds.

## Changing a recorded sound

Select the desired preset, controls and barrel position. Click **Apply sound to stroke...** below the sliders and choose an original gesture by its starting time, pitch and engine. The newest strokes appear first. The worker rebuilds the layer from its recipes, retaining the selected path, strength, seed and clip bounds. Later edits are replayed. Use Undo to restore the earlier sound. Press Escape during a rebuild to cancel.

The list follows original gestures on the current layer's main history. Times and pitches precede subsequent timeline and spectral edits. Pasted copies have their own source branches and remain independent. A longer replacement release can be cut off by existing clip bounds.

## Preset families

There are 116 factory sounds in 18 families. They are synthesized approximations. Several families share a synthesis engine and the available controls follow that engine.

| Families | Sounds to try |
| --- | --- |
| Keys | Concert Grand, Felt Piano, Electric Piano, Pipe Organ, Harpsichord |
| Guitar, Bass, Strings | Nylon Acoustic, Picked Bass, Cello, Pizzicato |
| Woodwind, Brass | Flute, Clarinet, Tenor Sax, Trumpet, French Horn |
| Bell, Mallet | Church Bell, Music Box, Marimba, Vibraphone |
| Kick, Snare, Tom | Deep 808, Rimshot, Floor Tom |
| Hi-Hat, Cymbal, Percussion | Tight Closed, Half Open, Ride, Wide Clap |
| Synth Lead, Synth Pad, Pluck, Noise / FX | FM Lead, Warm Analog, Glass Pluck, Riser |

Open and closed hats are independent hits. Draw lower for a floor tom or bass and higher for a piccolo. Preset names describe timbre and leave pitch under canvas control.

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

Noise is generated deterministically for each gesture. Enabling Randomize Phase gives new strokes a different stable phase/noise pattern; it never changes existing strokes. Repeated pointer events do not retrigger or stack a voice. Every exposed instrument setting is saved as a brush preference. Engine IDs 0/1/2 remain Bass/Kick/Pluck for older preferences. Projects retain complete per-gesture sound settings and seeds; generated audio is reconstructed rather than stored. Mode conversion continues to retain stereo audio and the existing warning.

Instrument strokes save their canonical path and sound recipe. Generated PCM and spectral erase masks are runtime caches only. Changing the brush affects new gestures unless you explicitly apply it to a recorded stroke. Size/Hardness shape spectral erasing, not pitch spread. The original Notes and Spectrum drawing modes retain their separate behavior.
