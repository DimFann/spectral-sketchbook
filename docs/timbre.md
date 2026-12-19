# Waveform, stereo position, and display colors

The Waveform panel places the two-cycle waveform preview **above** a rotatable barrel. Its side is one continuous pickable surface. Around the circumference, the repeated route is:

**SIN > TRI > SQR > SAW > SIN > SQR > TRI > SAW > back to SIN**

Every pair of standard waveforms has a direct blend interval. Repeated landmarks select exactly the same sound and color. Three-letter names and small colored waveform graphics travel with the barrel and disappear when facing away. A faint horizontal center ring and the L/C/R scale denote pan: top is hard left, middle is centered, bottom is hard right. Full amplitude is selected everywhere on the barrel; pressure/opacity controls amplitude. The caps/interior are not selection surfaces. The picker has no tooltips.

Drag the **knurled knob below the barrel** horizontally, or scroll over the knob/barrel, to rotate the view. Rotation does not change the current brush sound, existing paint, playback, or history. Drag on the colored side to select a blend and pan. Once a drag begins on the side, moving outside continues to select the nearest valid surface position until mouse/pen release: above/below clamps to hard left/right, and outside the sides follows the visible edge while pan can still change. A click that begins on the cap/header does not start selection. The fixed readout below the preview shows the two waveform proportions and pan. A selection marker appears when its interval is on the front; multi-waveform mixtures created by overlapping paint are retained and shown as MIX rather than silently reduced to a pair.

Two checkboxes sit immediately beneath the knob:

- **Snap nearest** snaps selection within 12% of an interval from a landmark to that exact pure waveform. It also aligns a nearby landmark when rotation comes to rest. Outside this zone, deliberate blends remain selectable. Disable it for fine blending.
- **Free spin** carries a flick's momentum after releasing the knob, then decays smoothly to rest. Turning it off stops momentum. Selecting the barrel surface also stops momentum. Rotation and both checkboxes persist as global preferences.

**File > Settings > Color vision** retains Off, Protanopia/protanomaly, Deuteranopia/deuteranomaly, and Tritanopia/tritanomaly. Every mode retains the same waveform color families: blue SIN, teal TRI, amber SQR, and rose SAW. Adapted modes shift hue, saturation, and brightness emphasis within those families instead of replacing the whole palette. Colors describe waveform, not stereo pan. Stronger saturation in the base palette and a modest, hue-preserving saturation boost for intermediate colors keep blends vivid; genuinely neutral mixtures remain neutral. Notes paint includes sparse directional chevrons for pan: left, diagonal left/up, up for center, diagonal right/up, and right. The supplied `resources/icons/chevron.png` provides the up-right icon. Chevrons march slowly at six screen pixels per second, including while playback is paused. The icon remains 12 by 12 screen pixels before rotation, with fixed proportions and spacing regardless of time/pitch zoom or window resizing. Pan determines direction (17 directional steps); movement and shape rotate together. The paint mask clips icons to the strokes and follows the current viewport immediately during navigation. Canvas visibility and placement are refreshed in a dedicated background cache at most 20 times per second; screen-space motion is interpolated every UI frame. The live painting footprint and Brush-panel swatch also animate the selected pan, using the same fixed-size icon and a cached brush-falloff mask. They do not scan the canvas or wait for a worker frame; eraser previews omit pan icons. Thin or faint paint can naturally clip or dim part of an icon. Spectrum paint and the analyzed spectrogram retain their independent energy palette.

The marker, graphics, labels, readout, and directional texture provide cues independent of color. Adapted palettes are not simulations or a guarantee of equal perception for every viewer. Changing the global color-vision setting recolors existing Notes paint and brush previews without editing sound, history, or project dirty state.

In Spectrum mode only pan affects new strokes; waveform graphics remain available as brush settings, while the preview explicitly says Pan only in Spectrum.

Stereo uses balance gains: center sends the original amplitude to both channels; movement toward one side attenuates the opposite channel, reaching silence there at the endpoint. This preserves existing centered projects' per-channel sound. It is not an equal-power pan law. Playback and WAV/MP3 export are stereo. Imported files still enter as mono; panning applies to new painted additions. Mode conversion retains both rendered channels exactly, including panned paint, and trims retain channel alignment.

New selections use **four independent waveform weights**. A 50/50 sine-square selection is the literal oscillator mixture, not a triangle wave. Paint and retained canvas colors store an optional explicit triangle density alongside saw/square/sine densities. Version 10 projects retain this extra component. Older projects continue using their original RGB morph convention, so their sound does not change. Version 9 stereo data remains supported.

## Stored waveform blending

Overlapping paint retains the existing component-wise maximum operation for waveform and stereo densities. Repeating a stamp is idempotent and ordering does not affect the result. Opposing equal-strength pan densities merge toward center; a cell describes one merged waveform/pan, not separate instruments on opposite sides. Erasing scales densities together. Pressure and opacity still control amplitude independently of waveform and pan.

The legacy triangle used three nonnegative proportions, R, G, and B, whose sum is one. These remain the internal waveform coefficients; they are no longer the literal picker colors.

For legacy cells only, the four oscillator weights are:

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
