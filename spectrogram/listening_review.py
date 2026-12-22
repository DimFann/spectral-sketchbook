"""Combine the three local C3 focus listening pages without re-rendering audio."""
import argparse
import base64
import hashlib
from html.parser import HTMLParser
import json
from pathlib import Path

import numpy as np


class TakeNames(HTMLParser):
    inside = False

    def __init__(self):
        super().__init__()
        self.names = []

    def handle_starttag(self, tag, attrs):
        if tag == 'nav':
            self.inside = True

    def handle_endtag(self, tag):
        if tag == 'nav':
            self.inside = False

    def handle_data(self, data):
        if self.inside and data.strip():
            self.names.append(data.split(maxsplit=1)[1])


def build(directory):
    tests = []
    for label, title in [('showroom', 'Showroom'), ('treble', 'Treble End'), ('close', 'Close')]:
        text = (directory / (label+'.html')).read_text(encoding='utf8')
        names = TakeNames()
        names.feed(text.split('</nav>')[0]+'</nav>')
        def payload(marker):
            return json.JSONDecoder().raw_decode(text, text.index(marker)+len(marker))[0]
        takes = payload('const takes=')
        descriptions = payload('const notes=')
        if not len(names.names) == len(takes) == len(descriptions) == 7:
            raise ValueError(f'Expected seven named takes in {label}')
        tests.append(dict(title=title, names=names.names, descriptions=descriptions, takes=takes))
    return write_review(directory,tests)


def write_review(directory, tests, **metadata):
    audio = {}
    for test in tests:
        takes = test['takes']
        for take in takes:
            pcm = take.pop('pcm')
            key = hashlib.sha256(pcm.encode()).hexdigest()
            audio[key] = pcm
            take['key'] = key
        ref = np.frombuffer(base64.b64decode(audio[takes[0]['key']]), '<i2')
        ref = np.pad(ref.astype(float),(0,(-len(ref))%800))
        peaks = np.abs(ref.reshape(800,-1)).max(axis=1)
        test['peaks'] = np.rint(100*np.sqrt(peaks/max(peaks.max(),1))).astype(int).tolist()
    data = json.dumps(dict(audio=audio,tests=tests,**metadata),allow_nan=False,
                      separators=(',',':')).replace('<',r'\u003c')
    template = Path(__file__).with_name('listening_review.html').read_text(encoding='utf8')
    page = directory/'review.html'
    page.write_text(template.replace('/*DATA*/',data), encoding='utf8')
    return page


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory',type=Path,nargs='?',default=Path('test_samples/c3-focus'))
    print(build(parser.parse_args().directory))
