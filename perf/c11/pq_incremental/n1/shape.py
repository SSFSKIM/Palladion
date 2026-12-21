"""Private stroke comparison; only the frozen parallax crossing."""
import sys

import skip


if __name__ == "__main__":
    if sys.argv[1:] != ["illustration", "116"]:
        raise SystemExit("expected illustration 116")
    skip.run("pq-shape")
