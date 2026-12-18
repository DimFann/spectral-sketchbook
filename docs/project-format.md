# Spectral Sketchbook project format

Extension: **`.ssk`**. Current write version: **6**; versions **3, 4, 5, and 6** can be opened. Little-endian, uncompressed, self-contained. Version 6 adds optional per-cell stroke seeds. Version 4 added independent paint layers, phase seeds, gain, mute, and names; version 5 adds each layer's drawing mode and native FFT-bin storage. Version 4 layers retain Notes synthesis. Version 3 opens as one layer with aligned phase, gain 1, and no mute. Versions 1 and 2 used a different sample rate/pitch grid and remain unsupported.

A version 6 file contains one root layer record, followed by its additional layer records. The root's paint is layer zero. Up to 15 additional layers are allowed (16 total); nested layer groups are rejected. Each record starts with the same 48-byte header:

| Field | Type | Meaning |
| --- | --- | --- |
| magic | 8 bytes | `SSKPROJ` followed by zero |
| version | uint32 | 3, 4, 5, or 6 |
| sample rate | uint32 | 48000 |
| pitch rows | uint32 | 700 in Notes mode, 4097 in Spectrum mode |
| width | uint32 | Editable time columns, at least 1 |
| length | uint32 | Rendered clip sample count, independent of audible content end |
| flags | uint32 | Bit 0: original PCM/baseline present; bit 1: RGB timbre densities present; bit 2: hidden layer (v5+, clear means shown); bit 3: stroke phase seeds present (v6+); other bits rejected |
| source offset | uint32 | Absolute source sample mapped to layer time zero |
| source end | uint32 | Exclusive retained source end; 0 without source |
| source count | uint32 | Embedded mono sample count |
| baseline width | uint32 | Baseline columns; 0 without source |

Version 4 adds 20 bytes of metadata; version 5 extends this to 24 bytes:

| Field | Type | Meaning |
| --- | --- | --- |
| phase seed | uint32 | 0 aligns pitch rows; nonzero generates deterministic independent row phases |
| layer gain | float32 | Finite value in [0,2] |
| muted | uint32 | 0 or 1 |
| name length | uint32 | Layer-name byte count, at most 128 |
| additional layers | uint32 | 0-15 on root, exactly 0 on other records |
| drawing mode (v5+) | uint32 | 0: Notes / 700 rows; 1: Spectrum / 4097 bins |

The layer-name bytes follow immediately. Audio payload then follows in this order:

1. Amplitude grid: `width * rows` finite float32 values in [0,1], row-major, low to high pitch.
2. Optional RGB densities: `width * rows` triples of finite float32 values in [0,1]. Each component is at most painted amplitude (allowing rounding tolerance); positive painted amplitude requires a positive density sum. Without colors, paint uses sine synthesis.
3. Optional stroke phase grid (flag bit 3): `width * rows` uint32 seeds, row-major. Each cell uses the phase hash for its row and stored seed; zero aligns that cell. Without this grid, the layer phase seed supplies every cell, preserving older projects.
4. Optional imported baseline: `baseline width * rows` finite float32 values in [0,1].
5. Optional original mono PCM: `source count` finite float32 values.
6. Additional complete layer records, in order.

A version 3 record has no metadata, name, or child records; its audio payload starts at byte 48. A version 4 record's own payload starts at `68 + name length` bytes from the record start; versions 5 and 6 start at `72 + name length`. Versions 3 and 4 require 700 rows and use Notes synthesis. Versions 5 and 6 validate the row count against the drawing-mode field. The v6 audio payload size is `4 * (width * rows * ((colors ? 4 : 1) + (strokeSeeds ? 1 : 0)) + baseline width * rows + source count)`. The loader bounds-checks each record against the file before allocating, validates values and flat layer counts, and rejects trailing data after the final record. Payload reads check cancellation. Large valid files are constrained by RAM.

Nonzero phase seeds use the version-4 `Spectrogram::rowPhase` integer hash (row XOR seed, shifts 16/15/16 with multipliers `0x7feb352d` and `0x846ca68b`) divided by 2^32 to get cycles. This is stable across playback, rendering, and saves. In Notes mode the index is a quarter-semitone row; in Spectrum mode it is an FFT bin. It offsets painted oscillators; original imported PCM retains its phase. Spectrum rows correspond to `bin * sampleRate / 8192`; bin 0 (DC) is not painted. Direct magnitude synthesis uses an 8192-point inverse FFT, 256-sample hops, global bin phases, and periodic-Hann overlap-add normalization. It does not use waveform harmonics; retained RGB densities are for later mode conversion. Each layer renders independently; gain/mute apply during summing and the final mix clamps at full scale. Phase is separate from RGB waveform density.

The retained `[sourceOffset, sourceEnd)` range controls which imported samples can sound after trims and future growth. Undo history, playhead/playback state, active layer selection, and the derived FFT view are not serialized. Brush choices and the spectrogram-view toggle are preferences. Older builds cannot open version 6 saves.

`saveProject` writes a sibling temporary file, validates each record, closes it, and atomically replaces the destination. Failure leaves the previous file intact. The UI marks a project clean only after a successful save; cancelled Save As leaves the filename unchanged. Opening errors/cancellation do not modify the active document.

Layer visibility uses the optional v5 header flag bit 2 without changing metadata or payload offsets. Existing files without this bit open with all layers shown; v3/v4 continue to reject it. Earlier v5 builds that do not support visibility reject files containing hidden layers. Hidden paint remains stored and audible unless independently muted.

Stroke seeds are captured once at stroke start and assigned only to cells where that stroke contributes paint. Erasing retains the surviving paint phase. Synthesis blends neighboring cells as phased signals, rather than interpolating phase angles, to avoid phase jumps. Spectrum overlap-add uses the same seed throughout a stroke. Undo snapshots retain the phase grid, and the incremental audio cache tracks phase-only cell changes.
