**The Life of a Star** (71.6 s, 60 fps, 16:9, 4 shots, `--rehearse`, strict lint clean):

- **nursery (0.0–17.4 s):** Camera glides through parallax dust clouds as swirling gas ribbons collapse into a heating core (10,000,000 K, H→He), igniting with shockwaves and a flare.
- **balance (17.4–33.7 s):** Cutaway star breathes between inward blue gravity arrows and outward gold fusion arrows beside a hydrogen-to-helium fuel bar.
- **giant (33.7–51.5 s):** Hand-lit planets (`set_light`) orbit a sun that swells into a red giant (engulfing the inner planet) as the camera pulls back, then sheds turquoise-violet nebula shells revealing a white dwarf.
- **supernova (51.5–71.6 s):** Blue supergiant reveals carbon, oxygen, silicon, and iron shells, collapses in 0.65 s, and detonates into shockwaves, filamentary nebula clouds, parallax embers, and a neutron star.

**Workarounds & guide gaps:**
- `blend="screen"` failed on `at_distance` layers (`LAYER_UNSUPPORTED: ... blend="plus" or blend="multiply"`), unmentioned in the guide's depth section; used `blend="plus"`.
- `set_light` and `set_edge` refused live-positioned shapes (`NotImplementedError: ... whose place follows a value`); applied both before `.move_to`.
- `Noto Sans` warned `FontWeightWarning: SEMIBOLD is drawn as BOLD`; switched to `P.BOLD`.
