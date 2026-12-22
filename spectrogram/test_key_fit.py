"""Regressions for the keyed fitter and its real preferences round trip."""
from pathlib import Path
import subprocess
import tempfile
import unittest

import numpy as np

from key_fit import BASES, export, proposals, shortlist
from key_metrics import measurements, evaluate, passages
from fit_patch import probe
from scope import RATE, read_audio

BENCH = Path('build/Release/stroke_performance_bench.exe')


class KeyFitTests(unittest.TestCase):
    def setUp(self):
        t = np.arange(RATE)/RATE
        self.tone = np.sin(2*np.pi*440*t)*np.exp(-6*t)
        self.score = np.array([[0,.7,440,.45]])
        self.source = self.tone+.1*np.sin(2*np.pi*880*t)*np.exp(-6*t)

    def measure(self, y):
        return measurements(np.column_stack([y,y]),self.score)

    def test_common_gain(self):
        x,y = self.measure(self.source),self.measure(.3*self.source)
        stats,_,_ = evaluate(x,y,self.score)
        self.assertAlmostEqual(stats['loss'],0)
        np.testing.assert_allclose(passages(x,y),0,atol=1e-8)

    def test_loud_second_harmonic(self):
        a = self.measure(self.source)
        b = self.measure(self.tone+4*(self.source-self.tone))
        metrics,delta,_ = evaluate(a,b,self.score)
        self.assertGreater(delta[0,1],10)
        self.assertLess(abs(delta[0,0]),1)
        self.assertGreater(metrics['overtones_db'],metrics['attack_db'])

    def test_persistent_tail(self):
        a = self.measure(self.source)
        b = self.measure(self.source+.04*np.sin(2*np.pi*500*np.arange(RATE)/RATE))
        metrics,_,_ = evaluate(a,b,self.score)
        self.assertGreater(metrics['quiet_db'],3)
        self.assertGreater(metrics['between_db'],0)

    def test_shortlist(self):
        trials = [dict(index=i,stage=str(i),metrics=dict(loss=i),clipped=i==2) for i in range(9)]
        picks = shortlist(trials,trials[6],trials[0])
        self.assertEqual([x['index'] for x in picks],[6,0,1,3,4,5])

    @unittest.skipUnless(BENCH.exists(),'Requires the Release preview renderer')
    def test_factory_controls_and_export(self):
        with tempfile.TemporaryDirectory() as path:
            d = Path(path)
            score = d/'score.txt'
            np.savetxt(score,self.score)
            for base in BASES:
                params = {}
                for _,options in proposals(base):
                    params.update(options[0])
                with self.subTest(base=base):
                    export(BENCH,d,dict(base=base,controls=params),'Test patch')
                    self.assertTrue((d/'preset.ini').read_text().startswith('instrument.custom='))
            subprocess.run([BENCH,'--preset-score',score,d/'preset.ini',d/'check','1'],check=True)
            expected = probe(BENCH,score,base,1,params)
            sample = read_audio(d/'check.wav',0,1)
            np.testing.assert_allclose(sample,expected[:len(sample)],atol=3/32768)
            self.assertTrue((d/'check.ssk').is_file())


if __name__=='__main__':
    unittest.main()
