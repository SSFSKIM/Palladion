"""The gate's blob self-test data: 1 MiB that anyone can regenerate, so the
`gate-blobs-selftest` job proves the blob path without third-party data.

  tools/lib/py tools/lib/gate_blob_selftest.py put           this machine's store gets it (idempotent)
  python3 tools/lib/gate_blob_selftest.py check <file>       the job: <file> holds exactly these bytes
"""

import hashlib
import sys
import tempfile
from pathlib import Path

SIZE = 1 << 20


def data() -> bytes:
    out = bytearray()
    i = 0
    while len(out) < SIZE:
        out += hashlib.sha256(b"palladion gate blob self-test %d" % i).digest()
        i += 1
    return bytes(out[:SIZE])


def main(argv: list[str]) -> int:
    if argv[:1] == ["check"] and len(argv) == 2:
        if Path(argv[1]).read_bytes() != data():
            print(f"{argv[1]}: not the self-test bytes", file=sys.stderr)
            return 1
        return 0
    if argv == ["put"]:
        root = Path(__file__).resolve().parents[2]
        sys.path.insert(0, str(root / "tools/lib"))
        import gate_blobs

        with tempfile.NamedTemporaryFile() as f:
            f.write(data())
            f.flush()
            print(gate_blobs.local_store(root).put_file(f.name))
        return 0
    print(__doc__, file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
