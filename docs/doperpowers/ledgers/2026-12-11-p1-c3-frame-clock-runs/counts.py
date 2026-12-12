"""Manim's two frame-count formulas over many durations (no scene loop; the formulas as the pinned source writes them:
play and non-static wait len(np.arange(0, d, 1/fps)) scene.py:1088; static wait int(d / (1/fps)) cairo_renderer.py:207-211).
Also whether int(d * fps), the composite's wording, ever differs from int(d / (1/fps)).
Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I counts.py"""
import numpy as np
for fps in (30, 60):
    T = 1 / fps
    durs = sorted({n / fps for n in range(1, 1201)} | {k / 100 for k in range(1, 2001)} | {k / 10 for k in range(1, 201)})
    plays_plus = [d for d in durs if abs(d * fps - round(d * fps)) < 1e-9 and len(np.arange(0, d, T)) != round(d * fps)]
    static_minus = [d for d in durs if abs(d * fps - round(d * fps)) < 1e-9 and int(d / T) != round(d * fps)]
    wording = [d for d in durs if int(d / T) != int(d * fps)]
    print(f"fps {fps}: whole-frame durations n/fps (n<=1200) or k/100, k/10 s: {len(durs)} durations")
    print(f"  arange count != n: {len(plays_plus)}; first: {[round(d*fps) for d in plays_plus[:8]]} (n)")
    print(f"  int(d/(1/fps)) != n: {len(static_minus)}; first: {[round(d*fps) for d in static_minus[:8]]} (n), e.g. {[d for d in static_minus[:4]]} s")
    print(f"  int(d/(1/fps)) != int(d*fps) anywhere: {len(wording)}; first: {wording[:6]}")
