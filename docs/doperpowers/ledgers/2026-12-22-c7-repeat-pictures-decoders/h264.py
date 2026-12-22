"""H.264 static-run rewriter: insert all-P_Skip non-reference pictures for repeated frames.

Input: Annex B of the unique frames, I/P only (decode order == output order). Unlike HEVC, H.264
P-slice motion prediction never scales by POC distance, and a non-reference picture does not advance
frame_num, so the encoder's pictures keep frame_num, reference lists, MMCOs and slice data; only POC
must make room. Skip pictures are non-reference (nal_ref_idc = 0) P pictures with
frame_num = PrevRefFrameNum + 1 whose macroblocks are all P_Skip (motion zero: neighbours absent or
zero), so each decodes to RefPicList0[0], the frame just shown.

POC: pic_order_cnt_type 2 (what x264 writes without B-frames) cannot express two consecutive
non-reference pictures (7.4.2.1.1), so the SPS is rewritten to type 0 with 16-bit LSBs and every slice
header gains pic_order_cnt_lsb; type-0 input has its LSBs renumbered. New POC = 2 * output index
within the IDR period. A run may be at most 16383 pictures (POC MSB is derived from the previous
reference picture, 8.2.1.1).

Slice data: CAVLC is mb_skip_run = PicSizeInMbs; CABAC is mb_skip_flag = 1 (ctxIdx 11, neighbours all
skipped) and end_of_slice_flag per macroblock. Deblocking is disabled when the PPS lets the slice say
so (boundary strength is 0 anyway).
"""

from __future__ import annotations

from dataclasses import dataclass, field

from bits import BitReader, BitWriter, split_annexb, unescape, escape, START
from hevc import CabacEncoder, Unsupported

HIGH_PROFILES = {100, 110, 122, 244, 44, 83, 86, 118, 128, 138, 139, 134, 135}
NEW_LSB_BITS = 16


def _skip_scaling(r, n):
    for i in range(n):
        if r.flag():
            size = 16 if i < 6 else 64
            last, nxt = 8, 8
            for _ in range(size):
                if nxt:
                    nxt = (last + r.se() + 256) % 256
                last = nxt or last


def parse_sps(rbsp: bytes) -> dict:
    r = BitReader(rbsp, 8)
    s = {"profile": r.u(8)}
    r.u(16)
    s["id"] = r.ue()
    s["chroma_format_idc"] = 1
    s["separate_colour_plane"] = 0
    if s["profile"] in HIGH_PROFILES:
        s["chroma_format_idc"] = r.ue()
        if s["chroma_format_idc"] == 3:
            s["separate_colour_plane"] = r.flag()
        r.ue(); r.ue(); r.flag()
        if r.flag():
            _skip_scaling(r, 8 if s["chroma_format_idc"] != 3 else 12)
    if s["separate_colour_plane"]:
        raise Unsupported("separate_colour_plane_flag")
    s["chroma_array_type"] = s["chroma_format_idc"]
    s["frame_num_bits"] = r.ue() + 4
    s["poc_type_pos"] = r.pos
    s["poc_type"] = r.ue()
    if s["poc_type"] == 0:
        s["poc_lsb_bits"] = r.ue() + 4
    elif s["poc_type"] == 1:
        raise Unsupported("pic_order_cnt_type 1")
    s["poc_end"] = r.pos
    s["max_num_ref_frames"] = r.ue()
    r.flag()
    s["width_mbs"] = r.ue() + 1
    s["height_map_units"] = r.ue() + 1
    s["frame_mbs_only"] = r.flag()
    if not s["frame_mbs_only"]:
        raise Unsupported("interlaced (frame_mbs_only_flag = 0)")
    s["mbs"] = s["width_mbs"] * s["height_map_units"]
    return s


def rewrite_sps_poc(nal: bytes, s: dict, bits: int) -> bytes:
    rbsp = unescape(nal)
    w = BitWriter()
    w.copy_bits(rbsp, 0, s["poc_type_pos"])
    w.ue(0)
    w.ue(bits - 4)
    last = len(rbsp) - 1
    while rbsp[last] == 0:
        last -= 1
    stop = last * 8 + 7 - ((rbsp[last] & -rbsp[last]).bit_length() - 1)
    w.copy_bits(rbsp, s["poc_end"], stop)
    w.trailing()
    return escape(w.getvalue())


def parse_pps(rbsp: bytes) -> dict:
    r = BitReader(rbsp, 8)
    p = {"id": r.ue(), "sps_id": r.ue(), "cabac": r.flag(), "bottom_poc": r.flag()}
    if r.ue():
        raise Unsupported("slice groups (FMO)")
    p["num_ref_l0"] = r.ue() + 1
    p["num_ref_l1"] = r.ue() + 1
    p["weighted_pred"] = r.flag()
    p["weighted_bipred"] = r.u(2)
    p["init_qp"] = 26 + r.se()
    r.se(); r.se()
    p["deblock_ctrl"] = r.flag()
    r.flag()
    p["redundant_pic_cnt"] = r.flag()
    return p


@dataclass
class SliceInfo:
    nal_ref_idc: int
    idr: int
    first_mb: int
    slice_type: int
    pps_id: int
    frame_num: int
    poc_pos: int = -1      # where the POC fields are / go
    poc_end: int = -1
    hdr_end: int = -1
    mmco5: int = 0


def parse_slice_header(rbsp: bytes, spss, ppss) -> SliceInfo:
    ref_idc = (rbsp[0] >> 5) & 3
    idr = (rbsp[0] & 31) == 5
    r = BitReader(rbsp, 8)
    first_mb = r.ue()
    st = r.ue() % 5
    pps = ppss[r.ue()]
    sps = spss[pps["sps_id"]]
    si = SliceInfo(ref_idc, idr, first_mb, st, pps["id"], r.u(sps["frame_num_bits"]))
    if idr:
        r.ue()
    si.poc_pos = r.pos
    if sps["poc_type"] == 0:
        r.u(sps["poc_lsb_bits"])
        if pps["bottom_poc"]:
            r.se()
    si.poc_end = r.pos
    if pps["redundant_pic_cnt"]:
        r.ue()
    if st == 1:
        raise Unsupported("B slices")
    n0 = pps["num_ref_l0"]
    if st in (0, 3):
        if r.flag():
            n0 = r.ue() + 1
        if r.flag():  # ref_pic_list_modification_flag_l0
            while True:
                idc = r.ue()
                if idc == 3:
                    break
                r.ue()
        if pps["weighted_pred"]:
            r.ue()
            chroma = sps["chroma_array_type"] != 0
            if chroma:
                r.ue()
            for _ in range(n0):
                if r.flag():
                    r.se(); r.se()
                if chroma and r.flag():
                    r.se(); r.se(); r.se(); r.se()
    if ref_idc:
        if idr:
            r.flag(); r.flag()
        elif r.flag():
            while True:
                op = r.ue()
                if op == 0:
                    break
                if op == 5:
                    si.mmco5 = 1
                if op in (1, 3):
                    r.ue()
                if op == 2:
                    r.ue()
                if op in (3, 6):
                    r.ue()
                if op == 4:
                    r.ue()
    if pps["cabac"] and st not in (2, 4):
        r.ue()
    r.se()
    if st in (3, 4):
        if st == 3:
            r.flag()
        r.se()
    if pps["deblock_ctrl"]:
        if r.ue() != 1:
            r.se(); r.se()
    si.hdr_end = r.pos
    return si


class SkipBuilder:
    def __init__(self, sps, pps):
        self.sps, self.pps = sps, pps
        if pps["cabac"]:
            qp = pps["init_qp"]
            m, n = 23, 33  # ctxIdx 11, cabac_init_idc 0
            pre = max(1, min(126, ((m * max(0, min(51, qp))) >> 4) + n))
            ctx = [pre - 64, 1] if pre > 63 else [63 - pre, 0]
            enc = CabacEncoder()
            nmb = sps["mbs"]
            for i in range(nmb):
                enc.decision(ctx, 1)
                enc.terminate(1 if i == nmb - 1 else 0)
            self.data = enc.finish()

    def nal(self, frame_num, poc_lsb, lsb_bits):
        sps, pps = self.sps, self.pps
        w = BitWriter()
        w.u(8, 1)  # nal_ref_idc 0, non-IDR slice
        w.ue(0)
        w.ue(5)    # P, all slices of the picture are P
        w.ue(pps["id"])
        w.u(sps["frame_num_bits"], frame_num)
        w.u(lsb_bits, poc_lsb)
        if pps["bottom_poc"]:
            w.se(0)
        if pps["redundant_pic_cnt"]:
            w.ue(0)
        if pps["num_ref_l0"] != 1:
            w.flag(1); w.ue(0)
        else:
            w.flag(0)
        w.flag(0)  # ref_pic_list_modification_flag_l0
        if pps["weighted_pred"]:
            w.ue(0)
            if sps["chroma_array_type"] != 0:
                w.ue(0)
            w.flag(0)
            if sps["chroma_array_type"] != 0:
                w.flag(0)
        if pps["cabac"]:
            w.ue(0)  # cabac_init_idc
        w.se(0)
        if pps["deblock_ctrl"]:
            w.ue(1)
        if pps["cabac"]:
            while not w.byte_aligned():
                w.u(1, 1)  # cabac_alignment_one_bit
            return escape(w.getvalue() + self.data)
        w.ue(sps["mbs"])  # mb_skip_run
        w.trailing()
        return escape(w.getvalue())


@dataclass
class Stats:
    inserted: int = 0
    rewritten_slices: int = 0
    skip_nal_bytes: list = field(default_factory=list)


def split_access_units(data: bytes):
    aus, cur, seen_vcl = [], [], False
    for nal in split_annexb(data):
        t = nal[0] & 31
        starts = False
        if seen_vcl:
            if t in (6, 7, 8, 9) or 14 <= t <= 18:
                starts = True
            elif t in (1, 5) and (nal[1] & 0x80):  # first_mb_in_slice == 0 (ue '1')
                starts = True
        if starts:
            aus.append(cur)
            cur, seen_vcl = [], False
        cur.append(nal)
        if t in (1, 5):
            seen_vcl = True
    if cur:
        aus.append(cur)
    return aus


def _shift_copy(w: BitWriter, data: bytes, start_bit: int):
    """Append data[start_bit:] up to the stop bit, then rbsp trailing bits (fast via big ints)."""
    last = len(data) - 1
    while data[last] == 0:
        last -= 1
    stop = last * 8 + 7 - ((data[last] & -data[last]).bit_length() - 1)
    nb = stop - start_bit
    # head bits until the writer is aligned, then whole bytes from a shifted integer
    while nb and not w.byte_aligned():
        w.u(1, (data[start_bit >> 3] >> (7 - (start_bit & 7))) & 1)
        start_bit += 1
        nb -= 1
    if nb:
        first, end = start_bit >> 3, (start_bit + nb + 7) >> 3
        val = int.from_bytes(data[first:end], "big")
        val >>= (end * 8 - (start_bit + nb))
        val &= (1 << nb) - 1
        full = nb // 8
        rem = nb - full * 8
        if full:
            w.out += (val >> rem).to_bytes(full, "big")
        if rem:
            w.u(rem, val & ((1 << rem) - 1))
    w.trailing()


_BUILDERS: dict = {}  # skip slice data depends only on the parameter sets: built once per configuration


def insert_repeats(data: bytes, repeats: list[int], stats: Stats | None = None, lsb_bits=NEW_LSB_BITS) -> bytes:
    stats = stats if stats is not None else Stats()
    aus = split_access_units(data)
    if len(aus) != len(repeats):
        raise ValueError(f"{len(aus)} access units but {len(repeats)} repeat counts")
    spss, ppss = {}, {}
    out = bytearray()
    n = 0  # output index within the IDR period
    max_run = (1 << (lsb_bits - 2)) - 2  # 2 * (run + 1) < MaxPicOrderCntLsb / 2
    for i, au in enumerate(aus):
        k = repeats[i]
        if k > max_run:
            raise Unsupported(f"run of {k} exceeds {max_run}: POC MSB would be lost; start a new IDR")
        si0 = None
        for nal in au:
            t = nal[0] & 31
            if t == 7:
                s = parse_sps(unescape(nal))
                spss[s["id"]] = s
                nal = rewrite_sps_poc(nal, s, lsb_bits)
            elif t == 8:
                p = parse_pps(unescape(nal))
                ppss[p["id"]] = p
            elif t in (1, 5):
                rbsp = unescape(nal)
                si = parse_slice_header(rbsp, spss, ppss)
                if si.mmco5:
                    raise Unsupported("memory_management_control_operation 5")
                if si.first_mb == 0 and si0 is None:
                    if si.idr:
                        n = 0
                    si0 = si
                w = BitWriter()
                w.copy_bits(rbsp, 0, si.poc_pos)
                w.u(lsb_bits, (2 * n) % (1 << lsb_bits))
                if ppss[si.pps_id]["bottom_poc"]:
                    w.se(0)
                w.copy_bits(rbsp, si.poc_end, si.hdr_end)
                pps = ppss[si.pps_id]
                if pps["cabac"]:
                    rd = BitReader(rbsp, si.hdr_end)
                    while not rd.byte_aligned():
                        rd.u(1)
                    while not w.byte_aligned():
                        w.u(1, 1)
                    nal = escape(w.getvalue() + rbsp[rd.pos >> 3:])
                else:
                    _shift_copy(w, rbsp, si.hdr_end)
                    nal = escape(w.getvalue())
                stats.rewritten_slices += 1
            out += START + nal
        n += 1
        if k:
            if si0 is None or si0.nal_ref_idc == 0:
                raise Unsupported(f"AU {i} is not a reference picture; its repeats cannot reference it")
            pps = ppss[si0.pps_id]
            sps = spss[pps["sps_id"]]
            key = (repr(sorted(sps.items())), repr(sorted(pps.items())))
            b = _BUILDERS.get(key) or _BUILDERS.setdefault(key, SkipBuilder(sps, pps))
            fn = (si0.frame_num + 1) % (1 << sps["frame_num_bits"])
            has_aud = any((x[0] & 31) == 9 for x in au)
            for _ in range(k):
                if has_aud:
                    out += START + bytes([0x09, 0x30])  # AUD, primary_pic_type 1 (I, P)
                nal = b.nal(fn, (2 * n) % (1 << lsb_bits), lsb_bits)
                out += START + nal
                stats.skip_nal_bytes.append(len(nal))
                stats.inserted += 1
                n += 1
    return bytes(out)
