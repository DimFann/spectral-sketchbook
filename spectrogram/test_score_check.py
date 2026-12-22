import unittest
from score_check import matches


def event(start, *keys):
    return dict(start=start, choices=[dict(midi=k) for k in keys])


class ScoreCheckTests(unittest.TestCase):
    def test_one_event_cannot_cover_both_octaves(self):
        notes = [dict(onset_ms=200, midi=k) for k in (48, 60)]
        guess = event(.2, 48, 60)
        self.assertEqual(len(matches(notes, [guess], 60, 5)), 1)
        self.assertEqual(len(matches(notes, [guess, event(.21, 48)], 60, 5)), 2)
        self.assertEqual(len(matches(notes, [guess, event(.21, 48)], 60, 1)), 1)

    def test_repeated_keys_and_timing(self):
        notes = [dict(onset_ms=t, midi=60) for t in (100, 175)]
        self.assertEqual(len(matches(notes, [event(.120,60), event(.05,60)], 60, 1)), 2)
        self.assertFalse(matches(notes, [event(.236,60), event(.1,72)], 60, 1))
        self.assertEqual(matches(notes, [event(.235,60)], 60, 1), {1})


if __name__ == '__main__':
    unittest.main()
