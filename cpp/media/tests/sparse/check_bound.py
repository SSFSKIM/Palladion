"""Compare completed direct output with the earlier file-backed atlas proof."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from slices import check, packets, verify

for layout in ("nv12", "rgba"):
    previous, current = (Path(root)/layout/"lavapipe" for root in sys.argv[1:])
    check(not (current/"atlas.raw").exists(), "raw intermediate")
    check((current/"fresh.sha256").read_bytes() == (previous/"fresh.sha256").read_bytes(),
          "different reference")
    config, frames = packets(previous/"worker-edit.mkv", 10)
    check(config["pix_fmt"] == ("bgra" if layout == "rgba" else "yuv420p"), "layout")
    verify(current, current/"worker-edit.mkv", config, frames)
    print(layout, len(frames), "identical packets; verified tags and independent parts")
