import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
import wave

import numpy as np

from note_guess import RATE, extract, generate, fit_strengths, pcm


class NoteGuessTests(unittest.TestCase):
    t = np.arange(RATE)/RATE

    def tone(self, hz):
        return np.sin(2*np.pi*hz*self.t).astype('f')

    def test_silence(self):
        self.assertEqual(extract(np.zeros((RATE, 1))), [])

    def test_stereo_repeats(self):
        t = self.t
        y = self.tone(440)*(((t>.1)&(t<.4))|(t>.6))
        events = extract(np.column_stack((y, -y)))
        self.assertEqual(len(events), 2)
        for event, onset in zip(events, [.1,.6]):
            self.assertAlmostEqual(event['start'], onset, delta=.015)
            self.assertGreater(event['end'], event['start'])
            choices = event['choices']
            self.assertEqual(choices[0]['note'], 'A4')
            self.assertEqual(len({c['note'] for c in choices}), 5)
            self.assertAlmostEqual(sum(c['weight'] for c in choices), 1, places=4)

    def test_octave_needs_independent_evidence(self):
        low, high = self.tone(220), self.tone(440)
        together = (low + .8*high + .14*self.tone(660))[:, None]
        self.assertEqual([e['choices'][0]['note'] for e in extract(together)], ['A3'])
        split = extract(np.column_stack((low, high)))
        self.assertEqual([e['choices'][0]['note'] for e in split], ['A3','A4'])
        for event in split:
            self.assertAlmostEqual(sum(c['weight'] for c in event['choices']), 1, places=4)

    def test_restrike_over_decay(self):
        t = self.t
        x = self.tone(440)*(np.exp(-5*t)+(t>.43)*np.exp(-5*(t-.43)))
        attacks = extract(x[:, None])
        self.assertEqual([e['choices'][0]['note'] for e in attacks], ['A4','A4'])
        self.assertAlmostEqual(attacks[1]['start'], .43, delta=.04)
        self.assertLessEqual(attacks[0]['end'], attacks[1]['start'])

    def test_chord(self):
        x = sum(self.tone(hz) for hz in (261.63,329.63,392))
        events = extract(x[:,None])
        self.assertEqual({e['choices'][0]['note'] for e in events}, {'C4','E4','G4'})

    def test_missing_fundamental(self):
        x = sum(self.tone(hz) for hz in (440,660,880))
        self.assertEqual(extract(x[:,None])[0]['choices'][0]['note'], 'A3')

    def test_dense_missing_bass_and_no_spurious_clip_end(self):
        x = sum(self.tone(36.5*k) for k in (3,4,6,8,9,12,16,20,21))
        events = extract(x[:,None])
        self.assertEqual([e['choices'][0]['note'] for e in events], ['D1'])

    def test_overlapping_attack_and_transition(self):
        for sustain in (True,False):
            x = self.tone(440)*(sustain | (self.t<.5)) + self.tone(659)*(self.t>.5)
            events = extract(x[:,None])
            self.assertEqual([e['choices'][0]['note'] for e in events], ['A4','E5'])
            self.assertAlmostEqual(events[1]['start'], .5, delta=.03)

    def test_piano_fit_accounts_for_an_earlier_sustained_key(self):
        audio = np.zeros_like(self.t)
        events, bank = [], {}
        for midi, hz, start, gain in [(69,440,0,.3),(76,659.255,.4,.13)]:
            bank[midi] = pcm(self.tone(hz)[:,None]*np.array([.5,.6]))
            offset = round(start*RATE)
            audio[offset:] += gain*self.tone(hz)[:RATE-offset]
            events.append(dict(start=start,end=1,choices=[dict(hz=hz,midi=midi)],
                               strength=.6,edge=False))
        audio *= np.minimum(1,(1-self.t)/.05)
        result = fit_strengths(audio[:,None], events, bank)
        np.testing.assert_allclose(result,[.3,.13],atol=.01)

    def test_listening_page(self):
        with TemporaryDirectory() as tmp:
            source = Path(tmp)/'tone.wav'
            with wave.open(str(source),'wb') as wav:
                wav.setparams((1,2,RATE,0,'NONE',''))
                wav.writeframes((self.tone(440)*10000).astype('<i2').tobytes())
            page = generate(source, source.with_suffix('.html'), .1, .5)
            report = json.loads(page.with_suffix('.json').read_text())
            self.assertEqual(report['duration'], .5)
            self.assertEqual(report['events'][0]['choices'][0]['note'], 'A4')
            self.assertNotIn('/*PAYLOAD*/', page.read_text(encoding='utf8'))
            with self.assertRaises(FileExistsError):
                generate(source, page)


if __name__ == '__main__':
    unittest.main()
