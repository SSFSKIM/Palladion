"""Under a sanitizer (PLD_SANITIZED, by CMakeLists.txt) every test walks its way through the renderer once, with the fewest points and instants:
the statements that judge figures are left out there (python -O), and what fails is a sanitizer's report or an end that is none of the
renderer's own. The release build judges the figures."""

import os
import re
import subprocess

import pytest

REPORT = re.compile(r"(Address|Leak|Thread|UndefinedBehavior)Sanitizer|runtime error:")
OWN = (0, 1, 2, 3)  # drawn; an error it names; a use it doesn't know; refused


@pytest.fixture(autouse=os.environ.get("PLD_SANITIZED") == "1", scope="session")
def _sparing():
    """The renderer's runs, each with few points and instants."""
    run, renderer = subprocess.run, os.environ["PLD_EXACT_FRAME"]

    def sparing(command, *args, check=False, **kw):
        if str(command[0]) != renderer:
            return run(command, *args, check=check, **kw)
        done = run([*command, "--tolerance", "1000", "--least", "16", "--most", "16", "--instants", "2"], capture_output=True, text=True)
        if done.returncode not in OWN or REPORT.search(done.stderr):
            pytest.fail("%s\nended with %d:\n%s" % (" ".join(map(str, command)), done.returncode, done.stderr), pytrace=False)
        if check:
            done.check_returncode()
        return done

    subprocess.run = sparing
    yield
    subprocess.run = run
