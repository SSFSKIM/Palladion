"""AV1 static-run rewriter: repeat a temporal unit's shown frame with show_existing_frame TUs.

Input: IVF of the unique frames' temporal units. After TU i, repeats[i] TUs are inserted, each a
temporal delimiter plus a 1-byte-payload frame header OBU (show_existing_frame = 1,
frame_to_show_map_idx = a slot holding the frame TU i showed). Showing an existing non-key frame
changes no decoder state (AV1 7.21), and the encoder's own TUs, order hints included, are untouched,
with one possible exception:

  * The shown frame must sit in a reference slot. A frame with refresh_frame_flags = 0 (the
    non-reference top layer of SVT-AV1's low-delay structure) is in none, so the tool ORs into its
    8-bit refresh_frame_flags (fixed width: an in-place bit flip, no size change) a *dead* slot: one
    that no later frame reads (ref_frame_idx, show_existing) before some frame overwrites it. Nothing
    later can observe the difference, given frame_refs_short_signaling = 0 (it reads every slot's
    order hint; refused if used) and error_resilient ref_order_hint signalling (refused if present
    for a changed frame).
  * A shown KEY_FRAME has showable_frame = 0 and may not be shown again (5.9.2/6.8.2). Its repeats
    cannot be made by this tool: the producer encodes the first repeat as a real frame (an inter
    frame, re-showable), i.e. feeds the encoder the key frame's image twice.
"""

from __future__ import annotations

import struct
from dataclasses import dataclass, field

from bits import BitReader

OBU_SEQUENCE_HEADER, OBU_TEMPORAL_DELIMITER, OBU_FRAME_HEADER, OBU_FRAME = 1, 2, 3, 6
OBU_REDUNDANT_FRAME_HEADER = 7
KEY_FRAME, INTER_FRAME, INTRA_ONLY_FRAME, SWITCH_FRAME = 0, 1, 2, 3
SELECT = 2


class Unsupported(Exception):
    pass


# ---------------------------------------------------------------- containers

def read_ivf(data: bytes):
    if data[:4] != b"DKIF":
        raise ValueError("not IVF")
    hlen = struct.unpack_from("<H", data, 6)[0]
    header = data[:hlen]
    pos = hlen
    tus = []
    while pos + 12 <= len(data):
        size, pts = struct.unpack_from("<IQ", data, pos)
        tus.append((pts, data[pos + 12:pos + 12 + size]))
        pos += 12 + size
    return header, tus


def write_ivf(header: bytes, tus) -> bytes:
    h = bytearray(header)
    struct.pack_into("<I", h, 24, len(tus))
    out = bytearray(h)
    for pts, tu in tus:
        out += struct.pack("<IQ", len(tu), pts) + tu
    return bytes(out)


def read_obu_stream(data: bytes):
    """Section 5 low-overhead bitstream (what NVENC writes with outputAnnexBFormat = 0): split into
    temporal units at each temporal delimiter OBU."""
    tus, start, pos = [], 0, 0
    while pos < len(data):
        h = data[pos]
        t = (h >> 3) & 15
        p = pos + 1 + ((h >> 2) & 1)
        if not (h >> 1) & 1:
            raise ValueError("OBU without obu_size in a low-overhead stream")
        size, p = leb128(data, p)
        if t == OBU_TEMPORAL_DELIMITER and pos > start:
            tus.append((len(tus), data[start:pos]))
            start = pos
        pos = p + size
    if pos > start:
        tus.append((len(tus), data[start:pos]))
    return tus


def leb128(data: bytes, pos: int):
    v = 0
    for i in range(8):
        b = data[pos + i]
        v |= (b & 0x7F) << (7 * i)
        if not b & 0x80:
            return v, pos + i + 1
    raise ValueError("bad leb128")


@dataclass
class Obu:
    type: int
    tid: int
    sid: int
    payload_off: int  # offset of payload within the TU
    size: int


def split_obus(tu: bytes):
    pos = 0
    out = []
    while pos < len(tu):
        h = tu[pos]
        t = (h >> 3) & 15
        ext = (h >> 2) & 1
        has_size = (h >> 1) & 1
        p = pos + 1
        tid = sid = 0
        if ext:
            tid, sid = tu[p] >> 5, (tu[p] >> 3) & 3
            p += 1
        if has_size:
            size, p = leb128(tu, p)
        else:
            size = len(tu) - p
        out.append(Obu(t, tid, sid, p, size))
        pos = p + size
    return out


# ---------------------------------------------------------------- headers

def uvlc(r: BitReader):
    lz = 0
    while not r.u(1):
        lz += 1
    return 0 if lz >= 32 else r.u(lz) + (1 << lz) - 1


def parse_sequence_header(b: bytes) -> dict:
    r = BitReader(b)
    s = {}
    s["profile"] = r.u(3)
    r.u(1)
    s["reduced"] = r.u(1)
    s["decoder_model_info"] = 0
    s["equal_picture_interval"] = 0
    s["op_idc"] = [0]
    s["op_decoder_model"] = [0]
    if s["reduced"]:
        r.u(5)
    else:
        if r.u(1):  # timing_info_present_flag
            r.u(32); r.u(32)
            s["equal_picture_interval"] = r.u(1)
            if s["equal_picture_interval"]:
                uvlc(r)
            s["decoder_model_info"] = r.u(1)
            if s["decoder_model_info"]:
                s["buffer_delay_len"] = r.u(5) + 1
                r.u(32)
                s["buffer_removal_time_len"] = r.u(5) + 1
                s["frame_presentation_time_len"] = r.u(5) + 1
        idd = r.u(1)
        n = r.u(5) + 1
        s["op_idc"], s["op_decoder_model"] = [], []
        for _ in range(n):
            s["op_idc"].append(r.u(12))
            lvl = r.u(5)
            if lvl > 7:
                r.u(1)
            dm = 0
            if s["decoder_model_info"]:
                dm = r.u(1)
                if dm:
                    r.u(s["buffer_delay_len"]); r.u(s["buffer_delay_len"]); r.u(1)
            s["op_decoder_model"].append(dm)
            if idd and r.u(1):
                r.u(4)
    wb, hb = r.u(4) + 1, r.u(4) + 1
    r.u(wb); r.u(hb)
    s["frame_id_numbers"] = 0
    if not s["reduced"]:
        s["frame_id_numbers"] = r.u(1)
        if s["frame_id_numbers"]:
            s["delta_frame_id_len"] = r.u(4) + 2
            s["frame_id_len"] = r.u(3) + 1 + s["delta_frame_id_len"]
    r.u(1); r.u(1); r.u(1)
    s["order_hint_bits"] = 0
    s["force_sct"] = 0
    s["force_int_mv"] = SELECT
    if not s["reduced"]:
        r.u(1); r.u(1); r.u(1); r.u(1)
        s["enable_order_hint"] = r.u(1)
        if s["enable_order_hint"]:
            r.u(1); r.u(1)
        s["force_sct"] = SELECT if r.u(1) else r.u(1)
        if s["force_sct"] > 0:
            s["force_int_mv"] = SELECT if r.u(1) else r.u(1)
        else:
            s["force_int_mv"] = SELECT
        if s["enable_order_hint"]:
            s["order_hint_bits"] = r.u(3) + 1
    else:
        s["enable_order_hint"] = 0
    return s


@dataclass
class FrameHdr:
    show_existing: int
    idx: int = -1               # frame_to_show_map_idx
    frame_type: int = 0
    show_frame: int = 1
    error_resilient: int = 0
    refresh: int = 0
    refresh_bitpos: int = -1    # bit offset of refresh_frame_flags within the OBU payload, -1 if implied
    refs: list = field(default_factory=list)
    short_signaling: int = 0


def parse_frame_header(b: bytes, seq: dict, tid: int, sid: int) -> FrameHdr:
    r = BitReader(b)
    if seq["reduced"]:
        raise Unsupported("reduced_still_picture_header")
    if r.u(1):
        fh = FrameHdr(1, r.u(3))
        if seq["decoder_model_info"] and not seq["equal_picture_interval"]:
            r.u(seq["frame_presentation_time_len"])
        return fh
    fh = FrameHdr(0)
    fh.frame_type = r.u(2)
    fh.show_frame = r.u(1)
    if fh.show_frame and seq["decoder_model_info"] and not seq["equal_picture_interval"]:
        r.u(seq["frame_presentation_time_len"])
    if not fh.show_frame:
        r.u(1)  # showable_frame
    if fh.frame_type == SWITCH_FRAME or (fh.frame_type == KEY_FRAME and fh.show_frame):
        fh.error_resilient = 1
    else:
        fh.error_resilient = r.u(1)
    r.u(1)  # disable_cdf_update
    sct = r.u(1) if seq["force_sct"] == SELECT else seq["force_sct"]
    if sct and seq["force_int_mv"] == SELECT:
        r.u(1)
    if seq["frame_id_numbers"]:
        r.u(seq["frame_id_len"])
    if fh.frame_type != SWITCH_FRAME:
        r.u(1)  # frame_size_override_flag
    r.u(seq["order_hint_bits"])
    intra = fh.frame_type in (KEY_FRAME, INTRA_ONLY_FRAME)
    if not (intra or fh.error_resilient):
        r.u(3)  # primary_ref_frame
    if seq["decoder_model_info"]:
        if r.u(1):
            for op, idc in enumerate(seq["op_idc"]):
                if seq["op_decoder_model"][op]:
                    if idc == 0 or ((idc >> tid) & 1 and (idc >> (sid + 8)) & 1):
                        r.u(seq["buffer_removal_time_len"])
    if fh.frame_type == SWITCH_FRAME or (fh.frame_type == KEY_FRAME and fh.show_frame):
        fh.refresh = 0xFF
    else:
        fh.refresh_bitpos = r.pos
        fh.refresh = r.u(8)
    if not intra or fh.refresh != 0xFF:
        if fh.error_resilient and seq["enable_order_hint"]:
            for _ in range(8):
                r.u(seq["order_hint_bits"])
    if not intra:
        if seq["enable_order_hint"]:
            fh.short_signaling = r.u(1)
            if fh.short_signaling:
                raise Unsupported("frame_refs_short_signaling (reads every slot's order hint)")
        for _ in range(7):
            fh.refs.append(r.u(3))
            if seq["frame_id_numbers"]:
                r.u(seq["delta_frame_id_len"])
    return fh


# ---------------------------------------------------------------- rewriting

@dataclass
class Stats:
    inserted: int = 0
    refresh_patched: int = 0
    tu_bytes: list = field(default_factory=list)


@dataclass
class TuInfo:
    frames: list          # [(FrameHdr, Obu)]
    shown: FrameHdr | None = None
    shown_obu: Obu | None = None


def _analyse(tus):
    seq = None
    infos = []
    for _, tu in tus:
        frames = []
        for o in split_obus(tu):
            if o.type == OBU_SEQUENCE_HEADER:
                seq = parse_sequence_header(tu[o.payload_off:o.payload_off + o.size])
            elif o.type in (OBU_FRAME_HEADER, OBU_FRAME):
                if seq is None:
                    raise ValueError("frame before sequence header")
                fh = parse_frame_header(tu[o.payload_off:o.payload_off + o.size], seq, o.tid, o.sid)
                frames.append((fh, o))
        ti = TuInfo(frames)
        for fh, o in frames:
            if fh.show_existing or fh.show_frame:
                ti.shown, ti.shown_obu = fh, o
        if ti.shown is None:
            raise ValueError("temporal unit shows no frame")
        infos.append(ti)
    return seq, infos


def _events(ti: TuInfo):
    """(reads, writes) slot sets of each frame of a TU, in order."""
    ev = []
    for fh, _ in ti.frames:
        if fh.show_existing:
            ev.append(({fh.idx}, set()))
        else:
            ev.append((set(fh.refs), {s for s in range(8) if fh.refresh >> s & 1}))
    return ev


def insert_repeats(data: bytes, repeats: list[int], stats: Stats | None = None) -> bytes:
    """Input and output: IVF, or a Section 5 OBU stream (detected by the IVF signature)."""
    stats = stats if stats is not None else Stats()
    ivf = data[:4] == b"DKIF"
    header, tus = read_ivf(data) if ivf else (None, read_obu_stream(data))
    if len(tus) != len(repeats):
        raise ValueError(f"{len(tus)} temporal units but {len(repeats)} repeat counts")
    seq, infos = _analyse(tus)
    if seq["frame_id_numbers"]:
        raise Unsupported("frame_id_numbers_present_flag (display_frame_id tracking not implemented)")
    if seq["decoder_model_info"] and not seq["equal_picture_interval"]:
        raise Unsupported("decoder model with per-frame presentation times")
    events = [_events(ti) for ti in infos]
    # slot contents: which TU's shown frame each slot holds (to find a slot for show_existing)
    holder = [None] * 8   # (tu index, frame index) of the frame in each slot
    out = []
    pts = 0
    for i, (_, tu) in enumerate(tus):
        ti = infos[i]
        k = repeats[i]
        tu = bytearray(tu)
        shown_slot = None
        for f, (fh, o) in enumerate(ti.frames):
            if fh.show_existing:
                if fh.idx is not None and holder[fh.idx] is not None and holder[fh.idx][2] == KEY_FRAME:
                    holder = [(i, f, KEY_FRAME)] * 8  # showing a key frame refreshes every slot
                continue
            for s in range(8):
                if fh.refresh >> s & 1:
                    holder[s] = (i, f, fh.frame_type)
        if k:
            fh, o = ti.shown, ti.shown_obu
            if fh.show_existing:
                if holder[fh.idx] and holder[fh.idx][2] == KEY_FRAME:
                    raise Unsupported(f"TU {i} shows an existing key frame, which may be shown only once")
                shown_slot = fh.idx
            elif fh.frame_type == KEY_FRAME:
                raise Unsupported(f"TU {i} is a shown key frame (showable_frame = 0): encode its first "
                                  "repeat as a real frame")
            elif fh.refresh:
                shown_slot = (fh.refresh & -fh.refresh).bit_length() - 1
            else:
                shown_slot = _dead_slot(events, i, ti.frames.index((fh, o)))
                if shown_slot is None:
                    raise Unsupported(f"TU {i}: frame is unreferenced and no reference slot is free")
                if fh.error_resilient and seq["enable_order_hint"]:
                    raise Unsupported("error-resilient frame: ref_order_hint signalling would change")
                bit = o.payload_off * 8 + fh.refresh_bitpos + (7 - shown_slot)
                tu[bit >> 3] |= 0x80 >> (bit & 7)
                fh.refresh |= 1 << shown_slot
                holder[shown_slot] = (i, ti.frames.index((fh, o)), fh.frame_type)
                stats.refresh_patched += 1
        out.append((pts, bytes(tu)))
        pts += 1
        if k:
            rep = show_existing_tu(shown_slot)
            for _ in range(k):
                out.append((pts, rep))
                pts += 1
                stats.inserted += 1
                stats.tu_bytes.append(len(rep))
    return write_ivf(header, out) if ivf else b"".join(tu for _, tu in out)


def _dead_slot(events, i, f):
    """A slot whose current content no frame after frame f of TU i reads before overwriting it."""
    later = [e for e in events[i][f + 1:]] + [e for ev in events[i + 1:] for e in ev]
    for s in range(8):
        dead = True
        for reads, writes in later:
            if s in reads:
                dead = False
                break
            if s in writes:
                break
        if dead:
            return s
    return None


def show_existing_tu(slot: int) -> bytes:
    """Temporal delimiter + OBU_FRAME_HEADER {show_existing_frame=1, frame_to_show_map_idx, trailing}."""
    payload = bytes([0x80 | (slot << 4) | 0x08])
    return bytes([OBU_TEMPORAL_DELIMITER << 3 | 2, 0]) + bytes([OBU_FRAME_HEADER << 3 | 2, len(payload)]) + payload
