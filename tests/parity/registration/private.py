"""Where the registration scripts may write. Everything they write names videos, scenes or
files of the reference set, so it goes under one private root on this machine and nowhere
else: not this checkout, not another worktree, not a synced folder."""
from pathlib import Path

ROOT = Path.home() / ".local/share/palladion-c3"


def private(path, what: str) -> Path:
    """`path` resolved, or an exit if it does not lie inside the private root."""
    p = Path(path).expanduser().resolve()
    if ROOT.resolve() not in p.parents:
        raise SystemExit(f"{what} is written under {ROOT} and nowhere else, not at {p}")
    return p
