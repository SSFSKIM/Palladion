"""One sheet: each part left out, at a frame and in a place where it counts. crops.py R LAMP OUT.jpg"""
import sys
from PIL import Image, ImageDraw, ImageFont
R, L, out = sys.argv[1:4]; F = ImageFont.load_default(size=30); G = ImageFont.load_default(size=24)
rows = [("One camera", "no-depth", "one flat picture, zoomed", 100, (0, 0, 1920, 1080)), ("Lens", "no-lens", "everything sharp", 14, (0, 0, 1920, 1080)), ("Motion blur", "no-blur", "no shutter", 71, (0, 380, 960, 920)),
        ("Light above white", "no-hdr", "cut off at white", 182, (560, 380, 1520, 920)), ("Finish", "no-finish", "no glow, no grade", 182, (480, 300, 1632, 948)), ("Light and finish at night", "lamp/bare", "cut off at white, no glow", 160, (120, 300, 1080, 840)), ("Drawn figures and the shutter", "figures-blurred", "figures blurred too", 109, (820, 60, 1780, 600))]
W, H = 960, 540; s = Image.new("RGB", (2*W + 60, len(rows)*(H + 62) + 20), (18, 18, 20)); d = ImageDraw.Draw(s)
for i, (name, v, what, n, box) in enumerate(rows):
    y = 20 + i*(H + 62)
    for j, (f, t) in enumerate(((v, what), ("all", "with it" if i < 6 else "figures sharp, scenery blurred"))):
        s.paste(Image.open(f"{L if 'lamp' in v else R + '/' + f}/{(v if j == 0 else 'lamp/finish').split('/')[-1] + '/' if 'lamp' in v else ''}{n:04d}.png").convert("RGB").crop(box).resize((W, H), Image.LANCZOS), (20 + j*(W + 20), y + 42)); d.text((22 + j*(W + 20), y + 4), f"{name}: {t}" if j == 0 else t, font=F, fill=(236, 236, 236))
s.save(out, quality=92); print(s.size)
