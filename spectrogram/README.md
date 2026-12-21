# Standalone spectrogram

Run [Spectrogram.exe](../build/Release/Spectrogram.exe) or `python spectrogram/scope.py` with no arguments. Choose one or two clips in the same dialog, then a PNG destination. The tool writes a 4096-pixel-wide image and a JSON file of the same name. Use a new output stem to avoid overwriting previous results. The Windows app opens the image in your default viewer. Zoom to inspect individual ridges. The viewer runs separately from Sketchbook.

48 kHz 16-bit mono and stereo PCM WAV work directly. Install FFmpeg on PATH for other inputs. Choose a region up to 120 seconds long. The default shows the first ten seconds. Two files share the shorter available interval, frequency axis and color scale. There is no automatic synchronization or normalization.

Use 1024 samples for attacks, 8192 for general comparisons and 16384 to separate sustained pitches. A longer window spreads attacks over more time. The frequency display uses the nearest available bins inside the chosen range. A Hann window, twofold FFT zero padding and 3840 equally spaced frame centers are used. Each channel contributes equally to power. The color scale gives peak-equivalent sine amplitude per bin. Full-band RMS is calculated from the samples. Integrated band powers use window-energy normalization and exclude incomplete edge windows where possible. JSON statistics cover all frequency bands regardless of display zoom. The median-to-mean readings are medians of framewise power ratios in dB. A less negative value indicates energy distributed more evenly across bins.

## Build and reproduce

From the repository root with Python, NumPy, Pillow and PyInstaller available, run the following in PowerShell.

```powershell
python -m PyInstaller --onefile --windowed --distpath build/Release --workpath build/scope-work --specpath build --name Spectrogram spectrogram/scope.py
ffmpeg -n -i test_samples/yamaca-c3.wav -t 10 -c:a pcm_s16le test_samples/yamaca-c3-reference-10s.wav
$pair = @("test_samples/yamaca-c3-reference-10s.wav", "test_samples/yamaca-c3-studio-grand.wav")
python spectrogram/scope.py @pair -o test_samples/c3-overview.png
python spectrogram/scope.py @pair -o test_samples/c3-body.png --high 1000 --window 16384
python spectrogram/scope.py @pair -o test_samples/c3-attacks.png --high 10000 --window 1024 --floor -95
python spectrogram/scope.py @pair -o test_samples/c3-release.png --start 1.8 --duration 2.9 --low 1500 --high 2050 --window 4096 --floor -90
python spectrogram/c3_checks.py
```

Run `python spectrogram/c3_listen.py` to assemble a local listening page after creating all three previews. Open `test_samples/c3-listen.html` in a browser. Select a loop, press Play and switch with 1, 2 and 3. The page embeds the three WAV previews for offline comparison. Keep it local with the recording.

For the [midrange comparison](../docs/c3-evaluation-v3.md), run `python spectrogram/c3_listen.py --midrange` to make `test_samples/c3-midrange.html`. This uses the recording and versions 2 and 3. The original listening page stays available.

The original comparison uses the saved baseline preview. For a three-way evaluation, append the revised preview path to the last command. The [second evaluation](../docs/c3-evaluation-v2.md) includes instructions.

The FFmpeg command skips an existing output. The local reference, comparison clips, executable and generated plots are excluded from Git. The [evaluation](../docs/c3-evaluation.md) records the findings.

## Difference maps

In the standalone app, enable **Difference map**, then pick a reference and a comparison in that order. The export adds a third panel. Orange highlights energy missing in the comparison, blue highlights excess and dark areas indicate agreement. Check that the two files are aligned before comparing. The tool uses the common duration. It applies no alignment, gain matching or masking based on the music.

The tool subtracts the resampled scalar dB images before color mapping, with both images bounded below by the selected floor. The ceiling affects only the two source previews. Difference colors saturate at +/-18 dB. The JSON includes the signed mean, mean absolute error and the fractions above +6 and below -6 dB over all displayed pixels. To verify polarity and a known 2:1 amplitude ratio, run `python spectrogram/test_scope.py`.

To reproduce the [fourth C3 evaluation](../docs/c3-evaluation-v4.md), use the existing local previews or generate the new one with the updated build. The score tool requires a fresh output stem.

```powershell
.\build\Release\stroke_performance_bench.exe --score test_samples/yamaca-c3-studio-grand.txt "Studio Grand" test_samples/yamaca-c3-studio-grand-v4 10
foreach ($version in @("v3", "v4")) {
    $pair = @("test_samples/yamaca-c3-reference-10s.wav", "test_samples/yamaca-c3-studio-grand-$version.wav")
    python spectrogram/scope.py @pair --low 90 --high 1090 --diff -o "test_samples/c3-$version-diff.png"
    python spectrogram/scope.py @pair --low 90 --high 1090 --diff --start 3.6 --duration 2 -o "test_samples/c3-$version-bass-diff.png"
}
python spectrogram/c3_diff.py test_samples/yamaca-c3-studio-grand-v4.wav
python spectrogram/c3_listen.py --diff
```

Open `test_samples/c3-diff-listen.html` beside both full comparison PNGs. The page embeds the clips and displays the difference panels at the same scale. Keys 1, 2 and 3 select recording, v3 and v4 respectively. The two maps share the playhead. The C3 analysis prints matched regions on the original FFT grid with 10 ms hops. Bias is reference minus measured. The percentile columns subtract percentiles of the two distributions in each region. The last two columns count differences over 6 dB in each direction as percentages.
