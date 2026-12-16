# Spectral Sketchbook project format

Extension: **`.ssk`**. Current write version: **2**; versions **1 and 2** can be opened. Little-endian, uncompressed, self-contained. Saving embeds decoded mono audio and its magnitude baseline so originals need not remain at their import paths. The retained `[sourceOffset, sourceEnd)` range controls which original samples can sound after trims and future growth; underlying source backing is preserved in the file, while Undo history is not serialized.

The header is 48 bytes:

| Field | Type | Meaning |
| --- | --- | --- |
| magic | 8 bytes | `SSKPROJ` followed by a zero byte |
| version | uint32 | 1 or 2 |
| sample rate | uint32 | 44100 |
| pitch rows | uint32 | 398 |
| width | uint32 | Number of editable time columns, at least 1 |
| length | uint32 | Allocated/rendered clip sample count; independent of the audible loop endpoint |
| flags | uint32 | Bit 0: source PCM/baseline present. Version 2 bit 1: RGB timbre-density grid present. Other bits are rejected. Version 1 permits only bit 0. |
| source offset | uint32 | Absolute source sample index mapped to project time zero |
| source end | uint32 | Exclusive retained source end; 0 when no source |
| source count | uint32 | Embedded mono source sample count |
| baseline width | uint32 | Reference grid columns; 0 when no source |

Header payload follows in this order:

1. Editable amplitude grid: `width * 398` float32 values, row-major (low to high pitch), each finite in `[0,1]`.
2. If flags bit 1 is set: `width * 398` RGB triples of finite float32 color densities in `[0,1]`, row-major. These are amplitude-weighted color components, not display RGB values. Each component must not exceed the painted amplitude (with a small rounding tolerance). A positive painted amplitude requires a nonzero density sum. For imports, painted amplitude means the positive excess above the reference baseline. Missing color data means pure sine, preserving version 1 behavior.
3. If flags bit 0 is set: baseline grid, `baseline width * 398` finite float32 values in `[0,1]`.
4. If flags bit 0 is set: original decoded mono PCM, `source count` finite float32 values.

Expected size is exactly `48 + 4 * (width * 398 * colorMultiplier + baseline width * 398 + source count)` bytes, where `colorMultiplier` is 4 with a color grid and 1 otherwise. Load checks signature, version, pitch/rate layout, integer ranges, source bounds, exact file size, and finite/value ranges before accepting data. Payload reads are chunked with cancellation checks. Large valid projects remain constrained by RAM. `ProjectIO` returns an error or cancellation result without modifying the active document.

Version 2 adds optional color data; version 1 files retain sine synthesis. Older app builds cannot open version 2 saves. New format versions must be explicit: do not silently reinterpret existing fields. Changes to sample rate, pitch-row count, or row/time mapping need a migration or a new version. Preferences (brush settings and selected timbre, volume, Loop, meter/tempo, zoom/window layout) stay in the user preference file. Playhead, playback state, and undo/redo stacks are not project data.

`saveProject` writes a sibling temporary file, validates sample values, closes it, and atomically replaces the destination. A failed save leaves the previous file intact. The UI marks a project clean only after a successful save; cancelled Save As leaves its filename unchanged.
