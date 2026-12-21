"""Native color motion in completed chapters. No speed or production-weight estimates."""
import hashlib
import json
from pathlib import Path
import subprocess

from . import masters


def blocks(lines, frames):
    """Keep the transition into each picture, including across block boundaries."""
    result = []
    count = 0
    for line in lines:
        y, union, yt, ut = map(int, line.split())
        if not (0 <= y <= union <= 1920*1080 and 0 <= yt <= ut <= 2040 and
                yt <= y <= yt*1024 and ut <= union <= ut*1024 and ut-yt <= union-y):
            raise ValueError("inconsistent motion counts")
        if count % 300 == 0:
            result.append([0]*9)
        b = result[-1]
        b[0] += 1
        for i, area, tiles in ((1, y, yt), (5, union, ut)):
            b[i] += area != 0
            b[i+1] += area >= 20736
            b[i+2] += area
            b[i+3] += tiles
        count += 1
    if count != frames-1 or not count:
        raise ValueError("wrong number of decoded pictures")
    return result


def measure(probe, path, row):
    with path.open("rb") as src:
        if hashlib.file_digest(src, "sha256").hexdigest() != row["final"]["sha256"]:
            raise ValueError("changed master")
    data = subprocess.run([probe, path], capture_output=True, check=True)
    if data.stderr:
        raise ValueError(data.stderr.decode())
    return dict(project=row["project"], sha256=row["final"]["sha256"],
                blocks=blocks(data.stdout.splitlines(), row["final"]["video"]["frames"]))


def collect(probe, root):
    for row in masters.load():
        path = root/row["project"]/"source"/row["file"]
        yield measure(probe, path, row)
