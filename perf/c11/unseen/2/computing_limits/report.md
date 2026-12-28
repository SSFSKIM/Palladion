`scene.py` is final: 53 s at 60 fps on estimated word times. Judged from stills and frame strips, not playing video.

**The shot: lim (x²−4)/(x−2) as x→2**
- 0–10 s: putting 2 in gives 0/0; the view dives through it into squared paper.
- 10–24 s: a 2×2 corner is taken from the square x². The border left is the top (area); its thickness is the bottom.
- 24–35 s: the border unfolds into a strip. The thickness cancels, leaving the length, x+2.
- 35–47 s: x nears 2 from above, then below. Area and thickness vanish; the length settles on 4.
- 47–53 s: the limit is 4.

**Worked around**
- `TransformMatchingTex` crumpled a small 2 growing into a large one; I used fades.
- Lint's only findings are dozens of `TEXT_STRUCK` warnings for the faint paper lines behind the type. `# lint: ok` on the lines' statement didn't silence them, so they remain.

**Misleading in the guide**
- It doesn't say that `MathTex` ignores `set_theme(color=...)` and stays white.
- `names=("$x$", ...)` suggests `$` works in `P.Readout`; it prints dollar signs.

I read `then.txt`, the follow-up message in my directory, before starting; I didn't design for it.
