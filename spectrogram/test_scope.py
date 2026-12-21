"""Exercise signed map direction and scale with a known broadband pair."""
import json
from pathlib import Path
import tempfile
import unittest
import wave
import numpy as np
from PIL import Image
from scope import RATE, render


class DifferenceTests(unittest.TestCase):
    def test_gain(self):
        with tempfile.TemporaryDirectory() as folder:
            base = Path(folder)
            samples = np.random.default_rng(15).integers(-8000, 8000, RATE, dtype='<i2')
            paths = [base / 'loud.wav', base / 'soft.wav']
            for path, gain in zip(paths, [2, 1]):
                with wave.open(str(path), 'wb') as stream:
                    stream.setparams((1, 2, RATE, 0, 'NONE', ''))
                    stream.writeframes((samples * gain).astype('<i2').tobytes())
            for pair, sign in [(paths, 1), (paths[::-1], -1), (paths[:1]*2, 0)]:
                png = render(pair, base / 'gain.png', window=512, floor=-150, diff=True)
                data = json.loads(png.with_suffix('.json').read_text())['difference']
                delta = 20*np.log10(2)
                self.assertAlmostEqual(data['first_minus_second_db'], sign*delta, places=4)
                self.assertAlmostEqual(data['mean_absolute_db'], abs(sign)*delta, places=4)
                with Image.open(png) as image:
                    r, g, b = image.getpixel((2048, 3100))
                    if sign == 0:
                        self.assertEqual((r, g, b), (8, 14, 26))
                    else:
                        self.assertGreater(sign*(r-b), 0)

    def test_diff_requires_pair(self):
        with self.assertRaises(ValueError):
            render(['one.wav'], 'unused.png', diff=True)


if __name__ == '__main__':
    unittest.main()
