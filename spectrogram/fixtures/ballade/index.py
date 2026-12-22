from pathlib import Path
import json
import csv
d=Path(__file__).resolve().parent
data=dict(clips=json.loads((d/'annotations.json').read_text()),
          pages=list(csv.DictReader((d/'pages.csv').open())),
          results=json.loads((d/'baseline.json').read_text())['clips'])
template=(d/'review.html.in').read_text(encoding='utf8')
(d/'index.html').write_text(template.replace('/*DATA*/',json.dumps(data).replace('<',r'\u003c')), encoding='utf8')
