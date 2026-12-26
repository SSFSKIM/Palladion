**Bohr Atom Spectra** (49.0 s, 60 fps, 16:9; `--strict` lint: 0 errors, 0 warnings).

**Parts:**
- **0–11.0 s:** Proton and orbits ($n=1$–$5$) draw on; electron orbits $n=3$ beside the energy ladder ($E_n=-13.6/n^2\text{ eV}$, linear above a scale break at $n=2$).
- **11.0–23.5 s:** Emission spectroscope (`400–700 nm`) enters; electron drops $3\to 2$ ($1.89\text{ eV}$), equation morphs to $\Delta E=|E_f-E_i|=hf=hc/\lambda$, and a crimson wave packet ignites `656 nm`.
- **23.5–36.0 s:** Drops $4\to 2$ ($2.55\text{ eV}$, `486 nm` cyan) and $5\to 2$ ($2.86\text{ eV}$, `434 nm` blue-violet) launch shorter-wavelength photons igniting each line.
- **36.0–49.0 s:** Rainbow absorption strip enters below; an incoming `656 nm` photon excites $2\to 3$ (`+1.89 eV`), carving dark notches aligned under all three emission lines, holding 1.5 s.

**Workarounds:**
- Adjacent em-dash broke `cue()` (`ValueError: narration balmer: 'four thirty-four' occurs 0 time(s) in its text, not 1`); replaced with commas.
- `P.SEMIBOLD` triggered `FontWeightWarning: SEMIBOLD is drawn as BOLD`; used `P.BOLD` with `Noto Sans`.
- `scene.add` on `Flex` items raised `ValueError: Scene.add: Text is a member of Flex`; added the `Flex`.
- `TracedPath` crossing orbit digits raised `TEXT_STRUCK`; fixed with `add_background_rectangle` and a gapped active arc.

**Guide:** Accurate; only em-dash cue tokenization wasn't noted.
