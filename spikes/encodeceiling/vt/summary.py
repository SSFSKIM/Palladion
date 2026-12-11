#!/usr/bin/env python3
"""One line per vtceil JSON record: summary.py RESULTS.jsonl [...]"""
import json, sys

for path in sys.argv[1:]:
    for line in open(path):
        r = json.loads(line)
        if r.get("tool") == "matrix":
            if "group" in r:
                print(f"  group {r['group']}: fps_sum {r['fps_sum']} {r['codecs']} {r['fps']} late_ms {r['start_late_ms']} ok {r['ok']}")
            continue
        s = r.get("surfaces", {})
        v = r.get("verify", {})
        e = r.get("encoder", {})
        print(f"{r.get('tag', '?'):28s} ok={r.get('ok')} fps={r.get('fps')} hw={e.get('hardware')} in={r.get('source', {}).get('input_format')}"
              f" verify={v.get('pass')} psnrY>={v.get('psnr_min', {}).get('y')} flushes={r.get('flushes')} max_out={r.get('max_outstanding')}"
              f" emit_ooo={r.get('emitted_out_of_order')} call_max_ms={r.get('encode_call_ms', {}).get('max')}"
              + (f" | pool={s.get('pool_surfaces')} ({s.get('pool_mb')} MB, {s.get('surface_alloc_bytes')} B each) in_flight={s.get('max_in_flight')}"
                 f" rel_ooo={s.get('released_out_of_order')} rel_before_out={s.get('released_before_output')} rel_on_take={s.get('released_on_take')}"
                 f" not_rel={s.get('not_released')} rel_after_out_ms={s.get('release_after_output_ms')}" if s else "")
              + (f" ERROR {r['error']}" if r.get("error") else "")
              + (f" PROBLEMS {v.get('problems', [])[:3]}" if v and not v.get("pass") else ""))
