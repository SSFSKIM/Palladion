"""Which stated length makes Manim's count come out as N frames, for a wait forced non-static
(len(np.arange(0, R, 1/fps)), scene.py:1088) and for a frozen one (int(R / (1/fps)), cairo_renderer.py:207-211).
Checks R = N/fps, R = (N - 1/2)/fps and R = (N + 1/2)/fps for N = 1..108,000 at 24, 25, 30, 50 and 60 fps.
No scene loop: the two formulas as the pinned source writes them.
Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I lengths.py"""
import numpy as np
for fps in (24, 25, 30, 50, 60):
    T = 1 / fps
    Ns = range(1, 108001)
    def arange(R): return len(np.arange(0, R, T))
    def frozen(R): return int(R / T)
    bad = {
        "non-static, R = N/fps": sum(arange(N / fps) != N for N in Ns),
        "non-static, R = (N - 1/2)/fps": sum(arange((N - 0.5) / fps) != N for N in Ns),
        "frozen, R = N/fps": sum(frozen(N / fps) != N for N in Ns),
        "frozen, R = (N + 1/2)/fps": sum(frozen((N + 0.5) / fps) != N for N in Ns),
    }
    print(f"fps {fps}: counts that are not N, of {len(Ns)}: {bad}")
