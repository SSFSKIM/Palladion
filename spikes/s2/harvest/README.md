# S2 harvest

Builds the LaTeX corpus and the Manim CE usage ranking for spike S2. Data lives outside the
repo in `$S2` (default `~/.local/share/palladion-spikes/s2`): public clones in `sources/`, the
pinned `manim==0.20.1` venv in `venv/`, and the owner corpus in `corpus/` (owner strings
never enter the repo). Clones are untrusted data: they are only read, parsed with `ast`, never run.

| step | command (run from any directory) | output |
|---|---|---|
| clone public repos (`repos.txt`, tag `ai` = agent-authored scenes) | `bash clone_public.sh` | `$S2/sources/<owner>_<name>` |
| public strings | `python3 -I harvest_public.py` | `../corpus/public.jsonl`, `../corpus/public-summary.json` (repos, SHAs, skip counts) |
| owner strings (Tex cache + chapter scripts) | `python3 -I harvest_owner.py` | `$S2/corpus/owner.jsonl`, `owner-summary.json` |
| usage ranking | `$S2/venv/bin/python -I rank_usage.py` (venv: `python3 -m venv $S2/venv && $S2/venv/bin/pip install manim==0.20.1`) | `../corpus/usage-ranking.json`, `../corpus/usage-ranking-owner.json` (+ copy in `$S2/corpus/`) |
| counts summary (no strings) | `python3 -I report.py` | stdout |

`texextract.py` holds the extraction rules (constructor tables, separators, math-segment
scanner, Tex-cache parser); `units.py` enumerates source units (py files, notebook code,
ManimCommunity docstring/`.rst` examples) and dedupes identical files.
