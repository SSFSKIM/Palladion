# A following number animated by a copying play, over the whole owner set (a static shape match, not a run)

Population: 4232 distinct scenes [5674 entries]. Counts are scenes, distinct [entries].

A match: a DecimalNumber, Integer or Variable x with `x.add_updater(f)`, f (a lambda or a def) calling `.set_value(...)` of an expression of `T.get_value()` (direct: `T.get_value()` alone or under int/round/float; derived: any other expression), and a later play of the same function, with no `x.clear_updaters()`, `x.remove_updater(...)` or `x.suspend_updating()` between them in source order, whose leaf animation (through groups) is FadeIn, FadeOut, Write, Indicate, `.animate` or the Transform family on x, or on a group built from x.

(i) the play changes a channel the follow writes. In the pinned release, set_value rebuilds the glyphs, keeps the current size (font_size is read from the height) and the fixed edge's point, and ends in init_colors(), which re-applies the parent's current colour but the stored fill_opacity/stroke_opacity attributes (which animations' interpolate_color does not touch). So it rewrites points and opacity and carries position, size and whole-object colour. Changed: any fade (opacity), Write (partial points), the Transform family (points), `.animate` with an opacity, fill, stroke or style setter or become (become, fade, fade_to, match_style, set_background_stroke, set_fill, set_fill_opacity, set_opacity, set_sheen, set_stroke, set_stroke_opacity, set_style). Kept: Indicate (a copy scaled and recoloured whole) and any other `.animate` (position, size, set_color).
(ii) the tracker T moves in that play: `T.animate...` or a `T.set_value`/`T.increment_value` call among its arguments.

All matches: 63 [82] scenes, 104 sites.

| | (ii) tracker moves | (ii) tracker still |
|---|---|---|
| (i) channel changed | 1 [1] | 46 [65] |
| (i) channel kept | 0 [0] | 19 [20] |

By form: direct 27 [40] scenes, 44 sites; derived 41 [47] scenes, 60 sites

Direct form only:

| | (ii) tracker moves | (ii) tracker still |
|---|---|---|
| (i) channel changed | 0 [0] | 23 [36] |
| (i) channel kept | 0 [0] | 5 [5] |

By animation: .animate.set_color 1 [2]; FadeIn 43 [62]; FadeOut 5 [5]; Indicate 18 [18]; Transform 1 [1]; Write 1 [1]

Neither (i) nor (ii) (every site):

- amc10-u4c03-geometric-expected `scenes.py` S06_LatticeSolve, line 728: Indicate on r3v (direct), tracker dval, derived
- amc10-u5c05-digits-bases `scenes.py` S09_BalancedSolve, line 823: Indicate on lo (direct), tracker s, derived
- amc10-u5c05-digits-bases `scenes.py` S09_BalancedSolve, line 823: Indicate on hi (direct), tracker s, derived
- ap1-u5c01-rotational-kinematics `scenes.py` S02_AngleAndSense, line 292: Indicate on num (direct), tracker theta, direct
- ap1-u5c01-rotational-kinematics `scenes.py` S06_AngularAcceleration, line 889: Indicate on wnum (direct), tracker omega, direct
- ap1-u5c01-rotational-kinematics `scenes.py` S11_WorkedExample, line 1556: Indicate on wnum (direct), tracker omega, direct
- ap1-u5c03-rotational-equilibrium-dynamics `scenes.py` S09_BreakTheSecondPromise, line 1572: Indicate on w_num (direct), tracker om, direct
- apchem-u7c06-ksp-common-ion `repair/scenes.py` S04_KspFromSolubility, line 518: .animate.set_color on area_n (group area_ro), tracker x, derived
- apchem-u7c06-ksp-common-ion `scenes.py` S04_KspFromSolubility, line 488: .animate.set_color on area_n (group area_ro), tracker x, derived
- c2-2-proof-rlay-interest-rates-d0-2dffbb86-20261111-193719-0c32 `S12_WhyFedMoves.py` S12_WhyFedMoves, line 223: Indicate on fed_num (group fed_panel), tracker fed, direct
- calcab-u1c01-instant-change `scenes.py` S09_Tangent, line 1194: Indicate on num (direct), tracker h, derived
- calcab-u6c03-ftc-accumulation `scenes.py` S01_Hook, line 61: Indicate on num (direct), tracker xt, derived
- calcab-u6c03-ftc-accumulation `scenes.py` S01_Hook, line 68: Indicate on num (direct), tracker xt, derived
- calcab-u6c03-ftc-accumulation `scenes.py` S01_Hook, line 86: Indicate on num (direct), tracker xt, derived
- calcab-u6c03-ftc-accumulation `scenes.py` S02_Define, line 215: Indicate on num (direct), tracker xt, derived
- calcab-u6c03-ftc-accumulation `scenes.py` S05_Strip, line 593: Indicate on qnum (direct), tracker ht, derived
- calcab-u8c02-integrals-in-context `scenes.py` S07_TwoNumbers, line 865: Indicate on readout (group rrow), tracker clock, derived
- calcab-u8c04-cross-sections `scenes.py` S03_BaseAndSegment, line 447: Indicate on rs (direct), tracker xt, derived
- calcab-u8c04-cross-sections `scenes.py` S08_DiscSegment, line 1003: Indicate on rs (direct), tracker xt, derived
- local-apcmp1-u12c03-induction-faraday.attempt1-held `S02_WhatChanges.py` S02_WhatChanges, line 133: Indicate on count (direct), tracker w, derived
- local-apcmp1-u12c03-induction-faraday `S02_CountTheLines.py` S02_CountTheLines, line 182: Indicate on num (direct), tracker mag, derived
- regress-c416-581d9246-eval23-4wqm8h `S01_Hook.py` S01_Hook, line 82: Indicate on r_num (direct), tracker xt, derived
- regress-c416-581d9246-eval23-4wqm8h `S03_SpeedAndDirection.py` S03_SpeedAndDirection, line 128: Indicate on num (direct), tracker x, derived

Tracker moves (every site):

- c2-2-proof-owner-quant-firms-d0-2dffbb86-20261109-050448-7cbd `S24_Knight.py` S24_Knight, line 222: FadeOut on num_trades (group first_half), tracker m, derived
