# Proposal: strokes as project data

Status: original design proposal, followed by the stroke-format implementation. See [project format](project-format.md) for the implemented encoding, bounds and runtime-cache approach. Frequency-axis/tool UI separation and direct editing of archived instrument parameters remain future extensions; existing tool switching preserves audio through recorded runtime adapters.

## Goal and scope

Make drawn gestures and their sound recipes authoritative. Audio, paint grids, analyzed spectrograms, and thumbnails become disposable runtime caches. Saving a generated project must never serialize PCM or dense canvas grids.

Ordinary short projects with a handful of gestures should occupy a few kilobytes. Size scales with gesture and editing complexity rather than sample rate, frequency resolution, or the duration of silence. Arbitrarily detailed drawings cannot have a fixed kilobyte limit.

Introduce a new incompatible project format. Reject old projects with a clear message; do not attempt conversion. Audio import is outside this change. WAV export still renders the document normally. Leave existing files untouched.

## Document model

A project contains layers, compact sound recipes, gesture objects, and editing operations. Stable object IDs support references, selections, and incremental rendering.

Each gesture records:

- A path in project time and frequency, with pressure/strength and any changing brush attributes.
- Its physical brush footprint and feathering. Store enough information to reconstruct both time width and frequency width without depending on the current viewport.
- Its synthesis recipe: Notes, Spectrum, or an Instrument preset, including waveform mixture, pan, and the complete sound parameter values used when drawing.
- Its deterministic random seed and generator version.
- Its placement, layer, ordering, and any compact transforms or masks.

Recipe objects may be shared by multiple strokes. Editing a shared recipe must not silently alter other strokes: use immutable recipes and create a new recipe for changed selections. Save numeric parameters, not just a preset name whose defaults might change.

Keep the path's traversal order: a gesture can double back or cross itself. Notes and Spectrum rasterization need that geometry even where the instrument renderer derives a timeline-sorted pitch envelope. Capture project coordinates at input time; never replay saved window coordinates or viewport settings.

This is an editable scene with operations, not a permanent recording of mouse messages or undo history. Remove unused objects on save, share repeated geometry where useful, and combine consecutive transforms without duplicating whole documents.

## Modes and sound consistency

Separate three concepts currently coupled by layer mode:

1. Drawing tool: what sound recipe a new gesture receives.
2. Frequency axis: how project frequencies map onto the screen.
3. Display: drawn marks versus an analyzed spectrogram of the resulting audio.

Existing gestures keep their recipes when the user changes the drawing tool or frequency axis. A layer can contain gestures made with different tools. Switching modes neither renders audio into the document nor reinterprets existing gestures.

An optional explicit command can later change selected gestures to another sound recipe. That changes sound, is undoable, and retains the conversion warning. Ordinary tool/view switching has no destructive conversion to warn about.

Instrument strokes remain one voice per gesture, including the current triggered-versus-sustained distinction. Changing the instrument picker affects subsequent gestures; editing selected gestures is a separate explicit action.

For Notes and Spectrum, retain max-density brush compositing within their paint groups rather than accidentally treating every overlapping mouse segment as another additive voice. Define the order of paint, erase, group mixing, and limiting as part of the generator contract. Instrument gestures are independently rendered voices. New-format semantics need consistency, not bit-for-bit reproduction of old projects.

## Editing without baked audio

Deleting a selected whole gesture removes the object. Moves and copies use object geometry and transforms. Time trims use clip boundaries so cutting an instrument tail does not restart its envelope or noise generator.

Partial erasing must remain possible without storing a bitmap. Represent erasers as compact brush paths with ordering/scope that affects the content present when the erase occurred. Drawing over an erased region later must work normally. Apply Notes/Spectrum erasers while compiling their paint; apply spectral masks to generated instrument audio on a worker.

Lasso operations store their polygon and references to selected content. A partial selection is a clipped view of that content; copy/move can reference the same immutable gesture with a different mask and transform. The selected and remaining pieces must use complementary masks to avoid seams or doubled audio.

Distinguish moving an instrument gesture's pitch path from translating a selected region of its rendered spectrum. They are different operations. Preserve spectral editing through a versioned render-and-mask operation graph when that is what the existing tool promises; intermediate audio remains a cache. Do not silently substitute whole-note transposition for spectral selection movement.

This editing model is the main design and implementation risk. It needs explicit behavior tests before replacing the current selection implementation.

## Rendering and responsiveness

Keep input capture and brief immutable document publication on the UI thread. Workers compile affected gestures and operations into temporary paint/synthesis structures, render audio, and prepare canvas or analysis caches.

Reuse the existing oscillator and instrument synthesis code where possible. In particular, `renderInstrumentVoice` already takes gesture points, settings, waveform, and a seed. Replace `paintInstrument`'s permanent PCM/reference-grid storage with a gesture insertion and a renderer request.

Index objects by affected time/frequency bounds. Cache by object revision, recipe, generator version, and dependencies. Invalidate affected objects and output intervals, allowing for attack/release tails, filter overlap, and operation dependencies. Avoid replaying the entire project's edit history on every pointer movement. Local edits may still require rendering a complete voice to preserve oscillator/filter state; cache voice output and extend from checkpoints where justified.

Playback consumes immutable rendered buffers as today. Saving serializes a document snapshot and does not require audio rendering. Opening publishes the small document promptly and reports background rendering progress. Runtime caches may use substantial memory, but they are excluded from project files.

## Reproducibility

Persist seeds, complete parameters, synthesis versions, phase conventions, interpolation rules, and a fixed internal sample-rate contract. Use stable summation order. Loading a project, changing view, or switching drawing tools must not choose fresh noise or phase seeds.

Version generators separately from the container format. Future sound changes must either preserve the archived generator implementation or require an explicit upgrade; a version number alone does not preserve sound. Target repeatable output under the same generator implementation. Cross-platform bitwise identity would require additional DSP constraints and is not necessary for perceptually consistent sound.

## File size strategy

Start with a compact binary format: header, layer metadata, shared recipe table, packed paths, and editing records. Use relative time coordinates, delta encoding, optional attributes, and default omission. Compression can supplement the design but must not substitute for it.

Simplify pointer paths using bounded error in time, pitch, pressure, and brush footprint. Preserve corners, short transients, reversals, and pressure peaks. Choose and test encoding precision before committing it to the format. Render the canonical encoded representation in the live app too, so saving and reopening cannot introduce a second geometry change.

An illustrative budget is ten gestures with 60 points each at about 8 bytes per point: roughly 4.8 KB of geometry plus recipes and headers. This is a design estimate, not a measured result. Complex pressure drawings, large lasso polygons, or many spectral edits need more space. Longer sustained strokes need not take more space if their geometry stays simple.

## Implementation sequence

1. Specify gesture, overlap, erase, selection, and mode-switch semantics. Build small representative fixtures and record size/performance expectations.
2. Add the immutable stroke document, recipe versions, validation, and new serializer. Test round trips and reject old formats. Keep the existing renderer available during development.
3. Capture canonical project-coordinate gestures and build worker compilation/rendering. Connect instrument voices and Notes/Spectrum brush compilation. Verify sound after save/reopen before removing retained-audio paths.
4. Move canvas display, history, layers, clipboard, trims, erasers, and lasso edits onto the object/operation model. Confirm all supported edits remain reconstructable without serialized grids or audio.
5. Separate drawing-tool selection from frequency-axis/view changes. Allow mixed-recipe layers and remove implicit baking during switching. Keep warnings for explicit sound-changing conversion.
6. Switch normal save/load to the new format, remove generated-project retained PCM/reference serialization, and disable unsupported import paths. Update user, architecture, format, and diagnostic documentation.

Deliver the complete editing workflow before declaring the migration finished; a small-file prototype that falls back to baked audio after an erase does not meet the goal.

## Acceptance checks

- Save/reopen reproduces stereo audio, phase, noise, envelopes, and edits under the same generator.
- Tool switching, axis switching, zooming, and resizing leave the rendered sound unchanged.
- Test every instrument, mixed-tool overlap, pressure paths, backtracking, partial erasing, copy/paste, lasso moves, trims through sustained tails, layers, and undo/redo.
- Erase ordering survives reload and does not erase later strokes or resurrect earlier content.
- Serialized files contain no PCM, dense grids, render caches, or undo history. Representative simple projects meet a few-kilobyte budget; measure more complex projects separately.
- Repeated moves and saves do not multiply stored geometry or operation chains without need.
- Drawing, saving, and opening remain responsive, with bounded cache invalidation and background rendering.
