"""Measure note_guess against an annotated corpus without using guesses to label it."""
import argparse
import json
from pathlib import Path

from note_guess import detect, timeline
from scope import read_audio


def matches(notes, guesses, tolerance_ms, rank):
    """Maximum one-to-one matching. A candidate list represents one attack."""
    edges = []
    for n in notes:
        nearby = []
        for j, g in enumerate(guesses):
            delta = abs(n['onset_ms'] - round(1000*g['start']))
            if delta <= tolerance_ms and any(c['midi'] == n['midi'] for c in g['choices'][:rank]):
                nearby.append((delta, j))
        edges.append(sorted(nearby))
    assigned = {}

    def claim(i, visited):
        for _, j in edges[i]:
            if j in visited:
                continue
            visited.add(j)
            if j not in assigned or claim(assigned[j], visited):
                assigned[j] = i
                return True
        return False

    for i in sorted(range(len(notes)), key=lambda k: len(edges[k])):
        claim(i, set())
    return set(assigned.values())


def evaluate(corpus, sensitivity, tolerance_ms, preset=None, renderer=None):
    if preset:
        from preset_fit import refine, render_bank, templates
        bank = templates(render_bank(renderer,preset))
    clips = json.loads((corpus/'annotations.json').read_text(encoding='utf8'))
    rows = []
    for clip in clips:
        notes = clip['notes']
        supported = [n for n in notes if n['alignment']=='supported']
        x = read_audio(corpus/'clips'/(clip['id']+'.wav'), 0, clip['duration_s'])
        starts, mag = timeline(x,sensitivity)
        guesses = detect(x,starts,mag)
        if preset:
            guesses = refine(x,guesses,bank,mag)
        first = matches(notes, guesses, tolerance_ms, 1)
        five = matches(notes, guesses, tolerance_ms, 5)
        rows.append(dict(id=clip['id'], notes=len(notes), guesses=len(guesses),
                         top1=len(first), top5=len(five), supported=len(supported),
                         supported_top1=len(matches(supported, guesses, tolerance_ms, 1)),
                         supported_top5=len(matches(supported, guesses, tolerance_ms, 5)),
                         missed_top1=[n for i,n in enumerate(notes) if i not in first]))
    totals = {k:sum(row[k] for row in rows)
              for k in ('notes','guesses','top1','top5','supported','supported_top1','supported_top5')}
    return dict(preset=preset, sensitivity=sensitivity, tolerance_ms=tolerance_ms, totals=totals, clips=rows)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('corpus', type=Path)
    parser.add_argument('--sensitivity', type=float, default=1)
    parser.add_argument('--tolerance-ms', type=int, default=60)
    parser.add_argument('--output', type=Path)
    parser.add_argument('--preset', help='Evaluate the optional preset chord proposals')
    parser.add_argument('--renderer', type=Path, default=Path('build/Release/stroke_performance_bench.exe'))
    args = parser.parse_args()
    if args.tolerance_ms < 0 or not 0 < args.sensitivity <= 5:
        parser.error('Use nonnegative tolerance and sensitivity in (0, 5]')
    report = evaluate(args.corpus, args.sensitivity, args.tolerance_ms, args.preset, args.renderer)
    print('clip                 score guesses top1 top5   supported top1 top5')
    for r in report['clips'] + [dict(id='total', **report['totals'])]:
        print(f"{r['id']:20} {r['notes']:5} {r['guesses']:6} {r['top1']:4} {r['top5']:4}"
              f"   {r['supported']:9} {r['supported_top1']:4} {r['supported_top5']:4}")
    if args.output:
        args.output.write_text(json.dumps(report, indent=2), encoding='utf8')
