cd /scratch/c2-between; P=v/bin/python; mkdir -p films; $P tools/stepped.py; $P tools/added.py
$P tools/side.py films/smith-pictures-added.mp4 60,30,880,690 1 940 3 "The film as it is: each painting held=out/wipe_asis" "The same with two or three pictures more in each large step, held, 12 a second=out/wipe_added"
$P tools/side.py films/girl-pictures-added.mp4 560,130,1500,864 1 940 5 "The film as it is: each painting held=out/girl_asis" "The same with pictures more where she goes down and reaches in, held, 12 a second=out/girl_added"
$P - <<E
from PIL import Image, ImageDraw
for shot, box, fr in (("wipe", (60, 30, 880, 690), (15, 20, 25, 30, 67, 83, 88, 93, 136, 155, 160, 165, 170, 175, 191, 196, 201, 208, 214, 221, 226, 231)), ("girl", (560, 130, 1500, 864), (44, 50, 55, 60, 65, 74, 79, 84, 90, 95))):
    w = 480; h = round(w * (box[3] - box[1]) / (box[2] - box[0])); n = 5; o = Image.new("RGB", (n * w, -(-len(fr) // n) * h)); q = ImageDraw.Draw(o)
    for i, f in enumerate(fr): o.paste(Image.open(f"out/{shot}_added/{f:04d}.png").convert("RGB").crop(box).resize((w, h), Image.LANCZOS), (i % n * w, i // n * h)); q.text((i % n * w + 6, i // n * h + 6), str(f), fill=(255, 255, 0))
    o.save(f"look_added_{shot}.jpg", quality=88)
E
ls -la films
