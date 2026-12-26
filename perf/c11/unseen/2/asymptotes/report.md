**Shot (49.0 s, 60 fps, 16:9):** AP Calculus AB lesson defining asymptotes by limits via $f(x)=\frac{2x^2+x-1}{x^2-x-2}$.

- **0.0–11.5 s (Intro):** Draws both branches, introduces $f(x)$, morphs to $\frac{(2x-1)(x+1)}{(x-2)(x+1)}$, and underlines both denominator factors.
- **11.5–21.5 s (Hole):** Cancels $(x+1)$ to $\frac{2x-1}{x-2}\;(x\neq-1)$, converges gold probes to $(-1,1)$ with live readouts, opens the hole ring, and adds the limit card.
- **21.5–34.5 s (Vertical asymptote):** Draws $x=2$, runs left/right coral probes ($f(x)\to -5.50,\,+9.50$) with live readouts, and adds the vertical-asymptote card.
- **34.5–49.0 s (Horizontal asymptote):** Shows $\to\frac{2x}{x}=2$, draws $y=2$, zooms `LiveRange` from $[-5,9]$ to $[-38,42]$ as both tails lock onto $y=2$ ($38.00,\,+2.08$), and adds the final card.

**Workarounds:**
- Plotted continuous branches separately (`Axes.plot` on `LiveRange` forbids `discontinuities=`).
- Replaced denominator `SurroundingRectangle` boxes with underlines after `TEXT_STRUCK: "runs through 1 letter outline(s)"`.
- Switched `P.SEMIBOLD` to `P.BOLD` after `FontWeightWarning: "Noto Sans is there in NORMAL and BOLD only"`.
- Condensed the VA card to $\lim_{x\to 2^\pm}f(x)=\pm\infty$ after `AREA_MISFIT: "0.83 high where there is 0.37"`.

**Guide:** `docs/authoring.md` doesn't mention that `LiveRange` rejects `discontinuities=` or that `select_tex` matches every occurrence (worked around via `(x + 1)` vs `(x+1)`).
