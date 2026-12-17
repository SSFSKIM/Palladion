"""Strict, one forward identity scan + authenticated out-of-order reads."""
from collections import defaultdict
from contextlib import contextmanager
import ctypes as c
from dataclasses import dataclass
from hashlib import sha256
from itertools import accumulate
import os
from pathlib import Path
from tempfile import TemporaryDirectory

from delivery import Reader, call, require, lib, ptr, num, i64

lib.grid_at.argtypes = [c.c_char_p,*([num]*6),ptr,c.POINTER(num),num]
lib.take_key.argtypes = [ptr,num,num,c.POINTER(ptr),c.POINTER(num),c.POINTER(i64)]
lib.emit_key.argtypes = [ptr,ptr,num,num,num]
lib.source_fd.argtypes = [ptr]


def chain(matches, weights):
    """Maximum forwarded bytes among complete chunk matches, no payload cache."""
    # Each node records score and link. A prefix tree query considers
    # strictly earlier old chunks. Descending updates prevent a single
    # target from chaining two matching source occurrences.
    tree = [(0,-1)]*(len(weights)+1)
    nodes = []

    def best(k):
        result = (0,-1)
        while k:
            result = max(result,tree[k])
            k -= k & -k
        return result

    for dest,options in enumerate(matches):
        for src in reversed(options):
            score,parent = best(src)
            entry = (score+weights[src],len(nodes))
            nodes.append((parent,dest,src))
            k = src+1
            while k<len(tree):
                tree[k] = max(tree[k],entry)
                k += k & -k
    found = {}
    _,node = best(len(weights))
    while node>=0:
        node,dest,src = nodes[node]
        found[dest] = src
    return found


@dataclass(frozen=True)
class Row:
    offset: int
    size: int
    digest: bytes


@dataclass(frozen=True)
class Seal:
    path: Path
    identity: bytes
    profile: bytes
    beats: tuple
    rows: tuple
    truth: tuple

    def payloads(self):
        return tuple(r.digest for r in self.rows)


def take(f,i,key):
    data,size,pos = ptr(),num(),i64()
    call(lib.take_key,f.handle,i,key,c.byref(data),c.byref(size),c.byref(pos))
    # As in history.py: pinned unlaced SimpleBlock, encoded track 1.
    # Never trust this locator without checking the retrieved payload.
    require(pos.value>=0,'no locator')
    view = (c.c_ubyte*size.value).from_address(data.value)
    return view,Row(pos.value+4,size.value,sha256(view).digest())


def audit(path,rgb,beats,truth,profile,packets):
    require(len(truth)==len(packets)==sum(n for _,n in beats),'count')
    rows = []
    with Reader(path,rgb) as f:
        require(f.profile==profile,'profile')
        for _,n in beats:
            for k in range(n):
                i = len(rows)
                _,row = take(f,i,k==0)
                require(row.digest==packets[i],'packet stream')
                call(lib.prove,f.handle,truth[i])
                rows.append(row)
        identity = f.finish()
    return Seal(path,identity,profile,beats,tuple(rows),tuple(truth))


@dataclass
class Cold:
    root: Path
    rgb: bool

    @contextmanager
    def chunk(self,beat):
        start,n = beat
        require(0<=start<100 and 1<=n<=6,'domain')
        with TemporaryDirectory(dir=self.root) as tmp:
            path = Path(tmp)/'beat.mkv'
            raw,info = c.create_string_buffer(32*n),(num*(4+n))()
            call(lib.grid_at,os.fsencode(path),1,self.rgb,225,6,0,n,raw,info,start)
            require(info[:2]==[6,225],'grid')
            with Reader(path,self.rgb) as f:
                yield f,tuple(raw.raw[i:i+32] for i in range(0,32*n,32))


def references(cold,beats,path):
    # A fresh file per beat, one at a time. Separately decode every
    # chunk; then audit the entire rebased file and all reset invocations.
    truth,packets = [],[]
    supplier = 0
    with cold.chunk(beats[0]) as (out,first):
        call(lib.writer,out.handle,os.fsencode(path))
        profile = out.profile

        def append(f,hashes):
            require(f.profile==profile,'chunk profile')
            for k,h in enumerate(hashes):
                data,row = take(f,k,k==0)
                call(lib.prove,f.handle,h)
                call(lib.emit_key,out.handle,data,row.size,len(truth),k==0)
                truth.append(h)
                packets.append(row.digest)

        append(out,first)
        for beat in beats[1:]:
            with cold.chunk(beat) as (f,hashes):
                append(f,hashes)
                f.finish()
                supplier += f.io['read']
        out.finish()
        supplier += out.io['read']
    print('fresh',cold.rgb,len(truth),len(beats),'chunks_written_and_read_each',supplier,
          'joined_written',out.io['written'],'checked',path.stat().st_size,flush=True)
    return audit(path,cold.rgb,beats,truth,profile,packets)


def edit(cold,old,beats,gold,dest):
    require(gold.beats==beats and old.profile==gold.profile,'domain')
    by_key = defaultdict(list)
    starts = list(accumulate((n for _,n in old.beats),initial=0))
    weights = []
    for j,beat in enumerate(old.beats):
        by_key[beat].append(j)
        weights.append(sum(r.size for r in old.rows[starts[j]:starts[j+1]]))
    matches = [by_key[key] for key in beats]
    forward = chain(matches,weights)
    stats = dict(matches=sum(map(len,matches)),fresh=0,chunk_io_each=0,reread_beats=0,
                 preads=0,reread=0,forwarded=0,new=0,peak_packet=0)
    keys = [k==0 for _,n in old.beats for k in range(n)]
    with TemporaryDirectory(dir=cold.root) as tmp:
        path = Path(tmp)/'candidate.mkv'
        with Reader(old.path,cold.rgb) as f:
            require(f.profile==old.profile,'source profile')
            call(lib.writer,f.handle,os.fsencode(path))
            cursor = sent = 0

            def scan():
                nonlocal cursor
                data,row = take(f,cursor,keys[cursor])
                stats['peak_packet'] = max(stats['peak_packet'],row.size)
                cursor += 1
                return data,row

            def send(data,key,category):
                nonlocal sent
                call(lib.emit_key,f.handle,data,len(data),sent,key)
                sent += 1
                stats[category] += len(data)
                stats['peak_packet'] = max(stats['peak_packet'],len(data))

            for j,beat in enumerate(beats):
                if not matches[j]:
                    with cold.chunk(beat) as (r,hashes):
                        require(r.profile==old.profile,'fresh profile')
                        for k,h in enumerate(hashes):
                            require(h==gold.truth[sent],'input mismatch')
                            send(take(r,k,k==0)[0],k==0,'new')
                            stats['fresh'] += 1
                        r.finish()
                        stats['chunk_io_each'] += r.io['read']
                    continue
                origin = forward.get(j,matches[j][0])
                start,end = starts[origin:origin+2]
                if j in forward:
                    require(cursor<=start,'backward scan')
                    while cursor<start:
                        scan()
                    while cursor<end:
                        data,row = scan()
                        require(row==old.rows[cursor-1],'forward digest')
                        send(data,cursor==start+1,'forwarded')
                        del data
                else:
                    stats['reread_beats'] += 1
                    for i in range(start,end):
                        row = old.rows[i]
                        data = os.pread(lib.source_fd(f.handle),row.size,row.offset)
                        require(len(data)==row.size and sha256(data).digest()==row.digest,'reread digest')
                        stats['preads'] += 1
                        send(data,i==start,'reread')
                        del data
            while cursor<len(keys):
                scan()
            require(f.finish()==old.identity,'seed changed')
            stats.update(old=f.io['read'],written=f.io['written'],seeks=f.io['seeks'])
        checked = audit(path,cold.rgb,beats,gold.truth,gold.profile,gold.payloads())
        stats['checked'] = path.stat().st_size
        os.link(path,dest)
        return Seal(dest,checked.identity,checked.profile,beats,checked.rows,checked.truth),stats
