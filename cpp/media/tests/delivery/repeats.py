"""Exact prefix-class screen on an already verified 1920x1080 FFV1 file."""
from argparse import ArgumentParser
from collections import Counter
from hashlib import sha256
import json
import os
from pathlib import Path
from subprocess import PIPE, Popen

W,H = 1920,1080
GRIDS = {100:10,225:15,450:30}


def pieces(frame, rgb, n):
    cols = GRIDS[n]
    w, h = W//cols, H//(n//cols)
    pitch = W*(4 if rgb else 1)
    width = w*(4 if rgb else 1)
    for top in range(0,H,h):
        for x in range(0,pitch,width):
            rows = [frame[y*pitch+x:y*pitch+x+width] for y in range(top,top+h)]
            if not rgb:
                rows.extend(frame[y*W+x:y*W+x+w] for y in range(H+top//2,H+(top+h)//2))
            yield b''.join(rows)


def solid(piece, rgb):
    if rgb:
        return piece[:4] if piece == piece[:4]*(len(piece)//4) else None
    y = len(piece)*2//3
    value = piece[:1]+piece[y:y+2]
    return value if piece == value[:1]*y+value[1:]*(y//4) else None


class Counts:
    def __init__(self, rgb, n, count, cut):
        self.rgb, self.n, self.count, self.cut = rgb,n,count,cut
        self.t = 0
        self.work = Counter()
        self.parts = []
        self.previous = None

    def visit(self, raw):
        i = self.t%self.cut
        length = min(self.cut,self.count-self.t+i)
        if not i:
            self.labels = [0]*self.n
            self.multiplicity = {0:self.n}
            self.uniform = [None]*self.n
            self.widths = []
            self.trajectory = [[] for _ in range(self.n)]
        # Python hashes only locate candidates: bytes equality decides.
        classes, labels = {}, []
        for j,piece in enumerate(pieces(raw,self.rgb,self.n)):
            self.trajectory[j].append(sha256(piece).digest())
            old = self.labels[j]
            if self.multiplicity[old] > 1:
                self.work['inspect'] += 1
            value = solid(piece,self.rgb)
            if not i:
                self.uniform[j] = value
            elif self.uniform[j] != value:
                self.uniform[j] = None
            key = (old,piece)
            labels.append(classes.setdefault(key,len(classes)))
        assert len(labels) == self.n
        self.labels = labels
        self.multiplicity = Counter(labels)
        active = len(classes)
        split = active-self.widths[-1] if i else 0
        self.widths.append(active)
        self.work['active'] += active
        self.work['catchup'] += split*i
        self.work['peak_calls'] = max(self.work['peak_calls'],active+split*i)
        unresolved = sum(k>1 for k in self.multiplicity.values())
        if i+1 < length:
            self.work['park_writes'] += unresolved
            self.work['peak_park'] = max(self.work['peak_park'],unresolved*(i+1))
        if i+1 == length:
            copies = Counter(v for v in self.uniform if v is not None)
            histogram = Counter(self.multiplicity.values())
            # Temporal controls use digests, not retained pictures. For a
            # short final part compare only the matching prefix of the prior.
            current = [tuple(row) for row in self.trajectory]
            prior = [row[:length] for row in self.previous] if self.previous else []
            same = sum(a == b for a,b in zip(prior,current))
            known = set(prior)
            any_slot = sum(row in known for row in current)
            cold = len(set(current)-known)
            self.work['lag_saved'] += length*same
            self.work['prior_any_saved'] += length*any_slot
            self.work['ideal_new'] += length*cold
            self.previous = current
            self.parts.append(dict(widths=self.widths,multiplicity=dict(sorted(histogram.items())),
                                   solid=sum(copies.values()),solid_colours=len(copies),
                                   max_solid=max(copies.values(),default=0),
                                   lag=same,prior_any=any_slot,new=cold))
            self.work['encoded'] += length*active
            self.work['solid_saved'] += length*(sum(copies.values())-len(copies))
        self.t += 1

    def report(self):
        assert self.t == self.count
        assert self.work['active']+self.work['catchup'] == self.work['encoded']
        return dict(grid=self.n,positions=self.count*self.n,
                    bytes_each=W*H*(8 if self.rgb else 3)//(2*self.n),
                    **self.work,parts=self.parts)


def screen(path, layout, grids, count=18, cut=6):
    rgb = layout == 'rgba'
    assert count > 0 and cut > 0 and layout in ('rgba','nv12')
    counters = [Counts(rgb,n,count,cut) for n in grids]
    ffmpeg = Path(os.environ['PALLADION_INSTALL'])/'bin/ffmpeg'
    cmd = [ffmpeg,'-nostdin','-v','error','-xerror','-filter_threads','1','-threads','1',
           '-i',path,'-map','0:v:0','-fps_mode','passthrough','-threads','1',
           '-pix_fmt',layout,'-f','rawvideo','pipe:1']
    size = W*H*(8 if rgb else 3)//2
    with Popen(cmd,stdout=PIPE) as child:
        for _ in range(count):
            raw = child.stdout.read(size)
            if len(raw) != size:
                raise ValueError('short decode')
            for counter in counters:
                counter.visit(raw)
            del raw
        if child.stdout.read(1) or child.wait():
            raise ValueError('trailing data or decoder failure')
    return [c.report() for c in counters]


if __name__ == '__main__':
    ap = ArgumentParser(description=__doc__)
    ap.add_argument('path',type=Path)
    ap.add_argument('layout',choices=['rgba','nv12'])
    ap.add_argument('grid',type=int,choices=GRIDS,nargs='?')
    ap.add_argument('--frames',type=int,default=18)
    ap.add_argument('--cut',type=int,default=6)
    args = ap.parse_args()
    for row in screen(args.path,args.layout,[args.grid] if args.grid else GRIDS,args.frames,args.cut):
        print(json.dumps(dict(name=args.path.name,layout=args.layout,**row),separators=(',',':')))
