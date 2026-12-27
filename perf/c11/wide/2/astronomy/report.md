**The shot.** Europe at night from orbit. The sun flares at the edge of the world and throws out plasma. The aurora comes down over the continent; beneath it the towns fail district by district, Rome last, at 7.4 s. Needs `storm.slang` and `europe.py` beside `scene.py`. Judged from stills and strips; I haven't seen it play.

**Wanted, and what stopped me**
- Real night lights and relief: the guide has no such data.
- Clouds with height, throwing shadows: `P.Cloud` throws none; mine are painted on the ground.
- Aurora lighting the ground: a `ShaderVolume` "throws no light on other things yet"; I faked it in the ground's shader.
- `roll` beside `up`: "each says how the picture is turned. State one"; I leaned `up`.

**Computed or faked.** Coasts, town places and populations come from the library's atlas (`palladion.maps.atlas`, which the guide doesn't describe). Villages, roads, mountains and blackout times are invented. Aurora, air, sun, lens rays, stars and clouds are my shaders. Aurora is 1.45 times too high; days pass in seconds.

**A fault to know.** With motion blur, a `ShaderVolume` smears when the moving camera is near its box: about 17 pixels at 1080p, none in sharp previews, so only the finished film would show it. `size=120` avoids it; 400 dimmed it over the ground. `BLUR_IN_STEPS` still warns.

**Still poor.** Some curtains end in a hard upright edge (2.2 s, 5.6 s). Clouds look flat, and streaky near the horizon. The plasma is more emblem than physics.
