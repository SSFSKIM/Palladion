"""Join the Worker-derived live replacement stream through the delivery experiment."""
import os
from pathlib import Path
import sys
from tempfile import TemporaryDirectory

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(1, os.environ["PALLADION_RUNTIME_DIR"])
import delivery
import live
import rice
from slices import CUT, N, check, selected


def compare(root, rgb):
    seed = root/"worker-seed.mkv"
    plan = selected(root, 10)
    slots = sorted(set.union(*plan))
    fmt = "bgra" if rgb else "yuv420p"
    size = rice.W * rice.H * (8 if rgb else 3) * len(slots) // 2
    fresh = [bytes.fromhex(h) for h in (root/"fresh.sha256").read_text().splitlines()]
    check(len(fresh) == N, "oracle length")

    # Simulate retained state at cold verification. The original
    # JoinedFile.Flight already checked the seed against dense renders.
    with delivery.Reader(seed, rgb) as f:
        profile = f.profile
        headers = []
        for i in range(N):
            row = delivery.split(f.take(i))
            if i < 2:
                headers.append([bytes(piece[:int(n)]) for piece, n in
                                zip(row, rice.LENGTHS[fmt], strict=True)])
            del row
        identity = f.finish()
    rice.profile(headers, fmt)

    def supply(short):
        with (root/"atlas.raw").open("rb") as src:
            for i in range(N):
                raw = src.read(size)
                if short and i == N-1:
                    raw = raw[:-1]
                yield slots, plan[i//CUT], raw
                del raw
            check(not src.read(1), "atlas trailing input")

    with TemporaryDirectory(dir=root) as tmp:
        dest = Path(tmp)/"edit.mkv"

        def submit(short):
            return delivery.publish(seed, identity, profile, plan,
                                    live.live(fmt, headers, supply(short)), fresh, dest, rgb)

        try:
            submit(True)
        except ValueError as e:
            check("extent" in str(e) and not dest.exists(), "failed publication not private")
        else:
            raise AssertionError("accepted truncated last atlas frame")
        result, work = submit(False)
        # Outside the candidate. Compare ordered payloads to the verified
        # history-major version, not just the final decoded pictures.
        control = delivery.check(root/"worker-edit.mkv", rgb, fresh)
        check(control.packets == result.packets, "mux changed a packet")
        print(fmt, "headers", sum(len(p) for row in headers for p in row),
              "publish", work, "verification", result.io, "packet parity", len(result.packets))


if __name__ == "__main__":
    for name in ("nv12", "rgba"):
        compare(Path(sys.argv[1])/name/"lavapipe", name == "rgba")
