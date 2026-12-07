"""Running the reference harness's commands from this directory's drivers (judge_fixtures.py,
tier0_hashes.py) without letting anything machine-local into the logs.

The repository is public (C1 FD2), and a child's output or a Python traceback can name the
checkout, the user's home or a temporary directory. So a child's output is never forwarded:
a failure is reported as the driver, an allowlisted tool and case, and the exit status, and an
exception as its type alone. The driver's own output is built from identifiers and numbers.
"""
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
GENERATOR = ROOT / 'tests/reference/fixtures/generate.py'
FIXTURES = ['F-abut-white', 'F-abut-color', 'F-axis', 'F-coverage']
MODES = ['hybrid64', 'analytic', 'mask64']


def run(prog, cmd, what, ok=(0,), cwd=None):
    """Runs cmd with its output captured; on an exit outside `ok` writes `prog: what exited N`
    and exits 2. `what` must be built from identifiers only (a tool name, a fixture, numbers)."""
    p = subprocess.run([str(c) for c in cmd], capture_output=True, text=True, cwd=cwd)
    if p.returncode not in ok:
        sys.stderr.write(f'{prog}: {what} exited {p.returncode}\n')
        raise SystemExit(2)
    return p


def guard(prog, main):
    """Runs main() and exits with its status; an exception is reported by its type alone, exit 2."""
    try:
        code = main()
    except Exception as e:  # noqa: BLE001 - its message and traceback may carry paths
        sys.stderr.write(f'{prog}: stopped by {type(e).__name__}\n')
        code = 2
    sys.exit(code)
