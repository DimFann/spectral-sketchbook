"""Offline 48 kHz spectrogram viewer and matched-pair measurement tool."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import wave

import numpy as np
from PIL import Image, ImageDraw, ImageFont

RATE = 48000
WIDTH = 3840
BANDS = [20, 90, 250, 500, 1000, 2000, 4000, 8000, 16000, 24000]


def read_audio(path, start, duration):
    offset, count = round(start * RATE), round(duration * RATE)
    try:
        with wave.open(str(path)) as wav:
            if (wav.getframerate() == RATE and wav.getsampwidth() == 2
                    and wav.getnchannels() in (1, 2)):
                wav.setpos(offset)
                data = np.frombuffer(wav.readframes(count), '<i2')
                return data.reshape(-1, wav.getnchannels()).astype('f') / 32768
    except (wave.Error, EOFError):
        pass
    cmd = ['ffmpeg', '-v', 'error', '-ss', str(start), '-i', str(path),
           '-t', str(duration), '-ar', str(RATE), '-ac', '2', '-f', 'f32le', '-']
    try:
        result = subprocess.run(cmd, capture_output=True, creationflags=getattr(
            subprocess, 'CREATE_NO_WINDOW', 0))
    except FileNotFoundError:
        raise ValueError('Install FFmpeg for files other than 48 kHz mono/stereo 16-bit PCM WAV.')
    if result.returncode:
        raise ValueError(result.stderr.decode(errors='replace'))
    return np.frombuffer(result.stdout, '<f4').reshape(-1, 2)


def db(power):
    return 10 * np.log10(np.maximum(power, 1e-16))


def analyze(audio, window, low, high):
    # Mean channel power preserves out-of-phase stereo information.
    nfft = 2 * window
    freq = np.fft.rfftfreq(nfft, 1 / RATE)
    region = np.flatnonzero((freq >= low) & (freq <= high))
    if len(region) < 2:
        raise ValueError('Increase the displayed frequency span.')
    taper = np.hanning(window).astype('f')
    samples = np.pad(audio, ((window // 2, window // 2), (0, 0)))
    frames = np.lib.stride_tricks.sliding_window_view(samples, window, axis=0)
    centers = np.floor((np.arange(WIDTH) + .5) * len(audio) / WIDTH).astype(int)
    pixels = np.empty((WIDTH, len(region)), 'f')
    bands = np.empty((WIDTH, len(BANDS) - 1))
    texture = np.empty((WIDTH, 3))
    ranges = [(90, 720), (720, 2000), (2000, 5000)]
    edges = np.searchsorted(freq, BANDS)
    for pos in range(0, WIDTH, 64):
        chunk = slice(pos, pos + 64)
        fft = np.fft.rfft(frames[centers[chunk]] * taper, nfft)
        power = (np.abs(fft) ** 2).mean(axis=1)
        pixels[chunk] = db(power[:, region] * (2 / taper.sum()) ** 2)
        for i, (a, b) in enumerate(zip(edges, edges[1:])):
            bands[chunk, i] = power[:, a:b].sum(axis=1)
        for i, (a, b) in enumerate(ranges):
            bins = power[:, (freq >= a) & (freq < b)]
            texture[chunk, i] = db(np.median(bins, axis=1)) - db(bins.mean(axis=1))
    bands *= 2 / (nfft * np.sum(taper ** 2))
    valid = (centers >= window // 2) & (centers < len(audio) - window // 2)
    if not valid.any():
        valid[:] = True
    rms = np.mean(audio ** 2)
    stats = dict(rms_dbfs=float(db(rms)), peak_dbfs=float(db(np.max(audio ** 2))),
                 band_dbfs={}, median_to_mean_db={})
    if audio.shape[1] == 2:
        stats['side_mid_db'] = float(db(np.mean((audio[:, 0] - audio[:, 1]) ** 2))
                                     - db(np.mean((audio[:, 0] + audio[:, 1]) ** 2)))
    for i, (a, b) in enumerate(zip(BANDS, BANDS[1:])):
        stats['band_dbfs'][f'{a}-{b}'] = float(db(bands[valid, i].mean()))
    for i, (a, b) in enumerate(ranges):
        stats['median_to_mean_db'][f'{a}-{b}'] = float(np.median(texture[valid, i]))
    return pixels[:, ::-1].T, stats


def font(size):
    for name in ['segoeui.ttf', 'DejaVuSans.ttf']:
        try:
            return ImageFont.truetype(name, size)
        except OSError:
            pass
    return ImageFont.load_default(size)


def palette():
    anchors = np.array([[6, 10, 25], [20, 25, 68], [56, 43, 116], [122, 48, 128],
                        [193, 63, 99], [245, 114, 68], [255, 190, 86], [255, 253, 205]])
    return np.stack([np.interp(np.linspace(0, 7, 256), np.arange(8), c)
                     for c in anchors.T], axis=1).astype('uint8')


def render(paths, output, start=0., duration=10., low=0., high=4000., window=8192,
           floor=-100., ceiling=-20., diff=False):
    if not (0 <= start and 0 < duration <= 120 and 0 <= low < high <= RATE/2
            and -160 <= floor < ceiling <= 10 and len(paths) in (1, 2)):
        raise ValueError('Select one or two files, 0-24000 Hz and up to 120 seconds.')
    if diff and len(paths) != 2:
        raise ValueError('Choose a reference and a comparison clip for the difference view.')
    output = Path(output).with_suffix('.png')
    if any(output.resolve() == Path(p).resolve() or
           output.with_suffix('.json').resolve() == Path(p).resolve() for p in paths):
        raise ValueError('Choose a different output name.')
    audio = [read_audio(p, start, duration) for p in paths]
    count = min(map(len, audio))
    if not count:
        raise ValueError('No audio at the requested time.')
    duration = count / RATE
    height = 1040 if len(paths) == 2 else 2048
    canvas = Image.new('RGB', (4096, 240 + (len(paths) + int(diff)) * (height + 145)), '#0c1222')
    draw = ImageDraw.Draw(canvas)
    lut = palette()
    x = 168
    draw.text((x, 32), 'SPECTROGRAM    /    48 kHz', font=font(44), fill='#e7efff')
    draw.text((x, 103), f'Hann {window} samples    /    {1000*window/RATE:.1f} ms    /    '
              f'{2*window} FFT    /    stereo mean power    /    no gain adjustment',
              font=font(32), fill='#adc0da')
    key = Image.fromarray(lut[None]).resize((1200, 28))
    canvas.paste(key, (2808, 52))
    for i in range(5):
        draw.text((2808+i*300, 95), f'{floor+(ceiling-floor)*i/4:g}', font=font(28), anchor='mt')
    draw.text((2680, 50), 'dBFS', font=font(30))
    report = dict(start_s=start, duration_s=duration, window=window, fft=2*window,
                  low_hz=low, high_hz=high, floor=floor, ceiling=ceiling, files=[])
    def axes(y):
        for i in range(11):
            yy = y + int(height*i/10)
            xx = x + int(WIDTH*i/10)
            draw.text((x-20, yy), f'{high-(high-low)*i/10:g}', font=font(28), anchor='rm')
            draw.text((xx, y+height+16), f'{start+duration*i/10:.3f}', font=font(28), anchor='mt')
            draw.line((x-14, yy, x, yy), '#8592af', 2)
            draw.line((xx, y+height, xx, y+height+12), '#8592af', 2)
        draw.text((35, y-60), 'Hz', font=font(28))
        draw.text((55, y+height+15), 'sec', font=font(28))

    for index, (path, signal) in enumerate(zip(paths, audio)):
        pixels, stats = analyze(signal[:count], window, low, high)
        report['files'].append(dict(file=Path(path).name, **stats))
        y = 240 + index * (height + 145)
        draw.text((x, y-62), Path(path).name[:100], font=font(38), fill='#f6d792')
        draw.text((4008, y-58), f"RMS {stats['rms_dbfs']:.2f} dBFS", font=font(32), anchor='rt')
        levels = np.asarray(Image.fromarray(pixels).resize((WIDTH, height), Image.Resampling.BILINEAR))
        canvas.paste(Image.fromarray(lut[np.clip((levels-floor)*255/(ceiling-floor), 0, 255)
                                          .astype('uint8')]), (x, y))
        axes(y)
        if diff:
            # Compare calibrated scalar images before palette mapping. Keep
            # their display floor but do not clip strong peaks to the ceiling.
            if index == 0:
                delta = np.maximum(levels, floor)
            else:
                delta -= np.maximum(levels, floor)
    if diff:
        y += height + 145
        draw.text((x, y-62), 'Difference    /    first minus second', font=font(38))
        draw.text((1880, y-60), 'First louder   +18 dB', font=font(34), fill='#ffab6a')
        draw.text((2600, y-60), 'Equal   0 dB', font=font(34), fill='#b9c1d2')
        draw.text((3240, y-60), 'Second louder   -18 dB', font=font(34), fill='#59d9ff')
        colors = np.array([[68,208,255], [8,14,26], [255,141,66]])
        table = np.stack([np.interp(np.arange(511), [0,255,510], c) for c in colors.T], axis=1)
        indices = np.rint(np.clip(delta/18, -1, 1)*255+255).astype('uint16')
        canvas.paste(Image.fromarray(table.astype('uint8')[indices]), (x, y))
        axes(y)
        report['difference'] = dict(first_minus_second_db=float(delta.mean()),
            mean_absolute_db=float(np.abs(delta).mean()), above_6db=float((delta>6).mean()),
            below_minus_6db=float((delta< -6).mean()), color_limit_db=18)
    canvas.save(output)
    output.with_suffix('.json').write_text(json.dumps(report, indent=2), encoding='utf8')
    return output


def gui():
    import tkinter as tk
    from tkinter import ttk, filedialog, messagebox
    from concurrent.futures import ThreadPoolExecutor
    root = tk.Tk()
    root.title('Spectrogram  /  Clip comparison')
    box = ttk.Frame(root, padding=22)
    box.pack()
    ttk.Label(box, text='Render one clip or compare two', font=('Segoe UI', 15)).grid(
        row=0, columnspan=2, sticky='w', pady=(0, 12))
    inputs = {}
    for row, (label, name, value) in enumerate([
            ('Start (s)', 'start', 0), ('Duration (s)', 'duration', 10),
            ('Lowest Hz', 'low', 0), ('Highest Hz', 'high', 4000),
            ('Floor (dBFS)', 'floor', -100), ('Ceiling (dBFS)', 'ceiling', -20),
            ('Hann window (samples)', 'window', 8192)], 1):
        ttk.Label(box, text=label).grid(row=row, column=0, sticky='w', pady=4)
        field = ttk.Combobox(box, values=WINDOWS, state='readonly') if name == 'window' else ttk.Entry(box)
        if name == 'window':
            field.set(value)
        else:
            field.insert(0, str(value))
        field.grid(row=row, column=1, sticky='ew')
        inputs[name] = field
    difference = tk.BooleanVar()
    ttk.Checkbutton(box, text='Difference map (pick reference first)', variable=difference).grid(
        row=8, columnspan=2, sticky='w', pady=6)
    pool = ThreadPoolExecutor(1)
    def poll(job):
        if not job.done():
            root.after(100, poll, job)
            return
        button.config(state='normal', text='Choose one or two clips...')
        try:
            path = job.result()
            if sys.platform == 'win32':
                os.startfile(path)
            else:
                messagebox.showinfo('Saved', str(path))
        except Exception as exc:
            messagebox.showerror('Spectrogram', str(exc))
    def choose():
        if difference.get():
            first = filedialog.askopenfilename(title='Choose reference')
            if not first:
                return
            second = filedialog.askopenfilename(title='Choose comparison')
            if not second:
                return
            paths = (first, second)
        else:
            paths = filedialog.askopenfilenames(title='Select one or two audio clips')
        if not paths:
            return
        if len(paths) > 2:
            return messagebox.showerror('Spectrogram', 'Choose up to two files.')
        try:
            opts = {k: (int if k == 'window' else float)(v.get()) for k,v in inputs.items()}
        except ValueError:
            return messagebox.showerror('Spectrogram', 'Enter numbers for all fields.')
        output = filedialog.asksaveasfilename(defaultextension='.png', filetypes=[('PNG', '*.png')])
        if output:
            button.config(state='disabled', text='Rendering...')
            poll(pool.submit(render, paths, output, diff=difference.get(), **opts))
    button = ttk.Button(box, text='Choose one or two clips...', command=choose)
    button.grid(row=9, columnspan=2, sticky='ew', pady=(18, 5))
    ttk.Label(box, text='Saves a 4096 px PNG and JSON measurements.').grid(row=10, columnspan=2)
    root.mainloop()


WINDOWS = [512, 1024, 2048, 4096, 8192, 16384]
if __name__ == '__main__':
    if len(sys.argv) == 1:
        gui()
    else:
        parser = argparse.ArgumentParser(description=__doc__)
        parser.add_argument('paths', nargs='+')
        parser.add_argument('-o', '--output', required=True)
        parser.add_argument('--diff', action='store_true', help='Add signed difference panel for a pair')
        parser.add_argument('--window', type=int, choices=WINDOWS, default=8192)
        for name, default in [('start', 0), ('duration', 10), ('low', 0), ('high', 4000),
                              ('floor', -100), ('ceiling', -20)]:
            parser.add_argument('--'+name, type=float, default=default)
        render(**vars(parser.parse_args()))
