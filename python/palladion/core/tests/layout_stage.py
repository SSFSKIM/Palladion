"""The one refusal of `pld-ir build` a layout-dependent test may take for a build: pld-ir runs
no layout stage, so a package a pose with sets or an avoid places is refused at its close
(`PackageBuild::finish`, cpp/ir/src/build.cpp), after every check of the wire, as built
without that stage. A test asks for that outcome by name (`layout="pose"` or `"avoid"`), and
then nothing else passes: exit status 1, and stderr exactly one error record whose message is
that refusal, whole, for that reason."""

from __future__ import annotations

import json
import re
import subprocess

REASONS = {"pose": "a declared pose with sets lays it out", "avoid": "it states avoid"}


def _owed(reason: str) -> re.Pattern:
    return re.compile(rf"node \d+ is placed by the layout stage \({re.escape(reason)}\): no stage of this build laid "
                      r"the scene out, and the layout stage \(jobs::layout_stage\) places every such node")


def assert_built(r: subprocess.CompletedProcess, layout: str | None = None) -> None:
    """`r`, a `pld-ir build`, built (exit 0) where `layout` is None; where it names a reason
    (`REASONS`), refused at the close for that reason alone, and for nothing else."""
    if layout is None:
        assert r.returncode == 0, r.stderr or r.stdout
        return
    records = [ln for ln in r.stderr.splitlines() if ln.strip()]
    assert r.returncode == 1 and len(records) == 1, f"exit {r.returncode}: {r.stderr or r.stdout}"
    try:
        d = json.loads(records[0])
    except ValueError:
        raise AssertionError(f"not a diagnostic record: {records[0]}") from None
    assert d.get("code") == "PACKAGE_INVALID" and d.get("severity") == "error" \
        and _owed(REASONS[layout]).fullmatch(d.get("message", "")), r.stderr
