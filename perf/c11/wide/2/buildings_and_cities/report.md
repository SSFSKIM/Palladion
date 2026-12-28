**The shot.** At nightfall a light kindles at Liberty's feet and shows through her seams. From 1.2 s her copper lifts off sheet by sheet, green outside, brown within, and swings open like shrine doors. Inside are the iron tower and a double spiral stair with people climbing. At 5.9 s the torch lights. `scene.py` needs `copper.slang` and `sculpt/` beside it.

**Wanted, not shown**
- Light falling off across the open leaves, from lamps inside her. `P.Lamp` panels left dark 8-pixel squares along the sheets' edges, with no message. Far lamps (`direction=`) on each leaf replace them.
- A camera flying in among the climbers: my choice; the detail doesn't hold up close.
- Lens blur: the guide says solids have none.

**Computed or faked myself**
- The whole statue. The guide has nothing for sculpting, so I wrote distance shapes, a surface mesher and a formula for the drapery.
- Sheet paths, baked at 60 a second. My collision check last ran before the final retiming, when two sheets still brushed.
- Shaders for copper, granite, flame and the hazy city.
- The copper is 75 mm thick, not 2.4 mm. The ironwork is simplified, and dimensions and skyline are from memory.

**Still poor**
- The skyline is plain boxes.
- Her face is stern and the robe columnar.
- Faint shadow speckle on some sheets.
- The last second is nearly still.
- I judged stills and strips, never the playing film.
