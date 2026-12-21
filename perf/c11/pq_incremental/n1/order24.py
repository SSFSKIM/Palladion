"""Audit every ordered strip program: order24.py SHOT FIRST [--compact]."""
import sys

import skip

if __name__ == "__main__":
    compact = len(sys.argv) == 4 and sys.argv[3] == "--compact"
    if compact:
        sys.argv.pop()  # keep the shared launcher's SHOT FIRST contract and all guards
    skip.run("pq-order24-compact" if compact else "pq-order24")
