# Stroke project format

The revised `.ssk` format stores procedural drawing data only. It contains no rendered audio, amplitude/color/pan grids, FFT results, thumbnails, or render caches. Old `SSKPROJ` grid/PCM files are deliberately rejected; import and conversion are unavailable.

## Container

All integers use unsigned LEB128. Numeric fields use exact float32 or float64 bit patterns, encoded as XOR deltas where applicable. The format does not quantize audio samples because it contains no samples.

| Field | Representation |
| --- | --- |
| Magic | Eight bytes: `SSKSTRK` followed by zero |
| Container version | Varint, currently 1 |
| Sound generator version | Varint, currently 1 |
| Operation count | Varint |
| Operations | Topological order; dependencies must reference earlier entries |
| Layer count | Varint, 1?16 |
| Layers | Root operation index, UTF-8 name, gain, mute/visibility flags |

Each operation contains its kind, zero to two dependency indices, output clip configuration, and numeric parameters. Configuration records timeline length, working canvas width, tool mode, and phase seed. Only changed configuration fields are written relative to the first dependency. Width is a reconstruction parameter, not a saved grid.

Supported operations are empty/configuration, canonical brush dab/run, instrument gesture, drawing-mode adapter, head/tail trim, time deletion/paste/move, region extraction/removal/paste, and retained-edit rebasing. Their dependencies share prior geometry rather than duplicate audio or the whole document. Clearing a layer drops its old procedural root; unused history/clipboard objects are not serialized.

## Drawing data

Brush data uses project seconds, native pitch coordinates of the recorded synthesis recipe, horizontal/vertical physical footprint, softness, strength, erase flag, waveform/stereo mixture, and phase seed. Viewport pixels are converted before painting and recording. Brush runs save unchanged fields once, followed by changed-field masks and exact XOR deltas. Stamps retain traversal order, including backtracking.

Instrument gestures store all instrument parameter values, waveform/pan, seed, and time/frequency/strength points. Preset IDs alone never determine archived sound. Before live synthesis and recording, paths are sorted/coalesced and simplified in log frequency and strength with bounds of 0.05 cents and 1/4096 strength. Saving does not perform another lossy transformation. Triggered envelopes still start once per gesture.

Time edits store sample boundaries and placement. Freeform edits store polygons and references to their input content. Spectral movement remains spectral movement, rather than silently becoming an instrument fundamental-pitch change. Generated PCM needed to execute these operations exists in memory only.

## Reconstruction and sound

Loading validates the complete graph and reconstructs runtime canvases/audio on a worker. Intermediates are released after their last dependency consumes them. Current incremental synthesis and canvas caches continue to support live editing; saving needs no render.

Drawing-mode adapters preserve the current stereo signal in a temporary runtime buffer while projecting the canvas for the next tool. The file records how to reconstruct that signal, never the buffer. Original gestures keep their recipes and seeds. The existing mode warning remains because projection can change the displayed outline.

The generator version fixes interpolation, oscillator/noise behavior, composition, and editing semantics. Future sound-changing implementations must preserve the earlier generator or explicitly upgrade projects. Same-generator save/reopen is tested for exact stereo output; bitwise agreement across different platforms is not promised.

## Validation and I/O

Save and open run in background jobs. Save takes an immutable document snapshot, writes beside the destination, closes successfully, then atomically replaces it. Editing during save leaves subsequent edits marked unsaved. Invalid documents and write errors preserve the existing file.

Version 1 currently limits files to 64 MiB, 100,000 operations, four million numeric parameters, 16 layers, 4,096-byte names, 24,576 canvas columns and a two-minute clip. These are resource bounds for reconstruction, not expected file sizes. Dense edits can take longer to reconstruct even when their source file is small. Incompatible versions, invalid numeric values, forward/cyclic dependencies, unused objects, truncation and trailing data are rejected. Opening is cancellable.

The historical grid serializer exists under `tests/GridProjectIO.*` only, to retain DSP/cache regression coverage using old fixtures. It is not linked into the application and is not an alternate save path.


### Grand piano and sound replacement

C3 Grand uses engine ID 28. C3 Close, C3 Treble End and C3 Showroom share this engine and store the same parameter slots and path triples as Grand Piano. Hammer sets the base timbre. Expression controls how far pressure moves the hammer response either side of a 45% strike. At zero Expression, pressure scales the voice without changing its harmonic proportions. Microphone offsets are resolved when painting and extra room settings use the existing room suffix.

Grand Piano uses engine ID 27 and the existing gesture layout. Unison Grand preserves ID 26 with the previous bass and hammer response. Stage Grand preserves ID 25 and its original midrange. Bridge Grand preserves ID 24 and the shorter damper response. Room Grand preserves ID 23 with the previous string losses and release. Dry Grand preserves ID 22, including its original string decay and stereo reflection algorithm. Its body, pedal, stereo width and barrel blend use the metal, vibrato, spread and click parameter slots respectively. The previous acoustic piano stays at ID 15. Reopening a stroke requires a build that recognizes its engine ID. The factory preset name and library are unnecessary for playback.

Microphone position is resolved at the first gesture pitch into ordinary attack, brightness, waveform pan and, for grands, soundboard and stereo width settings. The preset and preferences retain the adjustable microphone controls. Strokes without added room use the unchanged layout. With added reflections, five values follow the last path triple in this order. The fields are room mix (0, 1], room span [2, 12] meters, damping [0, 1], room width [0, 1] and the tag -1. The payload length then has remainder two modulo three. The tag cannot be a valid final pressure. Readers validate the ranges before allocating the delay lines. Older builds reject that extended gesture. No impulse responses, reference recordings or processed samples are saved.

Replacing a gesture sound copies the affected path in the immutable operation graph, preserving the seed and canonical point triples. Replay uses the same compiler as project loading. Shared inputs and previous undo snapshots remain intact. The project contains only reachable recipes and operations.
