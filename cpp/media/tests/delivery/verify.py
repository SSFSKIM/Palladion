"""Same-process reuse of decoder proofs. No persisted trust or product policy."""
from dataclasses import dataclass
from hashlib import sha256
import ctypes as c
import os
from pathlib import Path
import resource
import sys
from tempfile import TemporaryDirectory

sys.path.insert(0,str(Path(__file__).resolve().parent))
import delivery as d
from grid import encode

d.lib.canonical.argtypes = [d.ptr, d.num]
d.lib.paired.argtypes = [d.ptr, c.c_char_p, d.num, d.num]
d.lib.check_emit.argtypes = [d.ptr, c.c_char_p, d.num, d.num, c.c_char_p, d.num]


@dataclass(frozen=True)
class Seal:
    # Created after close, passed in memory under the same loaded verifier.
    identity: bytes
    profile: bytes
    cuts: tuple


class Commit:
    def __init__(self, profile, n):
        self.profile, self.n = profile,n
        self.cuts = []

    def push(self, i, packet, expected):
        d.require(len(expected)==32, 'truth')
        if not i%6:
            self.h = sha256(b'FFV1-v3/1080p30-ms-G6/paired-v1'+self.profile)
            self.h.update(i.to_bytes(8,'big')+bytes([min(6,self.n-i)]))
        self.h.update(sha256(packet).digest())
        self.h.update(expected)
        if (i+1)%6 == 0 or i+1 == self.n:
            self.cuts.append(self.h.digest())


def certify(path, rgb, truth, predicted, prior=None, *, paired=True, fault=None):
    # The writer predicts a receipt; the reader certifies its own input.
    # One late error is terminal even if zero decoders ran. No midstream retry.
    n = len(truth)
    d.require(n and len(predicted)==(n+5)//6, 'part count')
    hits = [prior is not None and k < len(prior.cuts) and h==prior.cuts[k]
            for k,h in enumerate(predicted)]
    identical = all(hits) and len(predicted)==len(prior.cuts)
    executed = [0,0,0,0]  # continuous, independent, tight SHA, visible compares
    with d.Reader(path,rgb) as f:
        if prior is not None:
            d.require(f.profile==prior.profile,'different profile')
        seen = Commit(f.profile,n)
        for i,h in enumerate(truth):
            packet = f.take(i)
            d.call(d.lib.canonical,f.handle,i)
            seen.push(i,packet,h)
            if (i+1)%6 == 0 or i+1==n:
                d.require(seen.cuts[-1]==predicted[i//6],f'unexpected cut at {i}')
            if identical:
                continue
            hit = hits[i//6]
            if paired:
                d.call(d.lib.paired,f.handle,h,hit,i==fault)
            else:
                assert not hit
                d.call(d.lib.prove,f.handle,h)
            executed[0] += 1
            executed[1] += not hit
            executed[2] += 1 if paired else 2
            executed[3] += paired and not hit
        seal = Seal(f.finish(),f.profile,tuple(seen.cuts))
        assert f.io['read']==path.stat().st_size
    return seal,executed


def cold(path,rgb,truth):
    # Cold controls pay both independent and continuous decodes as before.
    with d.Reader(path,rgb) as f:
        seen = Commit(f.profile,len(truth))
        for i,h in enumerate(truth):
            packet = f.take(i)
            d.call(d.lib.canonical,f.handle,i)
            d.call(d.lib.prove,f.handle,h)
            seen.push(i,packet,h)
        result = Seal(f.finish(),f.profile,tuple(seen.cuts))
    return result


def revise(seed,prior,supplier,truth,rgb,dest,mask,*,lie=False,early=False):
    with d.Reader(seed,rgb) as src, d.Reader(supplier,rgb) as patches:
        d.require(src.profile==patches.profile==prior.profile,'source profile')
        written = Commit(prior.profile,len(truth))
        d.call(d.lib.writer,src.handle,os.fsencode(dest))
        for i,h in enumerate(truth):
            old = d.split(src.take(i))
            if early:
                d.call(d.lib.canonical,src.handle,i)
            new = d.split(patches.take(i))
            packet = b''.join(new[j] if j in mask[i//6] else old[j] for j in range(100))
            if lie and i==len(truth)-1:
                # Equal extent, but deliberately inject an incorrect last payload.
                packet = packet[:-1]+bytes([packet[-1]^1])
            else:
                written.push(i,packet,h)
            if early:
                hit = not mask[i//6]
                if hit and (i%6 == 5 or i+1 == len(truth)):
                    d.require(prior.cuts[i//6]==written.cuts[i//6],'false clean claim')
                d.call(d.lib.check_emit,src.handle,packet,len(packet),i,h,hit)
            else:
                d.call(d.lib.emit,src.handle,packet,len(packet),i)
            del old,new,packet
        patches.finish()
        d.require(src.finish()==prior.identity,'source digest')
    return prior.cuts if lie else tuple(written.cuts)


def refuses(fn, reason):
    try:
        fn()
    except ValueError as e:
        d.require(reason in str(e),str(e))
        print('refused',str(e),flush=True)
    else:
        raise AssertionError(reason)


def run(root,rgb):
    n = 13
    originals = [encode(root,1,rgb,100,6,v,n) for v in range(3)]
    seed,_,_,truth = originals[0]
    prior = cold(seed,rgb,truth)
    first,second,all_slots,empty = {11,12,21,22}, {66,67,76,77}, set(range(100)),set()
    for k,(v,plan,independent) in enumerate([
            (1,[first,empty,empty],6), (2,[empty,second,all_slots],7),
            (2,[empty,empty,empty],0), (0,[first,second,all_slots],13)]):
        supplier,_,_,expected = originals[v]
        path = root/'pending.mkv'
        dest = root/f'checked-{k}.mkv'
        predicted = revise(seed,prior,supplier,expected,rgb,path,plan)
        # Each experimental arm reads exactly one complete closed output.
        # This driver deliberately performs all checks on the same candidate.
        full, baseline = certify(path,rgb,expected,predicted,paired=False)
        pair, onehash = certify(path,rgb,expected,predicted)
        candidate, inherited = certify(path,rgb,expected,predicted,prior)
        assert full == pair == candidate
        assert inherited[1] == independent and inherited[0] == (13 if independent else 0)
        assert baseline == [13,13,26,0] and onehash == [13,13,13,13]
        # Separate original, unnormalized decoder path.
        assert d.check(path,rgb,expected).identity == full.identity
        # Another private candidate. Commitments from the writer can cover
        # the decoder work only after the new closed demux matches them.
        early_path = root/f'early-{k}.mkv'
        prechecked = revise(seed,prior,supplier,expected,rgb,early_path,plan,early=True)
        assert prechecked == predicted
        proof = Seal(None,prior.profile,prechecked)
        early,tail = certify(early_path,rgb,expected,prechecked,proof)
        assert tail == [0,0,0,0] and early.cuts == full.cuts
        assert d.check(early_path,rgb,expected).identity == early.identity
        print('before close',rgb,k,'continuous',n,'reset',
              sum(bool(plan[i//6]) for i in range(n)), 'tail',tail,'closed_read',early_path.stat().st_size,
              flush=True)
        if k==2:
            # Even a predicted 100% hit has to reject a late discrepancy.
            bad = root/'bad.mkv'
            false_prediction = revise(seed,prior,supplier,expected,rgb,bad,plan,lie=True)
            refuses(lambda:certify(bad,rgb,expected,false_prediction,prior),'unexpected cut at 12')
            refuses(lambda:certify(bad,rgb,expected,prechecked,proof),'unexpected cut at 12')
            wrong = list(expected)
            wrong[-1] = bytes(32)
            refuses(lambda:certify(path,rgb,wrong,predicted,prior),'unexpected cut at 12')
            refuses(lambda:revise(seed,prior,supplier,wrong,rgb,root/'lie.mkv',plan,early=True),
                    'false clean claim')
            refuses(lambda:certify(path,rgb,expected,predicted,fault=12),'paired rejected')
            wrong_identity = Seal(bytes(32),prior.profile,prior.cuts)
            refuses(lambda:revise(seed,wrong_identity,supplier,expected,rgb,root/'old.mkv',plan),
                    'source digest')
            assert not dest.exists()
        os.link(path,dest)
        path.unlink()
        print('verified',rgb,k,'size',dest.stat().st_size,'cut_bytes',32*len(candidate.cuts),
              'continuous/independent/sha/compare',baseline,onehash,inherited,flush=True)
        seed,prior = dest,candidate


if __name__ == '__main__':
    if not __debug__:
        raise RuntimeError('requires checks')
    for rgb in (False,True):
        with TemporaryDirectory(dir=os.environ['PALLADION_RUNTIME_DIR']) as tmp:
            run(Path(tmp),rgb)
    print('maxrss KiB',resource.getrusage(resource.RUSAGE_SELF).ru_maxrss)
