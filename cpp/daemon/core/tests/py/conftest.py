# Each test here is bounded (daemon_test_bound.py). importlib mode (pytest.ini) puts no test
# directory on sys.path, so this one is added for the module and for test_daemon's importers.
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from daemon_test_bound import pytest_runtest_call, pytest_runtest_setup, pytest_runtest_teardown  # noqa: E402,F401
