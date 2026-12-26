# Shot 4, the Earth turns under the sun: authoring record

Begun 13:55Z on the 24th. Files: `shot4_plan.py` (every number and motion, numpy alone, shared with the engine's version), `shot4.py` (Blender), `shot4_air.py` (the air as a formula), `shot4_data.sh`, `shot4_prep.py`, `shot4_relief.py`, `shot4_paths.py` (data), `shot4_previs.py` (the plan drawn by numpy in 0.5 s a frame), `shot4_flow.py` (how fast the picture moves).

## What is data

- **Weather: one real day, 4 January 2018**, not a climatology. The January mean has no storms and no clouds that belong to its winds; that day has the deepest storm of the decade off New England, and its winds, its clouds and the cold of its cloud tops all come from the same hours. Winds: ERA5 at 10 m, 18 UTC, 0.25 degrees (Google's public copy, no account). Cloud: VIIRS on Suomi NPP, true colour, 1 km, daylight passes (NASA GIBS). Height of the cloud tops: VIIRS brightness temperature (channel I5) against ERA5's 2 m temperature, 6.2 K a km. North of about 63 N, where the sun is down, cloud is told from the cold alone.
- Ground: Blue Marble Next Generation, January (NASA), 16,384 wide. The sea is made anew: dark, shelf colours from the depth. Heights and depths: public terrain tiles (ETOPO1, GMTED, SRTM).
- The sea's roughness is the wind over it (Cox and Munk 1954: mean square slope .003 + .00512 U), so the glint is broader where it blows.
- Sun: declination -20.3 (19 January, Jamaica reached 19 January 1762), 15 degrees an hour, mean noon (the equation of time, about 11 min, is left out, as the watch's own table did it). London at 0, Kingston at 76.79 W: 5 h 7 min 10 s.
- The voyage: Portsmouth, the Channel, Madeira, the trade winds, past Dominica, Port Royal: the *Deptford*'s way as told in words; its daily places aren't known to me, so the line between those is mine.
- Stars: the HYG catalogue to magnitude 5.2, turned by the sidereal time.

## What is staged

- The wind is one hour's, held still; specks run in it 34,000 times as fast as the air did. Threads fly just over the cloud, not at 10 m.
- The weather is 2018's, not 1762's. Snow and forest are today's.
- Clouds stand 5 times too high, the air is 1.9 times too high (its colours unchanged), relief 9 times.
- From London to Kingston noon takes 5 h 7 min; here 2.3 s. The voyage of 62 days takes 5 s, and the sun does not go round 62 times meanwhile.
- The hour lines, hands and words.

## Record
- Plan before picture: camera, sun, voyage, reveals as functions of the time in one numpy file, and a 60-line ray tracer for one ball (`shot4_previs.py`) that draws it with cloud, sun and air: a strip of 12 frames in 10 s. All staging was done there, in four rounds. Blender came in only when the shot stood. The best decision of the shot.
- The camera: eye, aim, up and lens by keys gave a picture that jumped (6 to 23 pixels a frame and back). Cure: the keys give the way only; the speed is stated as *how fast the picture moves* (`PACE`), and the time along the way is solved from it. An author wants that word.
- Data, 40 min with waiting (13:55 to 14:26Z): the obvious road (a cloud map, a wind climatology) gives a pretty wallpaper without a place to look. Browsing seven January days as small pictures (7 requests, 1 min) and taking the one with a storm gave the shot its subject. Two servers were slow or gone (NOAA's 478 MB relief file: given up after 190 MB; public terrain tiles instead, 1 min).
- Satellite swaths meet in steps, since they were flown 100 minutes apart: as cloud *heights* they became orange cliffs in low sun. An automatic seam finder marked half the picture; six straight lines read off by eye and one slope did it. 3 tries, 25 min, the most stubborn defect.
- Cloud: one sheet of 6 million cells, height from the cold plus the whiteness, 5 times too high. Real relief and real shadows at the day's edge come of themselves. Not a volume: at this distance nobody misses it.
- The air: 60 lines of numpy on the finished picture, exact at the ball's edge, a quarter as fine within. First version 4 times too weak and yellow light on the ground; the ground is lit by the sky as well (one power on the sun's colour). 4 tries.
- Threads: 32,000 paths, integrated once and kept; each frame sets 20 points a thread. First they were all alike: white hair. What made them wind: width and light by speed (power 1.5), a hot head, one in eight thick, warm where fast and blue where slow, over cloud made darker and bluer than it is.
- A silent failure: Blender's Mix node set by position mixed the wrong sockets, and all cloud vanished without a word. 20 min. An error in a frame handler prints a line and goes on, too.
- The end: three rounds. White on black read as another film; what kept it the Earth is 13 % of the photograph and a tenth of the cloud under the lines, half of the air, the true day side that turns with the hand. The hand slows at each hour (`BEAT`), so that the hours count themselves.
- The word "noon" at the hand's end was not planned: without it the gold line is only a line.
- Counts: Blender part 250 lines, plan 130, data 170, air 60. About 2 h 20 of my own time to the approved strip, a third of it waiting for machines.
- A 1080p frame at 64 samples took 3 to 10 s on an L40S shared with others, the air included; 192 samples (the shot's setting) have not been timed.

## What a script had a hard time to give
The pace of the camera (solved by saying how fast the picture moves), the seams in the satellite data, and the choice of the day: that was looking, not computing.

## Drawn at half size: `clips/shot4-target-50.mp4` (17:22Z)

## What each ingredient is worth (one frame of each variant, `tmp4/vars-*.jpg`; `src/s4vars.sh`)
Most seen first, from one frame of each beside the target (30, 34, 110, 128, 205 at 768 px wide); the moving clips are queued on the L40S and not judged.
1. **no-air**: sea black instead of blue, cloud grey, land in map colours, a hard edge with a grey rim, night cloud flat. Stops being a planet and becomes a globe with a picture on it. (`today` loses the same, and with it the most.)
2. **no-wind**: a fine still photograph in which nothing happens; the storm no longer turns, and the shot has no first subject.
3. **no-type**: the last third is a pretty figure that says nothing: no hours, no places.
4. **no-continuity** (a cut from photograph to diagram): each half is as good; what goes is that one sees they are the same Earth, and that noon's line in the one is the hand of the other. Not visible in a still.
5. **no-order** (all lines, wind and drawing at once, evenly): the same things at 110, the noon line no longer first; the eye has no path. A loss of clarity more than of beauty.
6. **no-mblur**: the still is even better, crisper; the loss is all in motion (up to 22 px a frame at the rush).
7. **no-glint**: the pale sun on the sea goes; the sun's place is lost, and with it the reason why noon's line is where it is. Quiet, and I would keep it.
8. **no-lead** (neutral cloud, even threads, no warm and cold in the wind instead of the subject's lead): the storm's arms stand out a little less; one must look twice.
9. **no-cloud-depth**: hardly to be told at half size; near the terminator the cloud loses its relief.
`planned` can't be told from the target in a still.
