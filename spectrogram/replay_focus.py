"""Rebuild the three historical C3 Focus comparisons from strokes and two local recordings."""
import argparse
import json
from pathlib import Path

import numpy as np

from c3_seat import describe
from fit_patch import probe
from listening_review import write_review
from scope import RATE, read_audio


def rebuild(sources, renderer, output):
    fixtures = Path(__file__).parent/'fixtures'/'c3'
    tests = json.loads((fixtures/'focus.json').read_text())
    output.mkdir(parents=True,exist_ok=False)
    for test in tests:
        print(test['title'],flush=True)
        ref = read_audio(sources/test['source'],0,10)
        if ref.shape!=(10*RATE,2):
            raise ValueError('Expected the original stereo recording, at least ten seconds')
        test['takes'] = [describe(ref)]
        for index,group in enumerate(test.pop('groups')):
            # Prior comparison used float32 summing. Focus used float64.
            take = np.zeros_like(ref,dtype=float if index else np.float32)
            for part in group:
                take += probe(renderer,fixtures/part['score'],test['preset'],10,part['controls'])
            # Reproduce the quantization used for the original listening WAVs.
            take = np.rint(take*32767/max(1.,abs(take).max()/.98))/32768
            test['takes'].append(describe(take.astype('f')))
    return write_review(output,tests)


if __name__=='__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--sources',type=Path,default=Path('test_samples'))
    p.add_argument('--renderer',type=Path,default=Path('build/Release/stroke_performance_bench.exe'))
    p.add_argument('--output',type=Path,required=True)
    args = p.parse_args()
    print(rebuild(args.sources,args.renderer,args.output))
