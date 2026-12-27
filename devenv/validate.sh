#!/usr/bin/env bash
# The quickest real check of the environment: the install's programs run, and the Python SDK's IR tests pass on its Python.
set -euo pipefail

install="$(tools/env --install-dir)"
[ -d "$install" ] || { echo "no dependency install for this lock at $install (devenv/setup.sh says what makes it)" >&2; exit 1; }
tools/env bash -euc 'ffmpeg -v error -f lavfi -i testsrc=duration=0.1 -f null -; flatc --version; slangc -v; cargo --version'
tools/env python3 -m pytest -q python/palladion/ir/tests
