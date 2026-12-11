"""Points per curve for representative plot families at the axes sizes the owner's scripts use, through the calibrated
sampler model (sampler_sim.py; factor 2 reproduces the engine's measured 234 and 918)."""
import math, sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from sampler_sim import count, TOL

def fam(L, H):
    return {
        "line": lambda t: (L * t, H * t),
        "parabola": lambda t: (L * t, H * t * t),
        "exp growth": lambda t: (L * t, H * (math.exp(3 * t) - 1) / (math.e ** 3 - 1)),
        "bell (sigma=L/8)": lambda t: (L * t, H * math.exp(-0.5 * ((t - 0.5) / 0.125) ** 2)),
        "sine, 1 period": lambda t: (L * t, H / 2 * math.sin(2 * math.pi * t)),
        "sine, 3 periods": lambda t: (L * t, H / 2 * math.sin(6 * math.pi * t)),
        "sine, 10 periods": lambda t: (L * t, H / 2 * math.sin(20 * math.pi * t)),
        "1/x from x=0.05": lambda t: (L * (0.05 + 0.95 * t), H * 0.05 / (0.05 + 0.95 * t)),
        "circle r=H/2 (parametric)": lambda t: (H / 2 * math.cos(2 * math.pi * t), H / 2 * math.sin(2 * math.pi * t)),
    }

for label, (L, H) in {"small 3.5x1.8": (3.5, 1.8), "median 6x3.5": (6.0, 3.5), "large 9x4.9": (9.0, 4.9)}.items():
    row = {k: count(f, 0.0, 1.0, TOL, 2.0) for k, f in fam(L, H).items()}
    print(label, row)
