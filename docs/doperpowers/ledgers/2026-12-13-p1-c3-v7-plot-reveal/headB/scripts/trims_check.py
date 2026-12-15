"""Whether any node of the given packages has a reversed trim range (TrimEnd < TrimStart) at any frame, by the
package's own evaluator (pld-ir evaluate's properties). For C3's trunk switch to cbdcfcf9a, whose only engine source
change from 7444e3931 under cpp/eval, cpp/curve, cpp/render/tier0 and cpp/scene is #345's reversed range.
    python3 trims_check.py <pld-ir> <frames, e.g. 0:241> <package> ..."""
import json
import subprocess
import sys

PLD, FRAMES, PACKAGES = sys.argv[1], sys.argv[2], sys.argv[3:]


def num(v):
    v = v[0] if isinstance(v, list) else v
    return float.fromhex(v) if isinstance(v, str) else float(v)


bad = 0
for pk in PACKAGES:
    out = subprocess.run([PLD, "evaluate", pk, "--frames", FRAMES], check=True, capture_output=True, text=True).stdout
    frames = trimmed = 0
    least, reversed_at = None, []
    for line in out.splitlines():
        e = json.loads(line)
        frames += 1
        for nid, n in e["nodes"].items():
            props = {k.replace("_", "").lower(): v for k, v in n.get("properties", {}).items()}
            if "trimstart" not in props and "trimend" not in props:
                continue
            trimmed += 1
            d = num(props.get("trimend", "1")) - num(props.get("trimstart", "0"))
            least = d if least is None else min(least, d)
            if d < 0:
                reversed_at.append((e.get("frame"), nid))
    bad += len(reversed_at) + (trimmed == 0)  # a package with no trim read at all is not a pass
    print(f"{pk}: {frames} frames, {trimmed} trimmed node-frames, least TrimEnd - TrimStart "
          f"{'none' if least is None else repr(least)}, reversed at {reversed_at[:10] or 'none'}", flush=True)
sys.exit(1 if bad else 0)
