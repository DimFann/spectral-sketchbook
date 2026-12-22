import unittest
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest.mock import patch

import numpy as np
from attack_match import RATE, fit, isolate, level, window


def tone(hz, n=4800):
    signal = np.sin(2*np.pi*hz*np.arange(n)/RATE)
    return np.column_stack([signal, -signal])


class AttackTests(unittest.TestCase):
    def test_sustain(self):
        prior = tone(220, 14400)
        self.assertLess(np.linalg.norm(isolate(prior, 9600, 4800)), 1e-5)
        prior[9600:] += tone(440)
        self.assertGreater(np.linalg.norm(isolate(prior, 9600, 4800)), 50)

    def test_level(self):
        self.assertAlmostEqual(level(tone(440)*2)-level(tone(440)), 6.0206, places=3)
        self.assertLess(level(tone(80)), level(tone(440)))

    def test_bounce(self):
        def render(bench, path, preset, seconds, controls):
            _, _, hz, pressure = map(float, path.read_text().split())
            return tone(hz)*pressure

        event = dict(options=[dict(note='G4', hz=392, midi=67, weight=.51),
                              dict(note='A4', hz=440, midi=69, weight=.49)])
        target = tone(444)*window(4800)*.72
        with TemporaryDirectory() as folder, patch('attack_match.probe', render):
            result, adjusted, strike = fit(target, event, None, 'Test', Path(folder)/'score')
        self.assertEqual(result['note'], 'A4')
        self.assertAlmostEqual(result['hz'], 444, delta=.5)
        self.assertAlmostEqual(result['strength'], .72, delta=.01)
        self.assertAlmostEqual(level(adjusted), level(target), places=5)
        self.assertAlmostEqual(level(strike), level(target), delta=.1)


if __name__ == '__main__':
    unittest.main()
