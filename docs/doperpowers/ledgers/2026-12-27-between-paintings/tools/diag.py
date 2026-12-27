"""What the match says of a pair: agreed places, the length of the motion, cycle error."""
import sys; pairs = [a.split(":") for a in sys.argv[2:]]; outf = sys.argv[1]; sys.argv = ["carry.py", "wipe"]
from carry import *
rows = []
box = (150, 60, 1000, 700)
for a, c in pairs:
    row = []
    for p, q in ((a, c), (c, a)):
        (f, sure), (r, _) = match(p, q); M = f - G; cy = (at(r - G, f) + M).norm(dim=0); d = side(p, q)
        im = image(p)[0]; g = d["good"].float(); hue = torch.stack([(d["M"][0] / 200 + .5), (d["M"][1] / 200 + .5), torch.full_like(g, .5)]).clamp(0, 1)
        row += [im * (.25 + .75 * g), hue, (cy / 40).clamp(0, 1)[None].repeat(3, 1, 1), (sure * 10).clamp(0, 1)[None].repeat(3, 1, 1)]
    rows.append(torch.cat([F.interpolate(x[None, :, box[1]:box[3], box[0]:box[2]], (240, 319), mode="area")[0] for x in row], 2))
Image.fromarray((torch.cat(rows, 1).permute(1, 2, 0) * 255).byte().cpu().numpy()).save(outf, quality=88)
