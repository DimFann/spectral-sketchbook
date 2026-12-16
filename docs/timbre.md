# Color and waveform blending

The top-right triangle chooses timbre independently of brush amplitude. Red is sawtooth, green is square, blue is sine, and the cyan midpoint is a true triangle wave. The neighboring plot shows two cycles of the selected waveform, using a representative 220 Hz oscillator and scaling its height to show the shape clearly.

Triangle coordinates give three nonnegative proportions, R, G, and B, whose sum is one. Picker colors scale their largest RGB channel to one, so there is no brightness axis. Pressure, opacity, and the amplitude grid remain separate.

The four oscillator weights are:

| Oscillator | Weight |
| --- | --- |
| Sawtooth | R |
| Square | max(G - B, 0) |
| Sine | max(B - G, 0) |
| Triangle | 2 * min(G, B) |

These weights sum to one. Blue to green therefore passes through sine, triangle, and square. Equal RGB gives one-third sawtooth and two-thirds triangle. This is the app's chosen morphing convention: a literal sum of sine and square cannot produce a true triangle. Fourier coefficients describe the distinction: square has odd harmonics decreasing as 1/n; triangle has alternating-sign odd harmonics decreasing as 1/n². See [CMU's waveform explanation](https://www.cs.cmu.edu/~15322/book/ch03/03.html).

Each painted cell stores RGB color densities. Painting takes the maximum of each existing component and the incoming component weighted by brush opacity. Overall amplitude still uses the existing maximum operation. This makes the same overlapping stamps independent of order and repeated pointer events. Equal-strength red and blue strokes blend evenly; blue and green overlap to make triangle. Unequal-strength strokes give the stronger color more influence. Erasing scales all color densities together and removes them when their painted amplitude reaches zero. Audio interpolates the stored densities and converts their ratios into the four oscillator weights; the canvas and brush preview use those same ratios.

Waveforms use harmonic-limited tables to avoid generating upper partials above Nyquist. Tables use harmonic limits from 1 through 256 in powers of two; playback chooses a conservative limit for each pitch row. Each basis has the same RMS amplitude as a sine before mixing. A mixture can still vary in loudness because its components have different shapes and phases. The legacy all-sine synthesis path is unchanged. The graph is a preview of the selected timbre; actual high notes have fewer harmonics. Canvas rows represent fundamentals, so their generated overtones do not create extra painted rows.

Imported audio retains its original PCM and appears neutral gray. Color applies to newly painted additions above its spectral baseline; it does not reinterpret an untouched import as an oscillator waveform. Undo/redo, canvas growth, trims, and version 2 project saves retain color densities. Version 1 projects open with their original sine behavior. See [project format](project-format.md) for file compatibility.
