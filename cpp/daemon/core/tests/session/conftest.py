# Each test here is bounded as the daemon's other suites are (../py/daemon_test_bound.py), and
# this directory is put on sys.path for the helpers module (importlib mode puts none there).
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent / "py"))

from daemon_test_bound import pytest_runtest_call, pytest_runtest_setup, pytest_runtest_teardown  # noqa: E402,F401
