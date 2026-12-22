import unittest
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest.mock import patch

import numpy as np

from preset_fit import MIDI, PITCH, RATE, chord, local_edits, reconstruct, score_rows


def event(start,key):
    return dict(start=start,end=.5,choices=[dict(midi=key,hz=float(PITCH[key-21]))],
                review=[],strength=.4,edge=False)


class PresetFitTests(unittest.TestCase):
    def test_chord_recovers_extra_key_and_rejects_weak_partial(self):
        rows = np.eye(88)
        target = rows[39]+.55*rows[43]+.08*rows[51]
        self.assertEqual(chord(target,rows,{60,72}),[60,64])
        self.assertEqual(chord(np.zeros(88),rows,{60}),[])

    def test_edits_can_retain_one_chord_and_replace_another(self):
        original = [event(0,60),event(.25,62)]
        proposal = [event(0,61),event(.25,64)]
        losses = dict(original=np.r_[np.zeros(20),np.ones(20)],
                      assisted=np.r_[np.ones(20),np.zeros(20)])
        self.assertEqual(local_edits(original,proposal,losses,.5),[original[0],proposal[1]])

    @patch('preset_fit.fit_strengths',return_value=[.3,.5])
    def test_restrike_caps_previous_hold_without_mutating_guesses(self,fit):
        notes = [event(0,60),event(.2,60)]
        rows = score_rows(None,notes,{})
        self.assertEqual(rows[0][1],.2)
        self.assertEqual(notes[0]['end'],.5)

    def test_compare_scores_and_protect_existing_output(self):
        t = np.arange(RATE//4)/RATE
        bank = {int(k):np.repeat((.2*np.sin(2*np.pi*f*t))[:,None],2,axis=1)
                for k,f in zip(MIDI,PITCH)}
        x = bank[69]
        with TemporaryDirectory() as folder, patch('preset_fit.probe',return_value=x):
            out = Path(folder)/'trial'
            report = reconstruct(x,None,'test',bank,out)
            self.assertEqual(report['selected'],'original')
            self.assertEqual((out/'selected.txt').read_bytes(),(out/'original.txt').read_bytes())
            self.assertTrue((out/'local.wav').exists())
            with self.assertRaises(FileExistsError):
                reconstruct(x,None,'test',bank,out)


if __name__=='__main__':
    unittest.main()
