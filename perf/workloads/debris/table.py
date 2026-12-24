"""measure.py's rows as Markdown: the medians of every field's takes."""
from __future__ import annotations

import statistics


def table(rows: list[dict]) -> str:
    got: dict[tuple, list[dict]] = {}
    for r in rows:
        if "failed" not in r:
            got.setdefault((r["spec"], r["row"], r.get("size"), r.get("steps")), []).append(r)
    specs = list(dict.fromkeys(r["spec"] for r in rows))

    def of(spec, row, size=None, steps=None, *, key, sub=None):
        have = [r[key] if sub is None else sum(v for k, v in r[key].items() if sub(k)) for r in got.get((spec, row, size, steps), []) if key in r]
        have = [h for h in have if h is not None]
        return statistics.median(have) if have else None

    def text(v, digits=3) -> str:
        if v is None:
            return "–"
        if isinstance(v, str):
            return v
        return f"{v:,.0f}" if abs(v) >= 100 else f"{v:.{digits}g}"

    def lines(head: list[str], body: list[list]) -> list[str]:
        return ["| " + " | ".join(head) + " |", "|" + "---|" * len(head), *("| " + " | ".join(text(c) for c in b) + " |" for b in body if any(c is not None for c in b[1:]))]

    out = ["### Before the first frame", ""]
    out += lines(["field", "nodes, s", "wire, s", "script MB", "wire MB", "build, s", "package MB", "open, ms"],
                 [[s, of(s, "python", key="nodes"), of(s, "python", key="wire"), of(s, "python", key="wire_mb"),
                   *(x and x / 1e6 for x in (of(s, "python", key="wire_bytes"),)), of(s, "build", key="seconds"),
                   *(x and x / 1e6 for x in (of(s, "build", key="bytes"),)), of(s, "cpu", steps="1", key="open_ms")] for s in specs])
    out += ["", "### A frame on one thread, ms (no GPU)", ""]
    out += lines(["field", "steps", "describe", "of it sealing", "graph", "frame data", "motions of two views", "records MB", "description MB", "a worker's MB"],
                 [[s, k, *(of(s, "cpu", steps=k, key=x) for x in ("describe_ms", "seal_ms", "graph_ms", "frame_data_ms")),
                   of(s, "cpu", steps=k, key="motions_ms") if k == "8v" else None, *(of(s, "cpu", steps=k, key=x) for x in ("records_mb", "description_mb", "worker_mb"))]
                  for s in specs for k in ("1", "8", "8v") if (s, "cpu", None, k) in got])
    out += ["", "### Describing every frame of the shot before the first is drawn (the plan of a video), ms of a frame", ""]
    out += lines(["field", "steps", "CPU, 1 thread", "of it moving the objects", "CPU, 2 threads", "CPU, all threads", "wall, 2 threads", "wall, all threads"],
                 [[s, k, *(of(s, "describe", steps=k, key=x) for x in ("cpu_ms_1", "advance_ms", "cpu_ms_2", "cpu_ms_16", "wall_ms_2", "wall_ms_16"))]
                  for s in specs for k in ("1", "8") if (s, "describe", None, k) in got])
    raster = lambda k: k.endswith(".opaque") and "resolve" not in k or ".shutter.view0" in k or ".shutter.view1" in k  # noqa: E731
    out += ["", "### A frame in the loop, ms", ""]
    out += lines(["field", "size", "steps", "a frame", "described before", "pool's CPU", "write", "place + encode", "GPU", "of it raster", "GPU MHz", "frames' GPU MB", "meshes' GPU MB"],
                 [[s, z, k, of(s, "rate", z, k, key="frame_ms"), of(s, "held", z, k, key="frame_ms"), of(s, "rate", z, k, key="cpu_ms", sub=lambda n: n == "pool"),
                   of(s, "rate", z, k, key="write_ms"),
                   (of(s, "rate", z, k, key="place_ms") or 0) + (of(s, "rate", z, k, key="encode_ms") or 0) if (s, "rate", z, k) in got else None,
                   *(x and x / 1e6 for x in (of(s, "passes", z, k, key="node_ns", sub=lambda n: True), of(s, "passes", z, k, key="node_ns", sub=raster))),
                   of(s, "rate", z, k, key="gpu_mhz"), of(s, "rate", z, k, key="gpu_frames_mb"), of(s, "rate", z, k, key="gpu_meshes_mb")]
                  for s in specs for z in ("1080p", "4k") for k in ("1", "8", "8v") if (s, "rate", z, k) in got])
    out += ["", "### What a user waits for, s", ""]
    out += lines(["field", "size", "steps", "video (240 frames), first", "of it the plan", "again", "renderer", "daemon MB", "GPU MB", "first picture", "after a colour edit", "after a move"],
                 [[s, z, k, of(s, "master", z, k, key="first_wall"), of(s, "master", z, k, key="first_plan"), of(s, "master", z, k, key="again_wall"),
                   next((r.get("first_renderer") for r in got.get((s, "master", z, k), [])), None), of(s, "master", z, k, key="daemon_mb"), of(s, "master", z, k, key="gpu_mb"),
                   of(s, "preview", z, k, key="first"), of(s, "preview", z, k, key="edit"), of(s, "preview", z, k, key="move")]
                  for s in specs for z in ("1080p", "4k") for k in ("1", "8", "8v") if (s, "master", z, k) in got or (s, "preview", z, k) in got])
    if any(row == "seen" for _, row, *_ in got):
        out += ["", "### Fields all round the camera: rocks", ""]
        out += lines(["field", "outside the picture", "hidden by others", "seen", "share of the picture covered", "pixels that differ without the first", "without both"],
                     [[s, *(of(s, "seen", key=k) for k in ("outside", "hidden", "seen", "covered", "pixels_other_without_outside", "pixels_other_without_unseen"))]
                      for s in specs if (s, "seen", None, None) in got])
    failed = [r for r in rows if "failed" in r]
    if failed:
        out += ["", "### Refused or failed", "", *(f"- {r['row']} {r['spec']} {r.get('size', '')} {r.get('steps', '')}: {r['failed'].strip().splitlines()[-1]}" for r in failed)]
    return "\n".join(out)
