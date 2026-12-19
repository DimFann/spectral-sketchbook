# Waveform, stereo position, and display colors

The Waveform panel has one contiguous rectangular pickable surface. Its four horizontal bands select pure **sine, triangle, square, and sawtooth**, from top to bottom. Thin horizontal lines separate the bands; the vertical center line separates left and right. Drag horizontally to set continuous stereo pan. A small zone around the center line snaps to exact center. Selecting a band never selects a waveform blend. The marker, waveform name, pan percentage, and two-cycle waveform plot provide cues independent of hue. In Spectrum mode only pan affects new strokes; waveform shape has no effect on FFT-bin painting.

**File > Settings > Color vision** offers:

| Setting | Left / center / right |
| --- | --- |
| Off (standard colors) | Red / purple / blue |
| Protanopia / protanomaly | Blue / neutral / amber |
| Deuteranopia / deuteranomaly | Blue / neutral / orange |
| Tritanopia / tritanomaly | Teal / neutral / rose |

Four luminance tiers distinguish waveform bands: sine is lightest and sawtooth darkest. Neutral gray in adapted palettes means exactly centered sound; the palette avoids black and white endpoints. These are adapted palettes, not simulations or a guarantee of equal perception for every viewer. The labels, center line, and numeric pan readout remain necessary. Low-opacity paint and overlapping layers can reduce distinctions. The setting is a global display preference: existing paint, the picker, and brush preview recolor together without changing stored waveform, pan, amplitude, audio, history, or project dirty state. The analyzed spectrogram retains its independent energy palette.

Stereo uses balance gains: center sends the original amplitude to both channels; movement toward one side attenuates the opposite channel, reaching silence there at the endpoint. This preserves existing centered projects' per-channel sound. It is not an equal-power pan law. Playback and WAV/MP3 export are stereo. Imported files still enter as mono; panning applies to new painted additions. Mode conversion retains both rendered channels exactly, including panned paint, and trims retain channel alignment.

The four standard waveform coefficients still use the legacy RGB density representation internally; display colors are now derived independently from waveform and pan. Older mixed timbres remain playable and use a weighted display color. Old paint without stereo densities is centered. Version 9 projects retain stereo paint and converted stereo PCM; versions 3-8 retain their original waveform and open centered.

## Stored waveform blending

Overlapping paint retains the existing component-wise maximum operation for waveform and stereo densities. Repeating a stamp is idempotent and ordering does not affect the result. Opposing equal-strength pan densities merge toward center; a cell describes one merged waveform/pan, not separate instruments on opposite sides. Erasing scales densities together. Pressure and opacity still control amplitude independently of waveform and pan.

The legacy triangle used three nonnegative proportions, R, G, and B, whose sum is one. These remain the internal waveform coefficients; they are no longer the literal picker colors.

The four oscillator weights are:

| Oscillator | Weight |
| --- | --- |
| Sawtooth | R |
| Square | max(G - B, 0) |
| Sine | max(B - G, 0) |
| Triangle | 2 * min(G, B) |

These weights sum to one. In the legacy coefficient space, blue to green passes through sine, triangle, and square. Equal RGB gives one-third sawtooth and two-thirds triangle. This is the app's chosen morphing convention: a literal sum of sine and square cannot produce a true triangle. Fourier coefficients describe the distinction: square has odd harmonics decreasing as 1/n; triangle has alternating-sign odd harmonics decreasing as 1/n². See [CMU's waveform explanation](https://www.cs.cmu.edu/~15322/book/ch03/03.html).

Each painted cell stores RGB color densities. Painting takes the maximum of each existing component and the incoming component weighted by brush opacity. Overall amplitude still uses the existing maximum operation. This makes the same overlapping stamps independent of order and repeated pointer events. Equal-strength saw and sine coefficients blend evenly; pure sine and square coefficients overlap to make triangle. Unequal-strength strokes give the stronger color more influence. Erasing scales all color densities together and removes them when their painted amplitude reaches zero. Audio interpolates the stored densities and converts their ratios into the four oscillator weights; the canvas and brush preview derive their display palette from those ratios and stereo densities.

Waveforms use harmonic-limited tables to avoid generating upper partials above Nyquist. Tables use harmonic limits from 1 through 256 in powers of two; playback chooses a conservative limit for each pitch row. Each basis has the same RMS amplitude as a sine before mixing. A mixture can still vary in loudness because its components have different shapes and phases. The legacy all-sine synthesis path is unchanged. The graph is a preview of the selected timbre; actual high notes have fewer harmonics. Canvas rows represent fundamentals, so their generated overtones do not create extra painted rows.

Imported audio retains its original PCM and appears neutral gray. Newly painted additions use the selected waveform and pan. See [project format](project-format.md) for file compatibility.
