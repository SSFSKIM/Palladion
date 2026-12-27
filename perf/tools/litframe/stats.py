"""Study 18 mirror counters, per frame after the first four. Aggregate by source alpha."""
from collections import Counter
from pathlib import Path
import argparse


def read(path):
    data = {}
    text = path.read_text()
    assert "[  PASSED  ] 1 test." in text, path
    for line in text.splitlines():
        if line.startswith('frame '):
            frame = int(line.split()[1])
            data[frame] = {}
        elif line == 'again':
            data[frame].clear()
        elif line.startswith('stat '):
            _, kind, offset, node, *words = line.split()
            assert len(words) == 176, line
            data[frame][kind, offset, node] = list(map(int, words))
    assert data and all(data.values()), path
    return data


def report(directory, table):
    data = read(directory / 'ref.log')
    frames = list(data)[4:]
    assert frames
    if table:
        print(f'| {directory.name} {frames[0]}–{frames[-1]} | α < .1 | .1 ≤ α < .25 | .25 ≤ α < .5 | α ≥ .5 |')
        print('|---|---:|---:|---:|---:|')
    for kind in ('all', 'engine.mirror_record', 'engine.mirror_rays', 'engine.sky_mirror'):
        sums = Counter()
        for frame in frames:
            for key, row in data[frame].items():
                if kind == 'all' or key[0] == kind:
                    sums.update(dict(enumerate(row)))

        def slots(start):
            return [round(sums[j] / len(frames)) for j in range(start, start+4)]

        def show(label, start):
            print('| ' + label + ' | ' + ' | '.join(f'{x:,}' for x in slots(start)) + ' |')

        if not table:
            print(directory.name, kind, 'asked', slots(4),
                  'primary rays', slots(8), 'zero weights over the run', sums[115])
        if kind != 'all':
            continue
        if table:
            show('First surfaces asking', 4)
            show('Rays started', 8)
        for step in range(8):
            if table:
                for name, base in [('shaded', 12), ('lamp samples', 44), ('rays onward', 76)]:
                    show(f'{step+1}: {name}', base + 4*step)
            else:
                print('hit', step+1, 'shaded', slots(12+4*step), 'lamp samples', slots(44+4*step), 'rays onward', slots(76+4*step))
    if table:
        print()


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--table', action='store_true')
    parser.add_argument('logs', nargs='+', type=Path)
    args = parser.parse_args()
    for arg in args.logs:
        report(arg, args.table)
