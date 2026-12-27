**The shot.** A broken clay tablet in cold light. Days race backwards; crumbs fly home, cracks close, the clay turns wet. A reed presses four wedges: the lost sign, a star (Sumerian "heaven"). A thumbprint lies beside it.

`scene.py` needs `maps.py` and `clay.slang` beside it. Checked in stills and strips, never as video. 1080p frames with shutter blur render; 4K is untested (the render machine refused it).

**Wanted, and what stopped me**
- Real lens blur: the guide says `camera.aperture` is refused for solids.
- Motion blur on the changing clay: "a frame needs 56398 MB of the card". The clay now holds one shape per frame; reed, crumbs and camera blur.
- A finer tablet mesh: at 2300×1760 one frame failed, "an admission of 4573495296 bytes … cannot fit". Now 1700×1300.
- A scribe's hand: the guide offers whole figures, none for a hand this close. I didn't try one.
- A river behind: mine looked poor.

**Faked or computed myself**
- Focus: a screen blur by picture height, wrong for the reed.
- All relief, cracks, wear, healing order and thumbprint (NumPy); the pressed wedges (shader).
- Sun path, crumb flights, palm leaves seen only as shadows.
- Signs are from memory and spell no real text.

**Still poor**
- Reed looks too clean, two-toned.
- Plain ground.
- Shaded wet clay looks slightly metallic.
- Small wedges have jagged edges close up.
- Crumbs sink in instead of fitting together.
- Days flicker quickly (1–3.6 s).
