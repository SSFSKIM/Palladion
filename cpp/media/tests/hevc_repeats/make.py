#!/usr/bin/env python3
"""Make the HEVC repeat writer's test data: short encoder streams, and what the reference writer makes of them.

    make.py cut RECORDINGS       cut the encoder streams below from recordings (a directory of Annex B files)
    make.py expect               write synthetic.hevc and expected.txt from the streams and the reference, hevc.py
    make.py fuzz SEED COUNT OUT  the same for COUNT synthetic streams of another seed, into the directory OUT

The reference is hevc.py beside the ledger docs/doperpowers/ledgers/2026-12-22-c7-repeat-pictures-decoders.md. The
synthetic streams have valid parameter sets and slice headers over random slice data, which neither writer reads: they
reach the header fields and picture structures that none of the encoder streams has. They do not decode.

expected.txt holds, for each case, a line `case NAME FILE OFFSET LONGEST_RUN ORDER_BITS` (LONGEST_RUN - where the part
is opened without one; ORDER_BITS 0 for the writer's default) and a line for each encoded frame: its bytes in FILE, its
repeats, and the bytes and FNV-1a hash of its picture and of its repeats in the reference's output.
"""
import os
import random
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.dont_write_bytecode = True
sys.path.insert(0, os.path.join(HERE, "../../../../docs/doperpowers/ledgers/2026-12-22-c7-repeat-pictures-decoders"))

import hevc  # noqa: E402
from bits import START, BitWriter, escape  # noqa: E402

# Name: (recording, frames taken, copies). Every recording was made with P1 (NVENC), the sinks' settings (VideoToolbox)
# or bframes=0:ref=1 (x265).
STREAMS = {
    "nvenc-360p": ("prod-nvenc.hevc", 12, 2),        # the NVENC sink's own: a picture buffer of 5; two key frames
    "nvenc-2160p": ("nv-math-manim-2160p_hevc-p1-ref1-qp22.hevc", 8, 1),  # two slices a picture; a buffer of 2
    "vt-360p": ("prod-vt.hevc", 12, 1),              # the VideoToolbox sink's own
    "x265-1080p": ("x265-1080p.hevc", 14, 1),        # wavefronts, 64-pixel blocks, temporal motion prediction
    "x265-slices": ("x265-slices.hevc", 5, 1),       # three slices a picture, access unit delimiters
    "x265-plain": ("x265-plain.hevc", 5, 1),         # one substream; a width that is no multiple of the blocks
}
X265_INFO = bytes.fromhex("2ca2de09b51747dbbb55a4fe7fc2fc4e")  # the SEI that lists x265's version and options


def join(nals):
    return b"".join(START + n for n in nals)


def cut(recordings):
    for name, (source, frames, copies) in STREAMS.items():
        with open(os.path.join(recordings, source), "rb") as f:
            units = hevc.split_access_units(f.read())[:frames]
        data = b"".join(join(n for n in au if X265_INFO not in n[:32]) for au in units)
        with open(os.path.join(HERE, name + ".hevc"), "wb") as f:
            f.write(data * copies)


def fnv(data):
    h = 0xCBF29CE484222325
    for b in data:
        h = (h ^ b) * 0x100000001B3 & 0xFFFFFFFFFFFFFFFF
    return h


def case(name, file, offset, units, repeats, longest_run, order_bits):
    """One case's lines. `units`: the stream's access units, as bytes."""
    kind = dict(mode="shift", lsb_bits=order_bits or None)
    if longest_run is not None:
        kind = dict(mode="uniform", spacing=longest_run + 1, lsb_bits=order_bits or 16)
    made = hevc.split_access_units(hevc.insert_repeats(b"".join(units), repeats, **kind))
    assert len(made) == len(units) + sum(repeats)
    lines = [f"case {name} {file} {offset} {'-' if longest_run is None else longest_run} {order_bits}"]
    at = 0
    for unit, n in zip(units, repeats):
        coded, run = join(made[at]), b"".join(join(m) for m in made[at + 1:at + 1 + n])
        at += 1 + n
        lines.append(f"{len(unit)} {n} {len(coded)} {fnv(coded):016x} {len(run)} {fnv(run):016x}")
    return lines


def encoder_cases():
    lines = []
    for name in STREAMS:
        with open(os.path.join(HERE, name + ".hevc"), "rb") as f:
            units = [join(au) for au in hevc.split_access_units(f.read())]
        n = len(units)
        first_and_last = [300] + [0] * (n - 2) + [260]
        # Within one group of pictures: one repeat, two, and more than an 8-bit picture order field counts.
        inside = [0, 1, 2, 0, 0] if n == 5 else [0, 1, 0, 2, 0, 300] + [0] * (n - 6)
        if name == "nvenc-360p":
            inside[11], inside[12], inside[14], inside[-1] = 2, 1, 270, 1  # across the second key frame
        patterns = {"ends": first_and_last, "inside": inside, "none": [0] * n}
        for pattern, repeats in patterns.items():
            if name.startswith("x265"):
                # The reference spaces nothing in a stream without a run, so such a part is opened for none.
                lines += case(f"{name}/{pattern}", name + ".hevc", 0, units, repeats, 300 if any(repeats) else 0, 0)
            else:
                for bits in (0, 16):
                    lines += case(f"{name}/{pattern}/bits-{bits}", name + ".hevc", 0, units, repeats, None, bits)
        if not name.startswith("x265"):
            lines += case(f"{name}/inside/spaced", name + ".hevc", 0, units, inside, 300, 0)
    return lines


# ---------------------------------------------------------------- synthetic streams

class Synthetic:
    """A random configuration and a random stream of it."""

    def __init__(self, rnd):
        self.r = rnd
        r = rnd.randrange
        b = lambda p=0.5: int(rnd.random() < p)  # noqa: E731
        self.b = b
        self.log2_min = r(3, 6)
        self.log2_ctb = max(4, r(self.log2_min, 7))
        self.width, self.height = (r(1, 600 >> self.log2_min) << self.log2_min for _ in range(2))
        self.chroma = rnd.choice([0, 1, 1, 1, 2, 3])
        self.lsb_bits = rnd.choice([4, 5, 8, 8, 11, 16])
        self.sub_layers = rnd.choice([0, 0, 0, 1, 2])
        self.sao, self.tmvp, self.lt = b(), b(), b(0.2)
        self.max_refs = r(1, 5)
        self.dpb = self.max_refs + 2
        self.gap = rnd.choice([1, 1, 1, 2, 3])
        # Pictures predict from the one before, and keep some older ones.
        self.sets = []
        for _ in range(r(0, 6)):
            deltas = sorted(rnd.sample(range(1, 7), r(1, self.max_refs + 1)))
            self.sets.append([(-d * self.gap, b(0.6)) for d in deltas])
        self.pps = dict(
            id=rnd.choice([0, 0, 3]), dependent=b(0.3), output=b(0.2), extra=rnd.choice([0, 0, 0, 2]), cabac_init=b(),
            refs=rnd.choice([1, 1, 1, 2, 4]), qp=r(-26, 26), chroma_qp=b(0.3), weighted=b(0.4), tqb=b(0.2), wpp=b(),
            across=b(), control=b(0.4), override=b(), off=b(), lists=b(0.3), merge=r(0, 4), ext=b(0.2))
        self.aud = b(0.3)
        self.slices = rnd.choice([1, 1, 2, 3])

    def nal(self, t, w, tid=0, data=b""):
        w.trailing()
        return bytes([t << 1, tid + 1]) + escape(w.getvalue()) + data

    def set_bits(self, w, i):
        """Reference picture set `i` of the SPS, some of them predicted from the one before."""
        s = self.sets[i]
        if i:
            ref = self.sets[i - 1]
            shift = s[0][0]
            flags = []
            for d, _ in ref + [(0, 0)]:
                flags.append(next((u for e, u in s if e == d + shift), None))
            made = [(d + shift, u) for (d, _), u in zip(ref + [(0, 0)], flags) if u is not None]
            if sorted(made, reverse=True) == s and self.b():
                w.flag(1)
                w.flag(1)
                w.ue(-shift - 1)
                for u in flags:
                    w.flag(u == 1)
                    if u != 1:
                        w.flag(u is not None)
                return
            w.flag(0)
        w.ue(len(s))
        w.ue(0)
        prev = 0
        for d, u in s:
            w.ue(prev - d - 1)
            w.flag(u)
            prev = d

    def scaling_lists(self, w):
        for size in range(4):
            for _ in range(2 if size == 3 else 6):
                own = self.b(0.2)
                w.flag(own)
                if not own:
                    w.ue(0)
                    continue
                if size > 1:
                    w.se(self.r.randrange(-7, 200))
                for _ in range(min(64, 1 << (4 + 2 * size))):
                    w.se(self.r.randrange(-20, 20))

    def sps(self):
        w, r = BitWriter(), self.r
        w.u(4, 0); w.u(3, self.sub_layers); w.u(1, 1)
        w.u(8, 1); w.u(32, 0x60000000); w.u(4, 9); w.u(43, 0); w.u(1, 0); w.u(8, 120)
        if self.sub_layers:
            present = [(self.b(), self.b()) for _ in range(self.sub_layers)]
            for p, l in present:
                w.flag(p); w.flag(l)
            for _ in range(self.sub_layers, 8):
                w.u(2, 0)
            for p, l in present:
                if p:
                    w.u(8, 1); w.u(32, 0x60000000); w.u(48, 0)
                if l:
                    w.u(8, 90)
        w.ue(0)
        w.ue(self.chroma)
        if self.chroma == 3:
            w.flag(0)
        w.ue(self.width); w.ue(self.height)
        crop = self.b()
        w.flag(crop)
        if crop:
            for _ in range(4):
                w.ue(r.randrange(3))
        w.ue(0); w.ue(0)
        w.ue(self.lsb_bits - 4)
        each = self.b()
        w.flag(each)
        for _ in range(self.sub_layers + 1 if each else 1):
            w.ue(self.dpb - 1); w.ue(0); w.ue(0)
        w.ue(self.log2_min - 3); w.ue(self.log2_ctb - self.log2_min)
        w.ue(0); w.ue(2); w.ue(1); w.ue(1)
        lists = self.b(0.3)
        w.flag(lists)
        if lists:
            own = self.b()
            w.flag(own)
            if own:
                self.scaling_lists(w)
        w.flag(self.b()); w.flag(self.sao)
        pcm = self.b(0.2)
        w.flag(pcm)
        if pcm:
            w.u(8, 0x77); w.ue(0); w.ue(0); w.flag(1)
        w.ue(len(self.sets))
        for i in range(len(self.sets)):
            self.set_bits(w, i)
        w.flag(self.lt)
        if self.lt:
            w.ue(0)
        w.flag(self.tmvp); w.flag(self.b())
        vui = self.b()
        w.flag(vui)
        if vui:
            for write in (lambda: (w.u(8, 255), w.u(32, 0x00010001)), lambda: w.flag(1),
                          lambda: (w.u(4, 10), w.flag(1), w.u(24, 0x010D01)), lambda: (w.ue(1), w.ue(1))):
                present = self.b()
                w.flag(present)
                if present:
                    write()
            w.flag(0); w.flag(0); w.flag(self.b())
            window = self.b(0.2)
            w.flag(window)
            if window:
                for _ in range(4):
                    w.ue(1)
            timing = self.b()
            w.flag(timing)
            if timing:
                w.u(32, 1); w.u(32, 60); w.flag(0); w.flag(0)
            limits = self.b()
            w.flag(limits)
            if limits:
                w.u(3, 2); w.ue(0); w.ue(2); w.ue(1); w.ue(15); w.ue(15)
        w.flag(0)
        return self.nal(33, w)

    def pps_nal(self):
        w, p = BitWriter(), self.pps
        w.ue(p["id"]); w.ue(0); w.flag(p["dependent"]); w.flag(p["output"]); w.u(3, p["extra"]); w.flag(self.b())
        w.flag(p["cabac_init"]); w.ue(p["refs"] - 1); w.ue(0); w.se(p["qp"]); w.flag(0); w.flag(self.b())
        delta = self.b()
        w.flag(delta)
        if delta:
            w.ue(1)
        w.se(-2); w.se(3)
        w.flag(p["chroma_qp"]); w.flag(p["weighted"]); w.flag(self.b()); w.flag(p["tqb"]); w.flag(0); w.flag(p["wpp"])
        w.flag(p["across"]); w.flag(p["control"])
        if p["control"]:
            w.flag(p["override"]); w.flag(p["off"])
            if not p["off"]:
                w.se(1); w.se(-1)
        lists = self.b(0.2)
        w.flag(lists)
        if lists:
            self.scaling_lists(w)
        w.flag(p["lists"]); w.ue(min(p["merge"], self.log2_ctb - 2)); w.flag(p["ext"]); w.flag(0)
        return self.nal(34, w)

    def slice(self, t, tid, address, ctbs, poc, refs, tmvp, dependent):
        w, p, r = BitWriter(), self.pps, self.r
        w.flag(address == 0)
        if t >= 16:
            w.flag(0)
        w.ue(p["id"])
        if address:
            if p["dependent"]:
                w.flag(dependent)
            w.u(hevc.ceil_log2(ctbs), address)
        if not dependent:
            w.u(p["extra"], 0)
            is_p = t < 16 and any(u for _, u in refs) and self.b(0.9)
            w.ue(1 if is_p else 2)
            if p["output"]:
                w.flag(1)
            if t not in (19, 20):
                w.u(self.lsb_bits, poc % (1 << self.lsb_bits))
                same = [i for i, s in enumerate(self.sets) if s == refs]
                if same and self.b(0.8):
                    w.flag(1)
                    w.u(hevc.ceil_log2(len(self.sets)), r.choice(same))
                else:
                    w.flag(0)
                    hevc.write_st_rps(w, hevc.Rps(refs, []), len(self.sets))
                if self.lt:
                    w.ue(0)
                if self.tmvp:
                    w.flag(tmvp)
            sao = 0
            if self.sao:
                for _ in range(2 if self.chroma else 1):
                    v = self.b()
                    w.flag(v)
                    sao |= v
            if is_p:
                current = sum(u for _, u in refs)
                active = p["refs"]
                override = (current > 1 and active > 1) or self.b(0.2)
                w.flag(override)
                if override:
                    active = 1 if current > 1 else r.choice([1, 2])
                    w.ue(active - 1)
                if p["lists"] and current > 1:
                    w.flag(0)
                if p["cabac_init"]:
                    w.flag(self.b())
                if tmvp and self.tmvp and active > 1:
                    w.ue(0)
                if p["weighted"]:
                    w.ue(5)
                    if self.chroma:
                        w.se(-1)
                    luma = [self.b() for _ in range(active)]
                    colour = [self.b() for _ in range(active)] if self.chroma else [0] * active
                    for v in luma + (colour if self.chroma else []):
                        w.flag(v)
                    for l, c in zip(luma, colour):
                        for _ in range(2 * l + 4 * c):
                            w.se(r.randrange(-60, 60))
                w.ue(r.randrange(0, 5))
            w.se(r.randrange(-12, 12))
            if p["chroma_qp"]:
                w.se(1); w.se(-2)
            off = p["control"] and p["off"]
            if p["control"] and p["override"]:
                v = self.b()
                w.flag(v)
                if v:
                    off = self.b()
                    w.flag(off)
                    if not off:
                        w.se(2); w.se(0)
            if p["across"] and (sao or not off):
                w.flag(self.b())
        if p["wpp"]:
            rows = (self.height + (1 << self.log2_ctb) - 1) >> self.log2_ctb
            n = r.randrange(0, rows)
            w.ue(n)
            if n:
                bits = r.choice([1, 7, 16, 32])
                w.ue(bits - 1)
                for _ in range(n):
                    w.u(bits, r.choice([0, (1 << bits) - 1, r.getrandbits(bits)]))
        if p["ext"]:
            n = r.choice([0, 1, 5])
            w.ue(n)
            for _ in range(n):
                w.u(8, r.choice([0, 0, 1, 255]))
        body = bytes(r.choice([0, 0, 1, 3, r.randrange(256)]) for _ in range(r.randrange(8, 40)))
        return self.nal(t, w, tid, escape(body + b"\x80"))

    def stream(self, frames):
        r, units, kept, poc, at = self.r, [], {}, 0, 0  # kept: the distance each picture predicts across, 0 for none
        ctbs = ((self.width - 1 >> self.log2_ctb) + 1) * ((self.height - 1 >> self.log2_ctb) + 1)
        restart = r.choice([0, 0, frames // 2])
        for i in range(frames):
            key = i == 0 or (restart and i == restart)
            unit = []
            tid = 0
            if key:
                t = r.choice([19, 20, 21, 18] if i == 0 else [19, 20, 18])
                poc = 0 if t in (19, 20) else r.randrange(1 << self.lsb_bits)
                refs, used = [], []
            else:
                poc += self.gap
                options = [s for s in self.sets if all(poc + d in kept for d, _ in s)]
                refs = r.choice(options) if options and self.b(0.8) else \
                    [(o - poc, int(o == at or self.b(0.3))) for o in sorted(kept, reverse=True)[:self.max_refs]]
                used = [d for d, u in refs if u]
                # Pictures of a higher temporal layer, and ones no other of their layer refers to.
                if self.sub_layers and self.lsb_bits > 8 and self.b(0.3):
                    tid = self.sub_layers
                t = r.choice([1, 1, 1, 0, 2 if tid else 1, 5 if tid else 1])
                if self.b(0.05):
                    t, tid = 21, 0
            if self.aud:
                unit.append(bytes([70, tid + 1, 0x50]))
            if key:
                unit += [self.sps(), self.pps_nal()] if i == 0 else self.sets_sent
                self.sets_sent = unit[-2:]
            if self.b(0.2):
                unit.append(bytes([78, 1, 5, 4, 1, 2, 3, 4, 0x80]))
            # The picture predicts from its closest used reference, and takes motion only across the same distance.
            motion = used[0] if used else 0
            tmvp = self.tmvp and kept.get(poc + motion, 0) in (0, motion) and self.b(0.7)
            starts = [0] + sorted(r.sample(range(1, ctbs), min(self.slices, ctbs) - 1))
            unit += [self.slice(t, tid, a, ctbs, poc, refs, tmvp, bool(a) and self.pps["dependent"] and self.b())
                     for a in starts]
            if self.b(0.1):
                unit.append(bytes([80, 1, 132, 1, 9, 0x80]))
            kept = {poc: motion, **{poc + d: kept[poc + d] for d, _ in refs}}
            at = poc
            units.append(join(unit))
        return units


def synthetic_cases(seed, count, file):
    """COUNT streams the reference accepts: (their bytes, their cases' lines)."""
    data, lines, made, refused, i = b"", [], 0, {}, 0
    while made < count:
        rnd = random.Random(f"{seed}/{i}")
        i += 1
        s = Synthetic(rnd)
        frames = rnd.randrange(2, 9)
        units = s.stream(frames)
        repeats = [rnd.choice([0, 0, 1, 2, 5]) for _ in units]
        if rnd.random() < 0.1:
            repeats[rnd.randrange(frames)] = 300
        spaced = s.tmvp or rnd.random() < 0.2
        longest = (max(repeats) + rnd.choice([0, 0, 3]) if any(repeats) else 0) if spaced else None
        # Never narrower than the encoder's: the reference then narrows a stream without a run, and no other.
        bits = rnd.choice([0, 0, 16] + ([12] if not spaced and s.lsb_bits <= 12 else []))
        try:
            lines += case(f"synthetic-{seed}-{i - 1}", file, len(data), units, repeats, longest, bits)
        except (hevc.Unsupported, ValueError) as e:
            why = re.sub(r"\d+", "N", str(e))[:60]
            refused[why] = refused.get(why, 0) + 1
            continue
        data += b"".join(units)
        made += 1
    if refused:
        print("not kept, the reference refused:", refused)
    return data, lines


def save(directory, seed, count, extra=()):
    data, lines = synthetic_cases(seed, count, "synthetic.hevc")
    with open(os.path.join(directory, "synthetic.hevc"), "wb") as f:
        f.write(data)
    with open(os.path.join(directory, "expected.txt"), "w") as f:
        f.write("\n".join([*extra, *lines]) + "\n")


if __name__ == "__main__":
    if sys.argv[1:2] == ["cut"] and len(sys.argv) == 3:
        cut(sys.argv[2])
    elif sys.argv[1:] == ["expect"]:
        save(HERE, 1, 150, encoder_cases())
    elif sys.argv[1:2] == ["fuzz"] and len(sys.argv) == 5:
        os.makedirs(sys.argv[4], exist_ok=True)
        save(sys.argv[4], int(sys.argv[2]), int(sys.argv[3]))
    else:
        sys.exit(__doc__)
