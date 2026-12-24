"""The light of a scene of many lamps before any view transform, by the renderer of the lamps' study (perf/tools/shadows on
c5/lamps-study), whose shading is the engine's: python lamps_light.py STUDY SCENE OUT TIMES [RAYS]

STUDY is a copy of that directory. Its one line that shows the light (`agx(L * P.bg.w)` in many.slang) is taken out of the
copy, so a pixel holds the mean of its four samples' pre-exposed radiance, as the engine's frame has it before its view.
Writes OUT/SCENE-NNNN.npy, half floats, height x width x 3. TIMES: a,b,c or first:count:frames a second."""
import os, sys, time
from pathlib import Path

study, scene, out, times = Path(sys.argv[1]).resolve(), sys.argv[2], Path(sys.argv[3]), sys.argv[4]
rays = int(sys.argv[5]) if len(sys.argv) > 5 else 1024
source = study / 'many.slang'
text = source.read_text()
if 'agx(L * P.bg.w)' in text:
    source.write_text(text.replace('agx(L * P.bg.w)', 'min(L * P.bg.w, 60000.)'))
sys.path.insert(0, str(study))
sys.argv = [sys.argv[0]]
from many import FM, Many, np  # noqa: E402

if ':' in times:
    first, count, rate = times.split(':')
    at = [float(first) + k / float(rate) for k in range(int(count))]
else:
    at = [float(t) for t in times.split(',')]
out.mkdir(parents=True, exist_ok=True)
s = Many(scene)
picture = s.tex(FM.rgba32_float)
start = time.time()
for k, t in enumerate(at):
    s.open(t)
    s.ambient(128)
    s.clear(picture)
    s.draw(dict(exact=0), picture, rays)
    a = picture.to_numpy()
    np.save(out / f'{scene}-{k:04d}.npy', (a[..., :3] / a[..., 3:]).astype(np.float16))
    if k % 20 == 0:
        print(k, f'{time.time() - start:.0f} s', flush=True)
