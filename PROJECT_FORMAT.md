# Spectral Sketchbook project format

Extension: **`.ssk`**. Version: **1**. Little-endian, uncompressed, self-contained. Saving embeds decoded mono audio and its magnitude baseline so originals need not remain at their import paths. The retained `[sourceOffset, sourceEnd)` range controls which original samples can sound after trims and future growth; underlying source backing is preserved in the file, while Undo history is not serialized.

The header is 48 bytes:

| Field | Type | Meaning |
| --- | --- | --- |
| magic | 8 bytes | `SSKPROJ` followed by a zero byte |
| version | uint32 | 1 |
| sample rate | uint32 | 44100 |
| pitch rows | uint32 | 398 |
| width | uint32 | Number of editable time columns, at least 1 |
| length | uint32 | Allocated/rendered clip sample count; independent of the audible loop endpoint |
| flags | uint32 | 1 if source PCM/baseline is present, otherwise 0 |
| source offset | uint32 | Absolute source sample index mapped to project time zero |
| source end | uint32 | Exclusive retained source end; 0 when no source |
| source count | uint32 | Embedded mono source sample count |
| baseline width | uint32 | Reference grid columns; 0 when no source |

Header payload follows in this order:

1. Editable amplitude grid: `width * 398` float32 values, row-major (low to high pitch), each finite in `[0,1]`.
2. If flags=1: baseline grid, `baseline width * 398` finite float32 values in `[0,1]`.
3. If flags=1: original decoded mono PCM, `source count` finite float32 values.

Expected size is exactly `48 + 4 * (width * 398 + baseline width * 398 + source count)` bytes. Load checks signature, version, pitch/rate layout, integer ranges, source bounds, exact file size, and finite/value ranges before accepting data. Payload reads are chunked with cancellation checks. Large valid projects remain constrained by RAM. `ProjectIO` returns an error or cancellation result without modifying the active document.

New format versions must be explicit: do not silently reinterpret existing fields. Changes to sample rate, pitch-row count, or row/time mapping need a migration or a new version. Preferences (brush settings, volume, Loop, zoom/window layout) stay in the user preference file. Playhead, playback state, and undo/redo stacks are not project data.

`saveProject` writes a sibling temporary file, validates sample values, closes it, and atomically replaces the destination. A failed save leaves the previous file intact. The UI marks a project clean only after a successful save; cancelled Save As leaves its filename unchanged.
