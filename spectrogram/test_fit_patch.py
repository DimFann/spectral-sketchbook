"""Check level independence and stereo sensitivity of the patch comparison."""
import unittest

import numpy as np

from fit_patch import RATE, compare, features


class PatchComparisonTests(unittest.TestCase):
    def test_common_gain_and_channel_swap(self):
        samples = np.random.default_rng(21).normal(size=(RATE//2,1))
        stereo = samples * np.array([.1,.2])
        ref = features(stereo)
        np.testing.assert_allclose(compare(ref,features(stereo*.5)),0,atol=1e-9)
        error, texture, balance, *bands = compare(ref,features(stereo[:,::-1]))
        self.assertAlmostEqual(error,0)
        self.assertAlmostEqual(texture,0)
        self.assertAlmostEqual(balance,40*np.log10(2))
        np.testing.assert_allclose(bands,0,atol=1e-9)

    def test_unusable_regions(self):
        for audio in [np.zeros((RATE,2)),np.ones((120,1))]:
            with self.assertRaises(ValueError):
                features(audio)


if __name__ == '__main__':
    unittest.main()
