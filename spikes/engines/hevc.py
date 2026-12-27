"""HEVC static-run rewriter: insert all-skip P pictures for repeated frames (see staticrun.py).

Input: an Annex B stream of the unique frames, decode order == output order (I/P, no reordering).
For a frame followed by k repeats, k pictures are inserted whose every CU is a skip CU with zero
motion on reference index 0 (the repeated frame), so each decodes bit-exactly to that frame. The
encoder's later pictures get their POC LSB and short-term RPS rewritten (POC shifted by the inserted
count); everything else in their slice headers and all slice data is copied bit-for-bit.

Design decisions (justified in staticrun.py's docstring):
  * Skip pictures are TRAIL_R with the TemporalId of the frame they repeat. Being Tid0 reference
    pictures they become prevTid0Pic, so POC MSB derivation stays anchored through runs of any length
    (a TRAIL_N run longer than MaxPicOrderCntLsb/2 would break it). They occupy no extra DPB slot:
    the next picture's RPS omits them.
  * Skip RPS = {repeated frame (used_by_curr)} U {every picture the next real picture's RPS keeps
    (not used)}, so the encoder's DPB state survives the run unchanged.
  * slice_temporal_mvp_enabled_flag is kept at the SPS value: a Tid0 picture that turned TMVP off
    would forbid later pictures from using collocated motion of pictures before it (7.4.7.1), which
    the encoder's next frame does. With TMVP on, a CU without spatial merge candidates could pick the
    temporal one, so MaxNumMergeCand = 2 and such CUs code merge_idx = 1 (always a zero candidate);
    every other CU codes merge_idx = 0 (a spatial neighbour: zero motion, ref 0).
  * SAO off, deblocking off when the PPS allows the override (and boundary strength is 0 anyway:
    no residual, same reference, equal motion).
"""

from __future__ import annotations

import copy
import re
from dataclasses import dataclass, field

from bits import BitReader, BitWriter, split_annexb, unescape, escape, START

# ---------------------------------------------------------------- CABAC (H.265 9.3; tables = H.264's)

LPS_TABLE = [
    [128, 176, 208, 240], [128, 167, 197, 227], [128, 158, 187, 216], [123, 150, 178, 205],
    [116, 142, 169, 195], [111, 135, 160, 185], [105, 128, 152, 175], [100, 122, 144, 166],
    [95, 116, 137, 158], [90, 110, 130, 150], [85, 104, 123, 142], [81, 99, 117, 135],
    [77, 94, 111, 128], [73, 89, 105, 122], [69, 85, 100, 116], [66, 80, 95, 110],
    [62, 76, 90, 104], [59, 72, 86, 99], [56, 69, 81, 94], [53, 65, 77, 89],
    [51, 62, 73, 85], [48, 59, 69, 80], [46, 56, 66, 76], [43, 53, 63, 72],
    [41, 50, 59, 69], [39, 48, 56, 65], [37, 45, 54, 62], [35, 43, 51, 59],
    [33, 41, 48, 56], [32, 39, 46, 53], [30, 37, 43, 50], [29, 35, 41, 48],
    [27, 33, 39, 45], [26, 31, 37, 43], [24, 30, 35, 41], [23, 28, 33, 39],
    [22, 27, 32, 37], [21, 26, 30, 35], [20, 24, 29, 33], [19, 23, 27, 31],
    [18, 22, 26, 30], [17, 21, 25, 28], [16, 20, 23, 27], [15, 19, 22, 25],
    [14, 18, 21, 24], [14, 17, 20, 23], [13, 16, 19, 22], [12, 15, 18, 21],
    [12, 14, 17, 20], [11, 14, 16, 19], [11, 13, 15, 18], [10, 12, 15, 17],
    [10, 12, 14, 16], [9, 11, 13, 15], [9, 11, 12, 14], [8, 10, 12, 14],
    [8, 9, 11, 13], [7, 9, 11, 12], [7, 9, 10, 12], [7, 8, 10, 11],
    [6, 8, 9, 11], [6, 7, 9, 10], [6, 7, 8, 9], [2, 2, 2, 2]]
TRANS_LPS = [0, 0, 1, 2, 2, 4, 4, 5, 6, 7, 8, 9, 9, 11, 11, 12, 13, 13, 15, 15, 16, 16, 18, 18,
             19, 19, 21, 21, 22, 22, 23, 24, 24, 25, 26, 26, 27, 27, 28, 29, 29, 30, 30, 30, 31,
             32, 32, 33, 33, 33, 34, 34, 35, 35, 35, 36, 36, 36, 37, 37, 37, 38, 38, 63]


def ctx_init(init_value: int, qp: int):
    m = (init_value >> 4) * 5 - 45
    n = ((init_value & 15) << 3) - 16
    pre = max(1, min(126, ((m * max(0, min(51, qp))) >> 4) + n))
    return [pre - 64, 1] if pre > 63 else [63 - pre, 0]


class CabacEncoder:
    """Arithmetic encoder of H.264 9.3.4 (identical engine in H.265)."""

    def __init__(self):
        self.bw = BitWriter()
        self.low = 0
        self.range = 510
        self.outstanding = 0
        self.first = True

    def _put(self, b):
        if self.first:
            self.first = False
        else:
            self.bw.u(1, b)
        while self.outstanding:
            self.bw.u(1, 1 - b)
            self.outstanding -= 1

    def _renorm(self):
        while self.range < 256:
            if self.low < 256:
                self._put(0)
            elif self.low >= 512:
                self.low -= 512
                self._put(1)
            else:
                self.low -= 256
                self.outstanding += 1
            self.range <<= 1
            self.low <<= 1

    def decision(self, ctx, b):
        s, mps = ctx
        lps = LPS_TABLE[s][(self.range >> 6) & 3]
        self.range -= lps
        if b != mps:
            self.low += self.range
            self.range = lps
            if s == 0:
                ctx[1] = 1 - mps
            ctx[0] = TRANS_LPS[s]
        else:
            if s < 62:
                ctx[0] = s + 1
        self._renorm()

    def bypass(self, b):
        self.low = (self.low << 1) + (self.range if b else 0)
        if self.low >= 1024:
            self._put(1)
            self.low -= 1024
        elif self.low < 512:
            self._put(0)
        else:
            self.low -= 512
            self.outstanding += 1

    def terminate(self, b):
        self.range -= 2
        if b:
            self.low += self.range
            self.range = 2
            self._renorm()
            self._put((self.low >> 9) & 1)
            self.bw.u(2, ((self.low >> 7) & 3) | 1)  # last bit = rbsp_stop_one_bit / alignment one bit
        else:
            self._renorm()

    def finish(self) -> bytes:
        self.bw.align_zero()
        return self.bw.getvalue()


# ---------------------------------------------------------------- parameter sets

NAL_TRAIL_N, NAL_TRAIL_R = 0, 1
NAL_IDR_W_RADL, NAL_IDR_N_LP, NAL_CRA = 19, 20, 21
NAL_VPS, NAL_SPS, NAL_PPS, NAL_AUD, NAL_EOS, NAL_EOB, NAL_FD, NAL_SEI_PREFIX, NAL_SEI_SUFFIX = \
    32, 33, 34, 35, 36, 37, 38, 39, 40


class Unsupported(Exception):
    pass


@dataclass
class Rps:
    neg: list  # [(delta (<0), used)], closest first
    pos: list  # [(delta (>0), used)]

    def entries(self):
        return self.neg + self.pos


def parse_st_rps(r: BitReader, idx: int, num_sets: int, sets: list) -> Rps:
    inter = r.flag() if idx != 0 else 0
    if inter:
        delta_idx_minus1 = r.ue() if idx == num_sets else 0
        ref = sets[idx - (delta_idx_minus1 + 1)]
        sign = r.flag()
        abs_m1 = r.ue()
        delta_rps = (1 - 2 * sign) * (abs_m1 + 1)
        nref = len(ref.neg) + len(ref.pos)
        used, use_delta = [], []
        for _ in range(nref + 1):
            u = r.flag()
            used.append(u)
            use_delta.append(1 if u else r.flag())
        nneg = len(ref.neg)
        neg, pos = [], []
        for j in range(len(ref.pos) - 1, -1, -1):
            d = ref.pos[j][0] + delta_rps
            if d < 0 and use_delta[nneg + j]:
                neg.append((d, used[nneg + j]))
        if delta_rps < 0 and use_delta[nref]:
            neg.append((delta_rps, used[nref]))
        for j in range(nneg):
            d = ref.neg[j][0] + delta_rps
            if d < 0 and use_delta[j]:
                neg.append((d, used[j]))
        for j in range(nneg - 1, -1, -1):
            d = ref.neg[j][0] + delta_rps
            if d > 0 and use_delta[j]:
                pos.append((d, used[j]))
        if delta_rps > 0 and use_delta[nref]:
            pos.append((delta_rps, used[nref]))
        for j in range(len(ref.pos)):
            d = ref.pos[j][0] + delta_rps
            if d > 0 and use_delta[nneg + j]:
                pos.append((d, used[nneg + j]))
        return Rps(neg, pos)
    nneg = r.ue()
    npos = r.ue()
    neg, pos = [], []
    prev = 0
    for _ in range(nneg):
        prev -= r.ue() + 1
        neg.append((prev, r.flag()))
    prev = 0
    for _ in range(npos):
        prev += r.ue() + 1
        pos.append((prev, r.flag()))
    return Rps(neg, pos)


def write_st_rps(w: BitWriter, rps: Rps, idx: int):
    if idx != 0:
        w.flag(0)  # inter_ref_pic_set_prediction_flag
    w.ue(len(rps.neg))
    w.ue(len(rps.pos))
    prev = 0
    for d, u in rps.neg:
        w.ue(prev - d - 1)
        w.flag(u)
        prev = d
    prev = 0
    for d, u in rps.pos:
        w.ue(d - prev - 1)
        w.flag(u)
        prev = d


def skip_profile_tier_level(r: BitReader, profile_present: int, max_sub_layers_minus1: int):
    if profile_present:
        r.u(8)
        r.u(32)
        r.u(4)
        r.u(43)
        r.u(1)
    r.u(8)  # general_level_idc
    sub_prof, sub_lvl = [], []
    for _ in range(max_sub_layers_minus1):
        sub_prof.append(r.flag())
        sub_lvl.append(r.flag())
    if max_sub_layers_minus1 > 0:
        for _ in range(max_sub_layers_minus1, 8):
            r.u(2)
    for i in range(max_sub_layers_minus1):
        if sub_prof[i]:
            r.u(8); r.u(32); r.u(4); r.u(43); r.u(1)
        if sub_lvl[i]:
            r.u(8)


def skip_scaling_list_data(r: BitReader):
    for size_id in range(4):
        for matrix_id in range(0, 6, 3 if size_id == 3 else 1):
            if not r.flag():
                r.ue()
            else:
                coef_num = min(64, 1 << (4 + (size_id << 1)))
                if size_id > 1:
                    r.se()
                for _ in range(coef_num):
                    r.se()


def parse_sps(rbsp: bytes) -> dict:
    r = BitReader(rbsp, 16)
    s = {}
    s["vps_id"] = r.u(4)
    s["max_sub_layers_minus1"] = r.u(3)
    r.u(1)
    skip_profile_tier_level(r, 1, s["max_sub_layers_minus1"])
    s["id"] = r.ue()
    s["chroma_format_idc"] = r.ue()
    s["separate_colour_plane"] = r.flag() if s["chroma_format_idc"] == 3 else 0
    if s["separate_colour_plane"]:
        raise Unsupported("separate_colour_plane_flag")
    s["chroma_array_type"] = s["chroma_format_idc"]
    s["width"] = r.ue()
    s["height"] = r.ue()
    if r.flag():
        for _ in range(4):
            r.ue()
    r.ue(); r.ue()  # bit depths
    s["lsb_pos"] = r.pos
    s["log2_max_poc_lsb"] = r.ue() + 4
    s["lsb_end"] = r.pos
    sub_info = r.flag()
    s["max_dec_pic_buffering"] = []
    for _ in range(0 if sub_info else s["max_sub_layers_minus1"], s["max_sub_layers_minus1"] + 1):
        s["max_dec_pic_buffering"].append(r.ue() + 1)
        r.ue(); r.ue()
    s["log2_min_cb"] = r.ue() + 3
    s["log2_ctb"] = s["log2_min_cb"] + r.ue()
    s["log2_min_tb"] = r.ue() + 2
    r.ue()
    r.ue(); r.ue()
    if r.flag():  # scaling_list_enabled_flag
        if r.flag():
            skip_scaling_list_data(r)
    s["amp"] = r.flag()
    s["sao"] = r.flag()
    if r.flag():  # pcm
        r.u(4); r.u(4); r.ue(); r.ue(); r.u(1)
    s["num_st_rps"] = r.ue()
    sets = []
    for i in range(s["num_st_rps"]):
        sets.append(parse_st_rps(r, i, s["num_st_rps"], sets))
    s["st_rps"] = sets
    s["lt_present"] = r.flag()
    s["num_lt_sps"] = 0
    if s["lt_present"]:
        s["num_lt_sps"] = r.ue()
        for _ in range(s["num_lt_sps"]):
            r.u(s["log2_max_poc_lsb"])
            r.u(1)
    s["tmvp"] = r.flag()
    r.flag()  # strong_intra_smoothing_enabled_flag
    s["poc_proportional"] = 0
    if r.flag():  # vui_parameters_present_flag: read up to the timing info
        if r.flag():
            if r.u(8) == 255:
                r.u(32)
        if r.flag():
            r.flag()
        if r.flag():
            r.u(4)
            if r.flag():
                r.u(24)
        if r.flag():
            r.ue(); r.ue()
        r.u(3)
        if r.flag():
            r.ue(); r.ue(); r.ue(); r.ue()
        if r.flag():
            r.u(64)
            s["poc_proportional"] = r.flag()
    # (the rest of the VUI and the extensions do not affect slice headers of non-SCC streams)
    return s


def rewrite_sps_lsb(nal: bytes, sps: dict, bits: int) -> bytes:
    """Return the SPS NAL with log2_max_pic_order_cnt_lsb_minus4 set for `bits` LSB bits."""
    rbsp = unescape(nal)
    if sps["num_lt_sps"]:
        raise Unsupported("SPS long-term POC LSBs would change width")
    w = BitWriter()
    w.copy_bits(rbsp, 0, sps["lsb_pos"])
    w.ue(bits - 4)
    # copy the rest, then re-terminate: find the stop bit
    last = len(rbsp) - 1
    while rbsp[last] == 0:
        last -= 1
    stop = last * 8 + 7 - ((rbsp[last] & -rbsp[last]).bit_length() - 1)
    w.copy_bits(rbsp, sps["lsb_end"], stop)
    w.trailing()
    return escape(w.getvalue())


def parse_pps(rbsp: bytes) -> dict:
    r = BitReader(rbsp, 16)
    p = {}
    p["id"] = r.ue()
    p["sps_id"] = r.ue()
    p["dependent_slices"] = r.flag()
    p["output_flag_present"] = r.flag()
    p["num_extra_bits"] = r.u(3)
    p["sign_hiding"] = r.flag()
    p["cabac_init_present"] = r.flag()
    p["num_ref_l0_default"] = r.ue() + 1
    p["num_ref_l1_default"] = r.ue() + 1
    p["init_qp"] = 26 + r.se()
    r.flag(); r.flag()
    if r.flag():
        r.ue()
    r.se(); r.se()
    p["slice_chroma_qp_offsets_present"] = r.flag()
    p["weighted_pred"] = r.flag()
    p["weighted_bipred"] = r.flag()
    p["transquant_bypass"] = r.flag()
    p["tiles"] = r.flag()
    p["wpp"] = r.flag()
    if p["tiles"]:
        raise Unsupported("tiles (not produced by x265, VideoToolbox or NVENC HEVC as observed)")
    p["loop_filter_across_slices"] = r.flag()
    p["deblock_override_enabled"] = 0
    p["deblock_disabled"] = 0
    if r.flag():  # deblocking_filter_control_present_flag
        p["deblock_override_enabled"] = r.flag()
        p["deblock_disabled"] = r.flag()
        if not p["deblock_disabled"]:
            r.se(); r.se()
    if r.flag():
        skip_scaling_list_data(r)
    p["lists_modification_present"] = r.flag()
    p["log2_par_mrg_level"] = r.ue() + 2
    p["header_extension_present"] = r.flag()
    p["chroma_qp_offset_list"] = 0
    if r.flag():  # pps_extension_present_flag
        range_ext = r.flag()
        multilayer = r.flag()
        ext3d = r.flag()
        scc = r.flag()
        r.u(4)
        if multilayer or ext3d or scc:
            raise Unsupported("PPS multilayer/3D/SCC extension")
        if range_ext:
            # transform_skip-dependent field first; we only need chroma_qp_offset_list_enabled_flag
            raise Unsupported("PPS range extension (not needed for Main/Main10)")
    return p


# ---------------------------------------------------------------- slice headers

@dataclass
class SliceInfo:
    nal_type: int
    tid: int
    first: int
    dependent: int
    pps_id: int
    slice_type: int = -1
    poc_lsb: int = 0
    rps: Rps | None = None
    n_curr: int = 0               # NumPicTotalCurr
    n_active: int = 0             # num_ref_idx_l0_active
    tmvp: int = 0                 # slice_temporal_mvp_enabled_flag
    poc_lsb_pos: int = -1         # bit positions in the RBSP
    rps_start: int = -1
    rps_end: int = -1
    hdr_end: int = -1             # position of byte_alignment()'s one bit
    data_start: int = -1          # byte offset of slice data in the RBSP
    rps_sps_idx: int = -1


def is_irap(t):
    return 16 <= t <= 23


def is_idr(t):
    return t in (NAL_IDR_W_RADL, NAL_IDR_N_LP)


def is_slnr(t):
    return t <= 14 and t % 2 == 0


def ceil_log2(x):
    return (x - 1).bit_length() if x > 1 else 0


def parse_slice_header(rbsp: bytes, spss: dict, ppss: dict) -> SliceInfo:
    nal_type = (rbsp[0] >> 1) & 0x3F
    tid = (rbsp[1] & 7) - 1
    r = BitReader(rbsp, 16)
    first = r.flag()
    if is_irap(nal_type):
        r.flag()
    pps_id = r.ue()
    pps = ppss[pps_id]
    sps = spss[pps["sps_id"]]
    dependent = 0
    if not first:
        if pps["dependent_slices"]:
            dependent = r.flag()
        ctb = 1 << sps["log2_ctb"]
        n_ctb = ((sps["width"] + ctb - 1) // ctb) * ((sps["height"] + ctb - 1) // ctb)
        r.u(ceil_log2(n_ctb))
    si = SliceInfo(nal_type, tid, first, dependent, pps_id)
    if not dependent:
        r.u(pps["num_extra_bits"])
        si.slice_type = st = r.ue()
        if pps["output_flag_present"]:
            r.flag()
        slice_tmvp = 0
        num_pic_total_curr = 0
        if not is_idr(nal_type):
            si.poc_lsb_pos = r.pos
            si.poc_lsb = r.u(sps["log2_max_poc_lsb"])
            si.rps_start = r.pos
            if not r.flag():
                si.rps = parse_st_rps(r, sps["num_st_rps"], sps["num_st_rps"], sps["st_rps"])
            else:
                idx = r.u(ceil_log2(sps["num_st_rps"])) if sps["num_st_rps"] > 1 else 0
                si.rps = sps["st_rps"][idx]
                si.rps_sps_idx = idx
            si.rps_end = r.pos
            num_pic_total_curr = sum(u for _, u in si.rps.entries())
            if sps["lt_present"]:
                n_lt_sps = r.ue() if sps["num_lt_sps"] > 0 else 0
                n_lt = r.ue()
                if n_lt_sps or n_lt:
                    raise Unsupported("long-term reference pictures in use")
            if sps["tmvp"]:
                slice_tmvp = r.flag()
            si.n_curr, si.tmvp = num_pic_total_curr, slice_tmvp
        else:
            si.rps = Rps([], [])
        sao_l = sao_c = 0
        if sps["sao"]:
            sao_l = r.flag()
            if sps["chroma_array_type"] != 0:
                sao_c = r.flag()
        if st in (0, 1):  # B or P
            n0 = pps["num_ref_l0_default"]
            n1 = pps["num_ref_l1_default"] if st == 0 else 0
            if r.flag():
                n0 = r.ue() + 1
                if st == 0:
                    n1 = r.ue() + 1
            si.n_active = n0
            if pps["lists_modification_present"] and num_pic_total_curr > 1:
                nb = ceil_log2(num_pic_total_curr)
                if r.flag():
                    for _ in range(n0):
                        r.u(nb)
                if st == 0 and r.flag():
                    for _ in range(n1):
                        r.u(nb)
            if st == 0:
                r.flag()
            if pps["cabac_init_present"]:
                r.flag()
            if slice_tmvp:
                col_l0 = r.flag() if st == 0 else 1
                if (col_l0 and n0 > 1) or (not col_l0 and n1 > 1):
                    r.ue()
            if (pps["weighted_pred"] and st == 1) or (pps["weighted_bipred"] and st == 0):
                _skip_pred_weight_table(r, sps, n0, n1 if st == 0 else 0)
            r.ue()  # five_minus_max_num_merge_cand
        r.se()  # slice_qp_delta
        if pps["slice_chroma_qp_offsets_present"]:
            r.se(); r.se()
        deblock_disabled = pps["deblock_disabled"]
        override = r.flag() if pps["deblock_override_enabled"] else 0
        if override:
            deblock_disabled = r.flag()
            if not deblock_disabled:
                r.se(); r.se()
        if pps["loop_filter_across_slices"] and (sao_l or sao_c or not deblock_disabled):
            r.flag()
    if pps["tiles"] or pps["wpp"]:
        n = r.ue()
        if n:
            ln = r.ue() + 1
            for _ in range(n):
                r.u(ln)
    if pps["header_extension_present"]:
        ln = r.ue()
        r.u(8 * ln)
    si.hdr_end = r.pos
    assert r.u(1) == 1, "byte_alignment() one bit missing: slice header misparsed"
    while not r.byte_aligned():
        assert r.u(1) == 0
    si.data_start = r.pos >> 3
    return si


def _skip_pred_weight_table(r, sps, n0, n1):
    r.ue()
    chroma = sps["chroma_array_type"] != 0
    if chroma:
        r.se()
    for n in (n0, n1):
        if n == 0:
            continue
        lf = [r.flag() for _ in range(n)]
        cf = [r.flag() for _ in range(n)] if chroma else [0] * n
        for i in range(n):
            if lf[i]:
                r.se(); r.se()
            if cf[i]:
                for _ in range(2):
                    r.se(); r.se()


# ---------------------------------------------------------------- the skip slice

class SkipSliceBuilder:
    """Builds the slice data (cached per SPS/PPS) and per-picture headers of an all-skip P picture."""

    MAX_MERGE = 2

    def __init__(self, sps: dict, pps: dict):
        self.sps, self.pps = sps, pps
        self.qp = pps["init_qp"]  # slice_qp_delta = 0
        self.substreams = self._code_data()
        self.data = b"".join(escape(s) for s in self.substreams)
        self.entry_sizes = [len(escape(s)) for s in self.substreams]

    # -- CTU coding
    def _code_data(self):
        sps, pps = self.sps, self.pps
        W, H = sps["width"], sps["height"]
        lc, lmin = sps["log2_ctb"], sps["log2_min_cb"]
        C = 1 << lc
        wc, hc = (W + C - 1) // C, (H + C - 1) // C
        self.wmin, self.hmin = (W >> lmin) + 1, (H >> lmin) + 1
        self.depth = bytearray(self.wmin * self.hmin)
        self.wc = wc
        mer = pps["log2_par_mrg_level"]

        def init_ctx():
            return {
                "split": [ctx_init(v, self.qp) for v in (107, 139, 126)],
                "skip": [ctx_init(v, self.qp) for v in (197, 185, 201)],
                "merge_idx": ctx_init(122, self.qp),
                "tqb": ctx_init(154, self.qp),
            }

        self.mer = mer
        substreams = []
        enc = CabacEncoder()
        ctx = init_ctx()
        stored = None
        for ry in range(hc):
            for rx in range(wc):
                if rx == 0 and ry > 0 and pps["wpp"]:
                    enc = CabacEncoder()
                    ctx = copy.deepcopy(stored) if wc > 1 else init_ctx()
                self._quadtree(enc, ctx, rx * C, ry * C, lc, 0)
                if pps["wpp"] and rx == 1:
                    stored = copy.deepcopy(ctx)
                last = (ry == hc - 1 and rx == wc - 1)
                enc.terminate(1 if last else 0)  # end_of_slice_segment_flag
                if last:
                    substreams.append(enc.finish())
                elif pps["wpp"] and rx == wc - 1:
                    enc.terminate(1)  # end_of_subset_one_bit, then byte_alignment()
                    substreams.append(enc.finish())
        return substreams

    def _in_pic(self, x, y):
        return 0 <= x < self.sps["width"] and 0 <= y < self.sps["height"]

    def _zorder_avail(self, xc, yc, xn, yn):
        """6.4.1 for a single slice without tiles: is (xn,yn) decoded before the block at (xc,yc)?"""
        if not self._in_pic(xn, yn):
            return False
        lc = self.sps["log2_ctb"]
        cc = (yc >> lc) * self.wc + (xc >> lc)
        cn = (yn >> lc) * self.wc + (xn >> lc)
        if cn != cc:
            return cn < cc
        return _morton(xn & ((1 << lc) - 1), yn & ((1 << lc) - 1)) < \
            _morton(xc & ((1 << lc) - 1), yc & ((1 << lc) - 1))

    def _quadtree(self, enc, ctx, x0, y0, log2s, depth):
        sps = self.sps
        s = 1 << log2s
        lmin = sps["log2_min_cb"]
        if x0 + s <= sps["width"] and y0 + s <= sps["height"] and log2s > lmin:
            inc = 0
            if self._in_pic(x0 - 1, y0) and self.depth[(y0 >> lmin) * self.wmin + ((x0 - 1) >> lmin)] > depth:
                inc += 1
            if self._in_pic(x0, y0 - 1) and self.depth[((y0 - 1) >> lmin) * self.wmin + (x0 >> lmin)] > depth:
                inc += 1
            enc.decision(ctx["split"][inc], 0)
            split = 0
        else:
            split = 1 if log2s > lmin else 0
        if split:
            h = s >> 1
            for dy in (0, h):
                for dx in (0, h):
                    if x0 + dx < sps["width"] and y0 + dy < sps["height"]:
                        self._quadtree(enc, ctx, x0 + dx, y0 + dy, log2s - 1, depth + 1)
            return
        # coding_unit: record depth, then transquant bypass / skip / merge_idx
        n = s >> lmin
        for yy in range(y0 >> lmin, min((y0 >> lmin) + n, self.hmin)):
            base = yy * self.wmin
            for xx in range(x0 >> lmin, min((x0 >> lmin) + n, self.wmin)):
                self.depth[base + xx] = depth
        if self.pps["transquant_bypass"]:
            enc.decision(ctx["tqb"], 0)
        inc = int(self._in_pic(x0 - 1, y0)) + int(self._in_pic(x0, y0 - 1))
        enc.decision(ctx["skip"][inc], 1)
        if self.MAX_MERGE > 1:
            enc.decision(ctx["merge_idx"], 0 if self._has_spatial_merge(x0, y0, s) else 1)

    def _has_spatial_merge(self, x, y, s):
        mer = self.mer
        for xn, yn in ((x - 1, y + s - 1), (x + s - 1, y - 1), (x + s, y - 1), (x - 1, y + s), (x - 1, y - 1)):
            if (x >> mer) == (xn >> mer) and (y >> mer) == (yn >> mer):
                continue
            if self._zorder_avail(x, y, xn, yn):
                return True
        return False

    # -- header
    def nal(self, poc_lsb: int, rps: Rps, tid: int, pps_id: int) -> bytes:
        sps, pps = self.sps, self.pps
        w = BitWriter()
        w.u(16, (NAL_TRAIL_R << 9) | (tid + 1))
        w.flag(1)  # first_slice_segment_in_pic_flag
        w.ue(pps_id)
        w.u(pps["num_extra_bits"], 0)
        w.ue(1)  # P
        if pps["output_flag_present"]:
            w.flag(1)
        w.u(sps["log2_max_poc_lsb"], poc_lsb)
        w.flag(0)  # short_term_ref_pic_set_sps_flag
        write_st_rps(w, rps, sps["num_st_rps"])
        if sps["lt_present"]:
            if sps["num_lt_sps"] > 0:
                w.ue(0)
            w.ue(0)
        if sps["tmvp"]:
            w.flag(1)
        if sps["sao"]:
            w.flag(0)
            if sps["chroma_array_type"] != 0:
                w.flag(0)
        if pps["num_ref_l0_default"] != 1:
            w.flag(1)
            w.ue(0)
        else:
            w.flag(0)
        if pps["cabac_init_present"]:
            w.flag(0)
        if pps["weighted_pred"]:
            w.ue(0)
            if sps["chroma_array_type"] != 0:
                w.se(0)
            w.flag(0)
            if sps["chroma_array_type"] != 0:
                w.flag(0)
        w.ue(5 - self.MAX_MERGE)
        w.se(0)  # slice_qp_delta
        if pps["slice_chroma_qp_offsets_present"]:
            w.se(0); w.se(0)
        deblock_disabled = pps["deblock_disabled"]
        if pps["deblock_override_enabled"]:
            w.flag(1)
            w.flag(1)
            deblock_disabled = 1
        if pps["loop_filter_across_slices"] and not deblock_disabled:
            w.flag(1)
        if pps["wpp"]:
            n = len(self.entry_sizes) - 1
            w.ue(n)
            if n:
                ln = max(1, max(e - 1 for e in self.entry_sizes[:-1]).bit_length())
                w.ue(ln - 1)
                for e in self.entry_sizes[:-1]:
                    w.u(ln, e - 1)
        if pps["header_extension_present"]:
            w.ue(0)
        w.trailing()  # byte_alignment(); its last byte is non-zero, so data escapes independently
        return escape(w.getvalue()) + self.data


def _morton(x, y):
    z = 0
    for i in range(8):
        z |= ((x >> i) & 1) << (2 * i) | ((y >> i) & 1) << (2 * i + 1)
    return z


# ---------------------------------------------------------------- stream model

def nal_type_of(nal: bytes) -> int:
    return (nal[0] >> 1) & 0x3F


def split_access_units(data: bytes):
    """Group NAL units into access units (7.4.2.4.4)."""
    aus, cur, seen_vcl = [], [], False
    for nal in split_annexb(data):
        t = nal_type_of(nal)
        starts = False
        if seen_vcl:
            if t in (NAL_AUD, NAL_VPS, NAL_SPS, NAL_PPS, NAL_SEI_PREFIX) or 41 <= t <= 44 or 48 <= t <= 55:
                starts = True
            elif t < 32 and (nal[2] & 0x80):
                starts = True
        if starts:
            aus.append(cur)
            cur, seen_vcl = [], False
        cur.append(nal)
        if t < 32:
            seen_vcl = True
    if cur:
        aus.append(cur)
    return aus


@dataclass
class Stats:
    inserted: int = 0
    rewritten_slices: int = 0
    copied_slices: int = 0
    skip_nal_bytes: list = field(default_factory=list)


def _escaped_prefix_map(nal: bytes, nbytes: int):
    """Unescape the first bytes of a NAL; return (rbsp_prefix, f) with f(rbsp index) = escaped index."""
    prefix = nal[:nbytes + 2]
    epbs = [m.start() + 2 for m in _EPB3.finditer(prefix)]
    rbsp = prefix.replace(b"\x00\x00\x03", b"\x00\x00")
    rpos = [e - k for k, e in enumerate(epbs)]  # rbsp index at which each EPB was removed

    def esc(r):
        return r + sum(1 for x in rpos if x <= r)
    return rbsp, esc


_EPB3 = re.compile(b"\x00\x00\x03")


def _parse_slice_nal(nal, spss, ppss):
    n = 256
    while True:
        rbsp, pos = _escaped_prefix_map(nal, n)
        try:
            si = parse_slice_header(rbsp, spss, ppss)
            return si, rbsp, pos
        except IndexError:
            if len(rbsp) >= len(nal):
                raise
            n *= 4


_BUILDERS: dict = {}


def _starts_cvs(i, t):
    return i == 0 or is_idr(t) or 16 <= t <= 18


def _old_pocs(infos):
    """PicOrderCntVal of every picture of the input stream (8.3.1)."""
    prev_tid0 = 0
    pocs = []
    for i, (si, sps, _) in enumerate(infos):
        max_lsb = 1 << sps["log2_max_poc_lsb"]
        if is_irap(si.nal_type) and _starts_cvs(i, si.nal_type):
            msb = 0
        else:
            prev_lsb, prev_msb = prev_tid0 % max_lsb, prev_tid0 - prev_tid0 % max_lsb
            if si.poc_lsb < prev_lsb and prev_lsb - si.poc_lsb >= max_lsb // 2:
                msb = prev_msb + max_lsb
            elif si.poc_lsb > prev_lsb and si.poc_lsb - prev_lsb > max_lsb // 2:
                msb = prev_msb - max_lsb
            else:
                msb = prev_msb
        poc = msb + (0 if is_idr(si.nal_type) else si.poc_lsb)
        pocs.append(poc)
        if si.tid == 0 and not is_slnr(si.nal_type) and not (6 <= si.nal_type <= 9):
            prev_tid0 = poc
    return pocs


@dataclass
class Plan:
    mode: str           # "shift" or "uniform"
    spacing: int        # uniform: POC distance F per original POC unit
    lsb_bits: int       # POC LSB bits written
    orig_lsb_bits: int


def plan(infos, old_pocs, repeats, mode="auto", spacing=None, lsb_bits=None) -> Plan:
    """Choose how POCs are renumbered so that every real picture still decodes bit-exactly.

    HEVC scales motion-vector predictors by POC distances in two places: the temporal predictor
    (TMVP, unless the collocated distance equals the current one) and spatial AMVP candidates that
    point at a different reference picture. So:
      * more than one reference picture in use -> cannot be exact; refuse.
      * no TMVP in any picture after a run -> "shift": real POCs move by the inserted count,
        runs of any length.
      * TMVP in use -> "uniform": real POC = F * old POC for one F, so every distance scales by F,
        the collocated and current distances stay equal and TMVP takes its unscaled path; skip
        pictures use the free POCs between, so a run may be at most F*gap - 1 long.
    """
    if any(r < 0 for r in repeats):
        raise ValueError("negative repeat count")
    orig_bits = infos[0][1]["log2_max_poc_lsb"]
    if any(i[1]["log2_max_poc_lsb"] != orig_bits for i in infos):
        raise Unsupported("POC LSB width changes within the stream")
    if not any(repeats):
        return Plan("shift", 1, lsb_bits or orig_bits, orig_bits)
    for si, _, _ in infos:
        if si.slice_type == 1 and si.n_curr > 1 and si.n_active > 1:
            raise Unsupported("a P picture uses more than one reference picture: POC-distance scaling of "
                              "spatial MV candidates would change. Encode with one reference frame.")
    after_run = False
    tmvp_after_run = False
    gaps = []
    for i, (si, _, _) in enumerate(infos):
        if _starts_cvs(i, si.nal_type):
            after_run = False
        elif si.tmvp and after_run:
            tmvp_after_run = True
        if repeats[i]:
            after_run = True
        if i + 1 < len(infos) and not _starts_cvs(i + 1, infos[i + 1][0].nal_type):
            gaps.append(old_pocs[i + 1] - old_pocs[i])
    if any(g <= 0 for g in gaps):
        raise Unsupported("POC does not increase in decode order (reordering): B-frame streams unsupported")
    max_gap = max(gaps, default=1)
    if mode == "auto":
        mode = "uniform" if tmvp_after_run else "shift"
    if mode == "shift" and tmvp_after_run:
        raise Unsupported("shift mode with TMVP after a run would not be bit-exact")
    if mode == "shift":
        bits = max(orig_bits, lsb_bits or 0)
        if max_gap >= (1 << bits) // 2:
            raise Unsupported("POC gap too large for the LSB width")
        return Plan("shift", 1, bits, orig_bits)
    if infos[0][1]["poc_proportional"]:
        raise Unsupported("vui_poc_proportional_to_timing_flag is set; uniform mode would break it")
    # smallest F that leaves room for every run (unless given)
    need = 1
    for i, k in enumerate(repeats):
        if k and i + 1 < len(infos) and not _starts_cvs(i + 1, infos[i + 1][0].nal_type):
            g = old_pocs[i + 1] - old_pocs[i]
            need = max(need, -(-(k + 1) // g))
    F = spacing or need
    if F < need:
        raise Unsupported(f"a static run needs POC spacing {need} > {F}: feed the encoder one repeat "
                          f"every {F} frames of a longer run, or raise the spacing")
    bits = max(orig_bits, (F * max_gap).bit_length() + 1)
    if lsb_bits:
        if lsb_bits < bits:
            raise Unsupported(f"spacing {F} needs {bits} POC LSB bits")
        bits = lsb_bits
    if bits > 16:
        raise Unsupported(f"spacing {F} needs {bits} > 16 POC LSB bits")
    if F * max_gap > (1 << 15):
        raise Unsupported("spacing beyond the 2^15 RPS distance limit")
    return Plan("uniform", F, bits, orig_bits)


def insert_repeats(data: bytes, repeats: list[int], stats: Stats | None = None, mode="auto",
                   spacing=None, lsb_bits=16, info: dict | None = None) -> bytes:
    """Return a new Annex B stream in which access unit i is followed by repeats[i] skip pictures.

    lsb_bits=16 (default) writes 16-bit POC LSBs whatever the input had, so every chunk produced with
    the same encoder settings carries a byte-identical SPS (stream-copy concatenation keeps only the
    first chunk's parameter sets in MP4). lsb_bits=None keeps the encoder's width when it suffices.
    """
    stats = stats if stats is not None else Stats()
    aus = split_access_units(data)
    if len(aus) != len(repeats):
        raise ValueError(f"{len(aus)} access units but {len(repeats)} repeat counts")

    # Pass 1: parse every AU's first independent slice (the lookahead needs the next picture's RPS).
    spss, ppss, infos = {}, {}, []
    for au in aus:
        si = None
        for nal in au:
            t = nal_type_of(nal)
            if t == NAL_SPS:
                s = parse_sps(unescape(nal))
                spss[s["id"]] = s
            elif t == NAL_PPS:
                p = parse_pps(unescape(nal))
                ppss[p["id"]] = p
            elif t < 32 and si is None:
                si, _, _ = _parse_slice_nal(nal, spss, ppss)
        if si is None:
            raise ValueError("access unit without a slice")
        if si.slice_type == 0:
            raise Unsupported("B slices: this tool requires decode order == output order (I/P only)")
        infos.append((si, spss[ppss[si.pps_id]["sps_id"]], ppss[si.pps_id]))
    old_pocs = _old_pocs(infos)
    pl = plan(infos, old_pocs, repeats, mode, spacing, lsb_bits)
    if info is not None:
        info.update(mode=pl.mode, spacing=pl.spacing, lsb_bits=pl.lsb_bits, orig_lsb_bits=pl.orig_lsb_bits)
    widen = pl.lsb_bits != pl.orig_lsb_bits
    max_lsb = 1 << pl.lsb_bits

    spss, ppss = {}, {}
    out = bytearray()
    offset = 0
    poc_map = {}
    last_gap = 1
    for i, au in enumerate(aus):
        si = infos[i][0]
        old = old_pocs[i]
        if _starts_cvs(i, si.nal_type):
            offset, poc_map = 0, {}
        new = pl.spacing * old if pl.mode == "uniform" else old + offset
        poc_map[old] = new
        k = repeats[i]
        convert_slnr = k > 0 and is_slnr(si.nal_type)
        for nal in au:
            t = nal_type_of(nal)
            if t == NAL_SPS:
                s = parse_sps(unescape(nal))
                spss[s["id"]] = s
                if widen:
                    nal = rewrite_sps_lsb(nal, s, pl.lsb_bits)
            elif t == NAL_PPS:
                p = parse_pps(unescape(nal))
                ppss[p["id"]] = p
            elif t < 32:
                nal = _rewrite_slice(nal, spss, ppss, old, new, poc_map, pl.lsb_bits,
                                     new != old or widen, convert_slnr, stats)
            out += START + nal
        nxt = i + 1 if i + 1 < len(aus) and not _starts_cvs(i + 1, infos[i + 1][0].nal_type) else None
        if nxt is not None:
            last_gap = old_pocs[nxt] - old
        if not k:
            continue
        keep = []
        if nxt is not None:
            keep = [o for o in (old_pocs[nxt] + d for d, _ in infos[nxt][0].rps.entries()) if o != old]
            missing = [o for o in keep if o not in poc_map]
            if missing:
                raise ValueError(f"next picture references POCs {missing} not in the stream")
        step = 1 if pl.mode == "uniform" else last_gap
        if pl.mode == "uniform" and nxt is not None and k >= pl.spacing * last_gap:
            raise Unsupported("run longer than the POC spacing allows")
        sps, pps = spss[ppss[si.pps_id]["sps_id"]], ppss[si.pps_id]
        key = (repr(sorted(sps.items())), repr(sorted(pps.items())), pl.lsb_bits)
        b = _BUILDERS.get(key)
        if b is None:  # depends only on picture size and parameter sets: built once per configuration
            wsps = dict(sps, log2_max_poc_lsb=pl.lsb_bits)
            b = _BUILDERS[key] = SkipSliceBuilder(wsps, pps)
        has_aud = any(nal_type_of(n) == NAL_AUD for n in au)
        dpb_max = sps["max_dec_pic_buffering"][-1]
        for j in range(1, k + 1):
            p = new + j * step
            refs = [(new - p, 1)] + [(poc_map[o] - p, 0) for o in keep]
            refs.sort(key=lambda e: -e[0])
            if refs[-1][0] < -(1 << 15):
                raise Unsupported("static run exceeds the 2^15 POC distance an RPS can express; "
                                  "start a new IDR inside the run")
            if len(refs) + 1 > dpb_max:
                raise Unsupported("skip picture would exceed sps_max_dec_pic_buffering")
            if has_aud:
                out += START + bytes([NAL_AUD << 1, 1 + si.tid, 0x30])
            nal = b.nal(p % max_lsb, Rps(refs, []), si.tid, si.pps_id)
            stats.skip_nal_bytes.append(len(nal))
            out += START + nal
            stats.inserted += 1
        if pl.mode == "shift":
            offset += k * step
    return bytes(out)


def _rewrite_slice(nal, spss, ppss, old_poc, new_poc, poc_map, lsb_bits, renumber, convert_slnr, stats):
    t = nal_type_of(nal)
    if is_idr(t) or not (renumber or convert_slnr):
        stats.copied_slices += 1
        return nal
    if not renumber:  # only the NAL type changes (TRAIL_N -> TRAIL_R etc.)
        stats.copied_slices += 1
        return bytes([(nal[0] & 0x81) | ((t + 1) << 1)]) + nal[1:]
    si, rbsp, pos = _parse_slice_nal(nal, spss, ppss)
    if convert_slnr:
        t += 1
    if si.dependent:
        stats.copied_slices += 1
        return bytes([(nal[0] & 0x81) | (t << 1)]) + nal[1:]
    sps = spss[ppss[si.pps_id]["sps_id"]]
    rps = Rps([(poc_map[old_poc + d] - new_poc, u) for d, u in si.rps.neg],
              [(poc_map[old_poc + d] - new_poc, u) for d, u in si.rps.pos])
    if any(abs(d) > (1 << 15) for d, _ in rps.entries()):
        raise Unsupported("reference more than 2^15 POC away after insertion; start a new IDR inside the run")
    w = BitWriter()
    w.u(8, (rbsp[0] & 0x81) | (t << 1))
    w.copy_bits(rbsp, 8, si.poc_lsb_pos)
    w.u(lsb_bits, new_poc % (1 << lsb_bits))
    idx = next((k for k, s in enumerate(sps["st_rps"]) if s == rps), -1)
    if idx >= 0:
        w.flag(1)
        if sps["num_st_rps"] > 1:
            w.u(ceil_log2(sps["num_st_rps"]), idx)
    else:
        w.flag(0)
        write_st_rps(w, rps, sps["num_st_rps"])
    w.copy_bits(rbsp, si.rps_end, si.hdr_end)
    w.trailing()
    stats.rewritten_slices += 1
    # Both headers end in a non-zero byte, so the escaped slice data is reused verbatim
    # (entry point offsets count escaped bytes of the data alone).
    return escape(w.getvalue()) + nal[pos(si.data_start):]
