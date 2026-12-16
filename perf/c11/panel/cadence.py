"""Check the frozen 320 / every-sixth-frame proxy against native development movies."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess

import numpy as np


def _band(delta):
    n = np.count_nonzero(delta >= 16)
    return 0 if n == 0 else 1 if n * 100 < delta.size else 2


def _delta(a, b):
    return np.maximum(a, b) - np.minimum(a, b)


def audit(native, thumb, frames):
    """Compare endpoints at both sizes, then include every native sample between endpoints."""
    if frames < 1 or len(thumb) != (frames + 5)//6:
        raise ValueError("wrong thumbnail count")
    spatial, temporal = ([[0]*3 for _ in range(3)] for _ in range(2))
    pairs, quiet_span = [0]*3, [0]*3
    quiet_changes = []
    equal = seen = 0
    for i, y in enumerate(native):
        if i >= frames:
            raise ValueError("long native sequence")
        seen += 1
        if i:
            np.minimum(low, y, out=low)
            np.maximum(high, y, out=high)
            delta = _delta(y, prev)
            pairs[_band(delta)] += 1
            equal += int(not delta.any())
            if i % 6 == 0:
                j = i//6
                small = _band(_delta(thumb[j-1], thumb[j]))
                full = _band(_delta(first, y))
                span = _band(high-low)
                spatial[small][full] += 1
                temporal[full][span] += 1
                if small == 0:
                    quiet_span[span] += 1
                    if span:
                        quiet_changes.append([i, int(np.count_nonzero(_delta(first, y) >= 16)),
                                              int(np.count_nonzero(high-low >= 16))])
        if i % 6 == 0:
            first, low, high = y, y.copy(), y.copy()
        prev = y
    if seen != frames:
        raise ValueError("short native sequence")
    return dict(thumbnail_to_native=spatial, native_to_span=temporal,
                thumbnail_quiet_span=quiet_span, native_pairs=pairs, equal_y_pairs=equal,
                trailing_pairs=(frames-1) % 6, quiet_changes=quiet_changes)


def _planes(movie, small, extent=(1920, 1080)):
    vf = (r"select=not(mod(n\,6)),extractplanes=y,scale=320:180:flags=area+accurate_rnd+bitexact"
          if small else "extractplanes=y")
    w, h = (320, 180) if small else extent
    cmd = ["ffmpeg", "-v", "error", "-xerror", "-nostdin", "-filter_threads", "1", "-threads", "2",
           "-hwaccel", "none", "-i", movie, "-map", "0:v:0", "-vf", vf, "-fps_mode", "passthrough",
           "-threads", "1", "-f", "rawvideo", "-"]
    with subprocess.Popen(cmd, stdout=subprocess.PIPE) as proc:
        while raw := proc.stdout.read(w*h):
            yield np.frombuffer(raw, np.uint8).reshape(h, w)
        if proc.wait():
            raise ValueError(f"decode failed: {movie.name}")


def measure(root):
    panel = json.loads(Path(__file__).with_name("manifest.json").read_text())
    results = []
    for shot in panel["development"]["shots"]:
        folder = root / shot["project"] / "source/media/videos/scenes/1080p30"
        path = folder / (shot["scene"] + ".mp4")
        with path.open("rb") as movie:
            if hashlib.file_digest(movie, "sha256").hexdigest() != shot["movie_sha256"]:
                raise ValueError(f"movie changed: {path.name}")
        thumb = list(_planes(path, True))
        out = audit(_planes(path, False), thumb, shot["frames"])
        if list(map(sum, out["thumbnail_to_native"])) != [shot["intervals"][k] for k in ("quiet", "local", "broad")]:
            raise ValueError(f"thumbnail measurement drift: {path.name}")
        results.append(dict(project=shot["project"], scene=shot["scene"], **out))
    return results


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("reference_root", type=Path)
    for row in measure(parser.parse_args().reference_root):
        print(json.dumps(row, separators=(",", ":")))
