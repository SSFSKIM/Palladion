"""crops.py OUT PREFIX x,y,w,h NAMES [scale] [columns]: the same crop of several pictures, labelled."""
import sys
from PIL import Image, ImageDraw
out, pre, box, names = sys.argv[1:5]; z = int(sys.argv[5]) if len(sys.argv) > 5 else 3; x, y, w, h = map(int, box.split(',')); names = names.split(','); c = int(sys.argv[6]) if len(sys.argv) > 6 else len(names); r = -(-len(names) // c)
S = Image.new('RGB', (c * (w * z + 6), r * (h * z + 24)), (18, 19, 24)); D = ImageDraw.Draw(S)
for i, n in enumerate(names):
    a = Image.open(f'{pre}{n}.png').crop((x, y, x + w, y + h)).resize((w * z, h * z), Image.NEAREST); u, v = i % c * (w * z + 6), i // c * (h * z + 24); S.paste(a, (u, v + 20)); D.text((u + 4, v + 4), n, (235, 235, 235))
S.save(out, quality=93)
