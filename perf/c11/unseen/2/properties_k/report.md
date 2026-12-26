**Shot (56.5 s, 60 fps, 16:9, `--strict` clean):**
- **0.0–21.0 s — Magnitude of K:** Introduces $A \rightleftharpoons B$ ($K=[B]/[A]$), a 48-particle equilibrium chamber with live `[A]`/`[B]` ratio bar, live $K=10^p$ readout with three regime cards, and a log $K$-scale ($10^{-6}$–$10^6$) pivoting on $K=1$. Sweeps $10^{-3}$ (reactant-favored), $1$ (comparable), and $10^{3}$ (product-favored).
- **21.0–34.0 s — Reverse ($1/K$):** Transitions to a wide derivation card; reversing $A \rightleftharpoons B$ inverts $10^3$ to $10^{-3}$ via a coral arc mirroring across $1$.
- **34.0–44.0 s — Scale ($K^n$):** Doubling $A \rightleftharpoons B$ to $2A \rightleftharpoons 2B$ doubles a violet vector from $10^2$ to $10^4$.
- **44.0–56.5 s — Add ($K_1 K_2$) & summary:** Adds $10^4$ and $10^{-1}$ as $+4$/$-1$ shifts landing at $10^3$, then reveals three rule cards over $K=1$.

**Workarounds & guide gaps:**
- `Flex(..., align=P.LEFT)` raised `TypeError: unhashable type: 'numpy.ndarray'`; guide doesn't contrast `Flex` CSS strings (`"start"`/`"center"`) with `area.place` vectors.
- `VGroup` refused `Flex`/`Layer`/`Readout` (`TypeError: Only values of type VMobject can be added as submobjects of VGroup`); used `P.Group`.
- `area.place(Flex(...), align=P.RIGHT)` stayed left-aligned (`justify="start"`), causing `TEXT_OVERLAP`; fixed with `.columns(...)` and `justify="end"`.
- `DecimalNumber(..., unit=r"\%")` ignored `set_theme(number_font="Noto Sans Mono")` until given `font="Noto Sans Mono", unit="%"`.
