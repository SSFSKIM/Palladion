"""Structure of the HEVC files: picture order, reference sets, buffer occupancy, level limits, timing and HRD signalling."""
import sys, os, subprocess, re, json
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hevc
FF = os.environ["FF"]
# H.265 Table A.8 / A.9, Main tier: luma samples per second, slice segments per picture, kbit/s
LEVEL = {120: (66846720, 75, 12000), 123: (133693440, 75, 20000), 150: (267386880, 200, 25000)}
for f in sys.argv[1:]:
    es = subprocess.run([FF, "-v", "error", "-i", f, "-map", "0:v:0", "-c", "copy", "-bsf:v", "hevc_mp4toannexb", "-f", "hevc", "-"], capture_output=True).stdout
    head = subprocess.run([FF, "-v", "info", "-i", f, "-map", "0:v:0", "-frames:v", "1", "-c", "copy", "-bsf:v", "hevc_mp4toannexb,trace_headers", "-f", "null", "-"], capture_output=True, text=True).stderr
    sig = {m[1]: int(m[2]) for m in re.finditer(r"\]\s+\d+\s+(\S*(?:level_idc|max_dec_pic\S*|reorder\S*|latency\S*|hrd\S*|timing_info\S*))\s+[01]*\s*=\s*(-?\d+)", head)}
    spss, ppss, infos, size, segs, seis = {}, {}, [], [], [], set()
    for au in hevc.split_access_units(es):
        n = 0; first = None
        for nal in au:
            t = hevc.nal_type_of(nal)
            if t == 33: s = hevc.parse_sps(hevc.unescape(nal)); spss[s["id"]] = s
            elif t == 34: p = hevc.parse_pps(hevc.unescape(nal)); ppss[p["id"]] = p
            elif t in (39, 40): seis.add(nal[2])
            elif t < 32:
                n += 1
                if first is None: first = hevc._parse_slice_nal(nal, spss, ppss)[0]
        infos.append((first, spss[ppss[first.pps_id]["sps_id"]], ppss[first.pps_id])); size.append(sum(map(len, au))); segs.append(n)
    pocs = hevc._old_pocs(infos); dpb, occ, missing, order, step, prev = set(), 0, 0, 0, 0, None
    for (si, sps, _), poc in zip(infos, pocs):
        if hevc.is_idr(si.nal_type): dpb = set()
        else:
            refs = {poc + d for d, _ in si.rps.entries()}; missing += len(refs - dpb); dpb &= refs; order += poc <= prev; step = max(step, poc - prev)
        dpb.add(poc); prev = poc; occ = max(occ, len(dpb))
    lv = sig["general_level_idc"]; sr, sg, br = LEVEL[lv]
    print(os.path.basename(f), json.dumps(dict(pictures=len(infos), idr=sum(hevc.is_idr(i[0].nal_type) for i in infos), order_faults=order, missing_references=missing, largest_poc_step=step, max_poc=max(pocs), poc_lsb_bits=infos[0][1]["log2_max_poc_lsb"],
        pictures_held=occ, buffer_declared=infos[0][1]["max_dec_pic_buffering"][-1], level=lv / 30, luma_rate_ok=1920 * infos[0][1]["height"] * 60 <= sr, segments=f"{max(segs)}/{sg}", peak_kbit=f"{round(max(sum(size[i:i + 60]) for i in range(len(size))) * 8 / 1000)}/{br}", smallest_picture=min(size), temporal_ids=sorted({i[0].tid for i in infos}), sei=sorted(seis),
        timing=sig.get("vui_timing_info_present_flag"), hrd=sig.get("vui_hrd_parameters_present_flag"), reorder=sig.get("sps_max_num_reorder_pics[0]"))), flush=True)
