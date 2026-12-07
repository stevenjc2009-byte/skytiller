"""Is the committed art what tools/gen_art.py makes today? (-auart 2026-12-07: docs/art/preview_*.png had gone
stale, last regenerated three sprite batches ago.) Copies the inputs and outputs of gen_art into a scratch
directory, runs it TWICE there (deterministic = the two runs are byte-identical, whatever PYTHONHASHSEED),
then compares the run with the files in the tree: gfx/, docs/art/, assets/, source/gfx/sprites.h,
sprite_names.c and source/sim/part_profile*. Any file that differs is a stale commit, named in the output.
Usage: py -3 -X utf8 tools/art/test_art_clean.py [--sabotage]   exit 1 on failure (about 2 minutes).
--sabotage: changes one sprite in the scratch copy before the compare (must FAIL: proves the check can go red)."""
import filecmp
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
COPY = ['tools', 'gfx', 'docs/art', 'assets', 'source/gfx', 'source/sim']
CHECK = ['gfx', 'docs/art', 'assets', 'source/gfx'] + ['source/sim/part_profile.c', 'source/sim/part_profile.h']


def run(work, seed):
    env = dict(os.environ, PYTHONHASHSEED=str(seed))
    subprocess.run([sys.executable, '-X', 'utf8', str(work / 'tools' / 'gen_art.py')], check=True, env=env,
                   stdout=subprocess.DEVNULL)


def files(base, rels):
    out = []
    for r in rels:
        p = base / r
        out += sorted(f.relative_to(base).as_posix() for f in p.rglob('*') if f.is_file()) if p.is_dir() else [r]
    return out


def main():
    sab = '--sabotage' in sys.argv
    bad = []
    with tempfile.TemporaryDirectory(prefix='art_clean_') as td:
        a, b = Path(td) / 'a', Path(td) / 'b'
        for rel in COPY:
            shutil.copytree(ROOT / rel, a / rel, ignore=shutil.ignore_patterns('__pycache__'))
        run(a, 1)
        shutil.copytree(a, b)
        run(b, 2)
        names = files(a, CHECK)
        names += [n for n in files(a, ['source/sim']) if n.startswith('source/sim/part_profile_') and n.endswith('.inc')]
        for n in names:   # deterministic: two runs, different hash seeds, same bytes
            if not filecmp.cmp(a / n, b / n, shallow=False):
                bad.append(f'NOT DETERMINISTIC: {n}')
        if sab:
            f = a / 'docs/art/preview_rocket.png'
            f.write_bytes(f.read_bytes()[:-1] + b'\x00')
        for n in names:   # fresh run == the committed tree
            if not (ROOT / n).exists() or not filecmp.cmp(a / n, ROOT / n, shallow=False):
                bad.append(f'STALE: {n}')
    for m in bad[:40]:
        print(m)
    print(f'{len(names)} files compared, {len(bad)} problems')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
