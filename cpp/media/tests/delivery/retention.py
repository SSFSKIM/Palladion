"""Packet retention work model for automatic colour-only cut proposals."""
import csv
from itertools import combinations, product
from pathlib import Path
from typing import NamedTuple
import sys


class Cut(NamedTuple):
    start: int
    length: int
    proposed: int
    used: int
    slots: int
    dominated: int
    holds: int
    same: int


def controls():
    # Compare dominance with the *complete* set of possible next winners,
    # not just the particular queries in the film.
    hints = [(),(0,),(1,),(0,0),(0,1),(1,0),(1,1)]
    for history in product(hints,repeat=4):
        winners = {max(range(4),key=lambda i:(sum(x==y for x,y in zip(query,history[i])),i))
                   for query in hints}
        live = set()
        for i,hint in enumerate(history):
            live = {k for k in live if hint[:len(history[k])]!=history[k]} | {i}
        assert winners==live

    # Tiny offline oracle. Enumerate every voluntary refusal, then compute
    # the required live roots *backwards* from the chosen future accesses.
    # Symbols stand for complete shapes, not their slice counts.
    rows = [
        Cut(0,6,0,0,225,0,0,0),
        Cut(6,6,1,1,0,0,1,0),
        Cut(12,6,2,2,17,0,2,0),
        Cut(18,6,2,2,17,0,3,1),
        Cut(24,6,4,4,17,0,5,0),
        Cut(30,6,3,3,0,0,9,0),
        Cut(36,6,3,3,38,0,17,0),
        Cut(42,3,2,2,46,0,5,0),
    ]
    for limit in range(5):
        costs = []
        for take in product(*[((False,True) if r.used else (False,)) for r in rows]):
            roots = []
            cross = [set() for _ in rows]
            work = codec = misses = 0
            previous = None
            for i,(hit,r) in enumerate(zip(take,rows)):
                shape = 'feaahejk'[i] if hit else 'f'
                cells = 36*(r.slots if hit else 225)
                misses += int(r.used>0 and not hit)
                origin = i
                if hit:
                    root = roots[i-r.used]
                    for k in range(root,i):
                        cross[k].add(root)
                    if not r.slots:
                        origin = root
                roots.append(origin)
                for k in range(r.length):
                    if previous != shape or not r.holds & (1<<k):
                        work += cells
                    codec += cells
                    previous = shape
            if max(map(len,cross))<=limit:
                costs.append((work,codec,misses))
        assert offline(rows,limit)==min(costs)
    print('controls ok',flush=True)


def fee(cost,r,prev_full,hit):
    full = not hit
    # A hold internal to the cut always has the same shape. Across a
    # boundary, use the true equality bit unless we forced a dense arm.
    same = prev_full if full else (not prev_full and r.same)
    stages = r.length-r.holds.bit_count()+int(bool(r.holds&1) and not same)
    cells = 36*(225 if full else r.slots)
    read,codec,misses = cost
    return read+cells*stages,codec+cells*r.length,misses+int(r.used>0 and not hit)


def advance(groups,r,prune):
    # Each group is one backing shared by logical ages (bit 0 = one
    # earlier). Full and sparse create new backing; clean aliases.
    source = 1<<(r.used-1) if r.used else 0
    hit = any(g & source for g in groups)
    alias = hit and not r.slots
    keep = ~r.dominated if prune else -1
    out = []
    for g in groups:
        h = (g & keep)<<1 & 15
        if alias and g & source:
            h |= 1
        if h:
            out.append(h)
    if not alias:
        out.append(1)
    return hit,tuple(sorted(out))


def offline(rows,limit):
    # Up to four disjoint nonempty 4-bit alias masks. No source reload
    # or new donor. Permit voluntary full fallback even on a hit.
    states = {((),True):(0,0,0)}
    for r in rows:
        nxt = {}
        for (live,prev_full),cost in states.items():
            available,groups = advance(live,r,True)
            for hit in ([True,False] if available else [False]):
                after = groups
                if available and not hit and not r.slots:
                    after = advance(live,r._replace(used=0),True)[1]
                candidate = fee(cost,r,prev_full,hit)
                for n in range(min(limit,len(after))+1):
                    for kept in combinations(after,n):
                        key = kept,not hit
                        if key not in nxt or candidate<nxt[key]:
                            nxt[key] = candidate
        states = nxt
    return min(states.values())


def online(rows,limit,policy):
    live = ()
    cost = (0,0,0)
    peak = total = logical = 0
    prev_full = True
    for r in rows:
        peak = max(peak,len(live))
        total += len(live)
        logical += sum(g.bit_count() for g in live)
        if limit==4 and r.proposed:
            assert any(g & (1<<(r.proposed-1)) for g in live)
        hit,after = advance(live,r,policy!='all')
        cost = fee(cost,r,prev_full,hit)
        prev_full = not hit
        # Under pressure either protect existing backing until it ages
        # out or prefer the newest representative. Never change the hint.
        if policy=='protect':
            live = tuple(g for g in after if g!=1) if len(after)>limit else after
        else:
            live = tuple(sorted(after,key=lambda g:g&-g)[:limit])
        assert len(live)<=limit
    return cost,(peak,total,logical)


def main(path):
    controls()
    # Independent full-route totals from 0302f64d3:CHOOSE.md.
    expected = {'physics':(1110,8934300,3396060,3436560),
                'illustration':(360,2316600,2028492,2074464),
                'recap':(1439,6285600,1182996,1350432)}
    inputs = {name:[] for name in expected}
    with path.open() as f:
        reader = csv.reader(f)
        assert next(reader)==['shot',*Cut._fields]
        for name,*fields in reader:
            inputs[name].append(Cut(*map(int,fields)))
    for name,rows in inputs.items():
        extent,dense,staged,codec = expected[name]
        assert len(rows)==(extent+5)//6
        for i,r in enumerate(rows):
            assert r.start==6*i and r.length==min(6,extent-r.start)
            assert (1<=r.proposed<=min(4,i)) if i else not r.proposed
            assert r.used in (0,r.proposed)
            assert (0<=r.slots<=46) if r.used else r.slots==225
            assert 0<=r.holds<1<<r.length and (i or not r.holds&1)
            assert 0<=r.dominated<1<<min(i,4)
            assert r.same in (0,1) and (not r.same or i and rows[i-1].slots==r.slots)
        assert online(rows,0,'recent')[0][:2]==(dense,8100*extent)
        for policy in ('all','recent'):
            cost,counts = online(rows,4,policy)
            assert cost==(staged,codec,0)
            print(name,policy,'peak,summed roots,summed descriptors',counts,'work',cost,flush=True)
        for limit in range(1,5):
            best = offline(rows,limit)
            recent,protected = (online(rows,limit,p)[0] for p in ('recent','protect'))
            assert best<=min(recent,protected)
            print(name,limit,'newest',recent,'incumbent',protected,'oracle',best,flush=True)


if __name__ == '__main__':
    if not __debug__:
        raise RuntimeError('requires checks')
    main(Path(sys.argv[1]))
