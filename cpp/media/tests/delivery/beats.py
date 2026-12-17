"""Private variable-length beat fixtures. Never invokes a renderer or child."""
from dataclasses import replace
from itertools import product
import os
from pathlib import Path
import resource
import sys
from tempfile import TemporaryDirectory

sys.path.insert(0, str(Path(__file__).resolve().parent))
from beats_io import Cold, edit, chain, references


def check_plans():
    # Exhaust all ways to choose strictly increasing old locations or
    # a reread, including repeated source keys and repeated demands.
    for src in (('a','b','a','c'), ('b','c','a'), ('a',)):
        weights = [dict(a=3,b=12,c=5)[x] for x in src]
        for want in product('abcd',repeat=4):
            rows = [[i for i,k in enumerate(src) if k==key] for key in want]
            best = 0
            for choices in product(*[[-1]+r for r in rows]):
                used = [i for i in choices if i>=0]
                if used == sorted(set(used)):
                    best = max(best,sum(weights[i] for i in used))
            got = chain(rows,weights)
            assert all(i in rows[j] for j,i in got.items())
            used = [got[j] for j in sorted(got)]
            assert used == sorted(set(used)) and sum(weights[i] for i in used)==best
    print('planner ok',flush=True)


def refuse(root, why, fn):
    path = root/(why+'.mkv')
    try:
        fn(path)
    except ValueError as e:
        assert str(e) == why and not path.exists(), (why,e)
        print('refused',why,flush=True)
    else:
        raise AssertionError(why)


def run(root,rgb):
    # Each pair denotes a contiguous run of synthetic frame labels.
    # Only a complete (start, length) match counts. Change one beat's length
    # without changing its opening picture, not just its destination index.
    a,b,c,d,e,x = (0,2),(5,6),(12,3),(18,1),(23,4),(30,1)
    seed = (a,b,c,d,e)
    insert = (a,x,b,c,d,e)
    reorder = (e,b,c,b,(0,3),d)
    cold = Cold(root,rgb)
    old = references(cold,seed,root/'old.mkv')
    for j,(beats,fresh,again) in enumerate(((insert,1,0),(reorder,3,2))):
        gold = references(cold,beats,root/f'gold{j}.mkv')
        new,stats = edit(cold,old,beats,gold,root/f'edit{j}.mkv')
        assert stats['fresh']==fresh and stats['reread_beats']==again
        assert stats['old']==old.path.stat().st_size and stats['checked']==new.path.stat().st_size
        assert new.rows and new.payloads()==gold.payloads()
        print('beat',rgb,j,stats,flush=True)
        if j and not rgb:
            def attempt(path, seed=old, ref=gold):
                edit(cold,seed,beats,ref,path)
            # An unused deleted beat still belongs to the file identity.
            deleted = old.rows[2]
            at = deleted.offset + deleted.size//2
            with old.path.open('r+b',buffering=0) as fd:
                byte = os.pread(fd.fileno(),1,at)
                assert os.pwrite(fd.fileno(),bytes([byte[0]^1]),at)==1
                try:
                    refuse(root,'seed changed',attempt)
                finally:
                    assert os.pwrite(fd.fileno(),byte,at)==1
            # A plausible offset with correct lengths is not evidence.
            rows = list(old.rows)
            rows[-1] = replace(rows[-1],offset=rows[-1].offset-1)
            refuse(root,'reread digest',lambda p: attempt(p,replace(old,rows=tuple(rows))))
            rows = list(gold.rows)
            rows[-1] = replace(rows[-1],digest=bytes(32))
            refuse(root,'packet stream',lambda p: attempt(p,ref=replace(gold,rows=tuple(rows))))
        old = new
    # Duplicate B occurs twice in this source. Can use both forward.
    final = (b,c,b,d)
    gold = references(cold,final,root/'gold-final.mkv')
    new,stats = edit(cold,old,final,gold,root/'edit-final.mkv')
    assert stats['fresh']==stats['reread_beats']==0
    print('beat',rgb,2,stats,flush=True)


if __name__ == '__main__':
    if not __debug__:
        raise RuntimeError('requires checks')
    check_plans()
    for rgb in (False,True):
        with TemporaryDirectory(dir=os.environ['PALLADION_RUNTIME_DIR']) as root:
            run(Path(root),rgb)
    print('maxrss KiB',resource.getrusage(resource.RUSAGE_SELF).ru_maxrss)
