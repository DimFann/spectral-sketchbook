# Chopin, Ballade No. 1 in G minor, Op. 23

This directory stores the source labels and tools. Copy the folder to test_samples/chopin-ballade-1 before generating files. Add the original Frank Levy MP3 and run split.py and index.py in the copy. The optional visual review uses PNGs of the supplied scan in pages/pdf-04.png through pages/pdf-13.png. These images and recordings stay local.

Open [index.html](index.html) locally. Choose a ten-second passage, click a chord or seek in the attack plot. Full pages switches to the continuous performance split at the scan's page turns. The player uses the local clips and pages folders.

The two supplied sources are the Bote & Bock scan edited by Charles Klindworth and the Frank Levy recording labelled Musopen in the MP3 metadata. The assumed professional recording conditions are a working description. The actual room, microphone distance, tuning and mix are unverified. The source is lossy stereo audio.

## Scope of the labels

- [score.txt](score.txt) holds manually read pitches and approximate source times. Locations use PDF page, system from the top, and bar within that system, counting visible partial bars. Printed page numbers are two less than the PDF numbers.
- [annotations.json](annotations.json) and the CSV next to each WAV have one row per new key attack. The label uses the sounding octave, including clef changes and octave signs. C4 is MIDI 60. Written enharmonics such as E sharp and C flat are retained. A tie is counted at its first attack only. Already ringing sound from outside the window is not an onset. Release times, pedalling, loudness and individual fingers are outside the labels.
- Group numbers identify the intended attack grouping within each test, independent of small hand offsets. Source seconds count from the first decoded sample. Onset milliseconds count from the beginning of that WAV. Timing resolution is 10 ms. Small timing offsets are estimates. Groups are listening aids rather than beat numbers.
- The pitches come from the scan. A separate [piano transcription model](https://huggingface.co/stelee/piano-transcription-onnx) supplied navigation and timing cues locally. For each written key, seek a matching onset peak within 60 ms of the manual time, with a few explicit hand offsets in align.py. A peak of at least 0.45 is marked supported. This is a heuristic, not a calibrated probability. An attack with no clear matching peak keeps the approximate time and is marked review. No extra inferred keys were added.
- There are 462 printed note attacks. 438 have timing support and 24 need review. The reprise accounts for 15 of those 24. Missing or changed performed notes, weak inner voices and alignment errors are all possible. Treat these labels as score targets with approximate performance timing. They are not independent MIDI captured from the piano. Avoid training and evaluating on the same excerpts or treating 04 and 05 as independent melodies.

## Page checks

The scan starts with three non-music pages. [pages.csv](pages.csv) identifies the first attack and a second cue on each music page. Each internal cut is 40 ms before the earliest identified attack, preserving the initial transient. The first file includes lead-in and the last includes all decay and trailing silence. Resonance can cross a printed boundary.

I compared each page opening and its continuation with the scan. All nine internal boundaries have matching pitch cues from the timing model. A separate check of positive spectral change near each cut used a 40 ms Hann window, 2 ms step and 14 ms comparison interval. The strongest nearby rises were 41, 43, 81, 39, 45, 41, 41, 41 and 37 ms after the cuts respectively. On PDF 7 the bass F3 enters first and the upper E flat follows roughly 120 ms later. These checks locate page starts, without asserting exact agreement throughout every intervening bar.

FFmpeg decoded once to 48 kHz stereo signed 16-bit PCM and trimmed by sample number. split.py compared all 29,453,231 frames of the page files against that uninterrupted decode in order, and separately compared each 480,000-frame test to its source interval. No fade, tempo correction, resampling or level normalization was used for the listening WAVs.

## Repeating the evaluation

Run these from the repository root with Python, NumPy, Pillow and FFmpeg.

```powershell
python spectrogram/score_check.py test_samples/chopin-ballade-1
python spectrogram/score_check.py test_samples/chopin-ballade-1 --tolerance-ms 40 --output build/strict.json
```

[baseline.json](baseline.json) records the default results and first-choice misses. Matching requires exact MIDI pitch and an onset within 60 ms. Each guess can cover only one key, even when its five alternatives include multiple notes of a chord. Of 347 candidate events, 229 matched on first choice and 280 within the first five. The first two tests contain 30 octave pairs. First-choice matches covered one key at each attack. This makes paired-octave recall an immediate target. The ten-second cuts are deliberately demanding and are not a random sample of the full work.

To rebuild WAV and CSV files after edits, run split.py in this folder. To refresh the page after updating baseline.json, run index.py. These scripts replace their generated outputs. Rebuilding the optional timing guide requires the ONNX file at build/scoredeps/piano.onnx, onnxruntime and SciPy. Run guide.py then align.py from the repository root before split.py. Only the 16 kHz mono timing guide uses resampling. The timing model is unnecessary for listening, evaluation and splitting with the existing annotations.
