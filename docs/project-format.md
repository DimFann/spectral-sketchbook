# Spectral Sketchbook project format

Extension: **`.ssk`**. Current write version: **12**; versions **3 through 12** can be opened. Little-endian, uncompressed, self-contained. Version 12 adds Instrument drawing mode (mode value 2) on the Notes pitch grid. Instrument voices use the existing retained stereo PCM, spectral baseline and canvas colors; preset options are brush preferences, not editable project events. Version 11 adds independent retained-audio coverage so erased/replaced material cannot reappear under new paint. Version 10 adds explicit four-waveform densities. Version 9 adds stereo paint densities and optional right-channel retained PCM. Version 8 retains existing rendered audio during mode conversions and adds optional baseline canvas colors. Version 7 added optional original phase row indices. Version 6 added optional per-cell stroke seeds. Version 4 added independent paint layers, phase seeds, gain, mute, and names; version 5 adds each layer's drawing mode and native FFT-bin storage. Version 4 layers retain Notes synthesis. Version 3 opens as one layer with aligned phase, gain 1, and no mute. Versions 1 and 2 used a different sample rate/pitch grid and remain unsupported.

A version 12 file contains one root layer record, followed by its additional layer records. The root's paint is layer zero. Up to 15 additional layers are allowed (16 total); nested layer groups are rejected. Each record starts with the same 48-byte header:

| Field | Type | Meaning |
| --- | --- | --- |
| magic | 8 bytes | `SSKPROJ` followed by zero |
| version | uint32 | 3 through 12 |
| sample rate | uint32 | 48000 |
| pitch rows | uint32 | 700 in Notes/Instrument modes, 4097 in Spectrum mode |
| width | uint32 | Editable time columns, at least 1 |
| length | uint32 | Rendered clip sample count, independent of audible content end |
| flags | uint32 | Bit 0: original PCM/baseline present; bit 1: RGB timbre densities present; bit 2: hidden layer (v5+, clear means shown); bit 3: stroke phase seeds present (v6+); bit 4: original phase row indices present (v7+, requires bit 3); bit 5: retained canvas colors present (v8+, requires bit 0); bit 6: stereo densities present (v9+, requires RGB timbre or retained canvas colors); bit 7: right source PCM present (v9+, requires bit 0); bit 8: explicit triangle densities present (v10+, requires RGB timbre or retained canvas colors); bit 9: retained-coverage grid present (v11+, requires bit 0); other bits rejected |
| source offset | uint32 | Absolute source sample mapped to layer time zero |
| source end | uint32 | Exclusive retained source end; 0 without source |
| source count | uint32 | Embedded sample-frame count per source channel |
| baseline width | uint32 | Baseline columns; 0 without source |

Version 4 adds 20 bytes of metadata; version 5 extends this to 24 bytes:

| Field | Type | Meaning |
| --- | --- | --- |
| phase seed | uint32 | 0 aligns pitch rows; nonzero generates deterministic independent row phases |
| layer gain | float32 | Finite value in [0,2] |
| muted | uint32 | 0 or 1 |
| name length | uint32 | Layer-name byte count, at most 128 |
| additional layers | uint32 | 0-15 on root, exactly 0 on other records |
| drawing mode (v5+) | uint32 | 0: Notes / 700 rows; 1: Spectrum / 4097 bins; 2: Instrument / 700 rows (v12+) |

The layer-name bytes follow immediately. Audio payload then follows in this order:

1. Amplitude grid: `width * rows` finite float32 values in [0,1], row-major, low to high pitch.
   In v11, flag bit 9 adds `width * rows` float32 retained-coverage gains immediately after this grid. Each value is exactly -1 (infer legacy coverage) or in [0,1]. With explicit gain `g`, surviving retained amplitude is `baseline * g` and must not exceed the cell's total amplitude. Without this grid, or at -1 cells, retained amplitude is `min(total, baseline)`. Painted amplitude is `max(0, total - surviving retained amplitude)`. The grid requires retained PCM/baseline; dimensions match the amplitude grid.
2. Optional RGB densities: `width * rows` triples of finite float32 values in [0,1]. Each component is at most painted amplitude (allowing rounding tolerance); positive painted amplitude requires a positive density sum. Without colors, paint uses sine synthesis.
   In v9+, if flag bit 6 is set and RGB densities are present, stereo pairs follow immediately: `width * rows` pairs of finite nonnegative float32 left/right densities. Each is at most four times painted amplitude (rounding tolerance allowed). Zero/zero means legacy centered paint; otherwise `(right-left)/(left+right)` gives pan.
   With flag bit 8, another `width * rows` float32 values follow after any stereo pairs. A value of exactly -1 keeps that cell's legacy RGB morph; nonnegative values are explicit triangle densities, at most painted amplitude. For explicit cells the RGB fields instead mean independent saw/square/sine densities, normalized together with triangle.
3. Optional stroke phase grid (flag bit 3): `width * rows` uint32 seeds, row-major. Each cell uses the phase hash for its row and stored seed; zero aligns that cell. Without this grid, the layer phase seed supplies every cell, preserving older projects.
4. Optional phase-origin grid (flag bit 4): `width * rows` uint32 original row indices, each in [0,4096], row-major. Hash the stored stroke seed with this original row rather than the current grid row. Without this grid, use the current row as in versions 3-6.
5. Optional imported baseline: `baseline width * rows` finite float32 values in [0,1].
6. Optional retained canvas colors (flag bit 5): `baseline width * rows` RGB float32 triples, followed by the same number of float32 gray densities. Each value must be finite, nonnegative, and no greater than its baseline amplitude (rounding tolerance allowed). These preserve the display of converted paint independently of the retained sound. Without this flag, source audio displays in neutral gray.
   When flag bit 6 is set, retained canvas colors/gray are followed by `baseline width * rows` stereo density pairs, with the same validation relative to baseline amplitude.
   With flag bit 8, another `baseline width * rows` float32 triangle densities follow after retained color/gray/stereo arrays, with the same sentinel and bounds relative to baseline amplitude.
7. Optional original left/mono PCM: `source count` finite float32 values.
   With flag bit 7, another `source count` finite float32 values follow for the right source channel. Without it, the source is mono and duplicated to both outputs.
8. Additional complete layer records, in order.

A version 3 record has no metadata, name, or child records; its audio payload starts at byte 48. A version 4 record's own payload starts at `68 + name length` bytes from the record start; versions 5-11 start at `72 + name length`. Versions 3 and 4 require 700 rows and use Notes synthesis. Versions 5-11 validate the row count against the drawing-mode field. The legacy v8 audio payload size is `4 * (width * rows * ((colors ? 4 : 1) + (strokeSeeds ? 1 : 0) + (phaseOrigins ? 1 : 0)) + baseline width * rows * (retainedColors ? 5 : 1) + source count)`. For v9, add `8 * width * rows` bytes when both RGB and stereo densities exist, `8 * baseline width * rows` bytes when both retained colors and stereo densities exist, and `4 * source count` bytes when right PCM exists. For v10, additionally add `4 * width * rows` bytes when bit 8 and RGB colors are present, and `4 * baseline width * rows` bytes when bit 8 and retained colors are present. For v11, additionally add `4 * width * rows` bytes when bit 9 is present. The loader bounds-checks each record against the file before allocating, validates values and flat layer counts, and rejects trailing data after the final record. Payload reads check cancellation. Large valid files are constrained by RAM.

Nonzero phase seeds use the version-4 `Spectrogram::rowPhase` integer hash (row XOR seed, shifts 16/15/16 with multipliers `0x7feb352d` and `0x846ca68b`) divided by 2^32 to get cycles. This is stable across playback, rendering, and saves. In Notes mode the index is a quarter-semitone row; in Spectrum mode it is an FFT bin. It offsets painted oscillators; original imported PCM retains its phase. Spectrum rows correspond to `bin * sampleRate / 8192`; bin 0 (DC) is not painted. Direct magnitude synthesis uses an 8192-point inverse FFT, 256-sample hops, global bin phases, and periodic-Hann overlap-add normalization. It does not use waveform harmonics; retained RGB densities are for later mode conversion. Each layer renders independently; gain/mute apply during summing and the final mix clamps at full scale. Phase is separate from RGB waveform density.

The retained `[sourceOffset, sourceEnd)` range controls which imported samples can sound after trims and future growth. Undo history, playhead/playback state, active layer selection, and the derived FFT view are not serialized. Brush choices and the spectrogram-view toggle are preferences. Older builds cannot open version 11 saves.

`saveProject` writes a sibling temporary file, validates each record, closes it, and atomically replaces the destination. Failure leaves the previous file intact. The UI marks a project clean only after a successful save; cancelled Save As leaves the filename unchanged. Opening errors/cancellation do not modify the active document.

Layer visibility uses the optional v5 header flag bit 2 without changing metadata or payload offsets. Existing files without this bit open with all layers shown; v3/v4 continue to reject it. Earlier v5 builds that do not support visibility reject files containing hidden layers. Hidden paint remains stored and audible unless independently muted.

Stroke seeds are captured once at stroke start and assigned only to cells where that stroke contributes paint. Erasing retains the surviving paint phase. Synthesis blends neighboring cells as phased signals, rather than interpolating phase angles, to avoid phase jumps. Spectrum overlap-add uses the same seed throughout a stroke. Undo snapshots retain the phase grid, and the incremental audio cache tracks phase-only cell changes.

Mode conversion renders the layer before changing grids, retaining that exact signal as source PCM and the converted grid as its baseline. Existing source audio with no pending spectral edits is reused without rendering again. Converted source colors and gray densities are independent of the timbre of later additions. New strokes use the current mode; erasing the retained source uses the imported-audio filtering path. Source PCM and colors are shared by history snapshots.

Display palettes are user preferences and are not serialized into projects. RGB triples describe waveform coefficients, independently of displayed color. Stereo density pairs use component-wise max compositing, while erasing scales all densities. Converted audio stores the exact unscaled left and right rendered layers.

For new literal blends, density interpolation/compositing converts any participating legacy cell to its equivalent independent oscillator densities before combining them. Untouched legacy cells continue the original morph mapping. This distinguishes a literal sine/square mixture from the old cyan triangle convention.

Retained coverage is independent of the current total-energy grid. Erasing reduces surviving retained content; painting transfers the brush-covered contribution to editable waveform densities and never increases retained coverage. A fully erased source remains erased after repainting, trimming, mode conversion, Undo/Redo and save/load. Explicit coverage shares copy-on-write pages in memory. Versions 3-10 load with legacy inferred coverage until a touched source cell records an explicit gain.
