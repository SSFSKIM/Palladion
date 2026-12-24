"""compare.py OUT.mp4 LEFT RIGHT "left label" "right label"   two versions in step, 1920x1080, H.264
   compare.py OUT.mp4 --hdr DIR                               one version in HDR10, HEVC, 10 bits
   compare.py OUT.mp4 --one DIR                               one version for an ordinary screen"""
import subprocess, sys
from pathlib import Path
import numpy as np
from PIL import Image, ImageDraw, ImageFont
import imageio_ffmpeg
FF = imageio_ffmpeg.get_ffmpeg_exe(); W, H = 1920, 1080
out = sys.argv[1]
if sys.argv[2] == "--hdr":
    p = subprocess.Popen([FF, "-y", "-v", "error", "-f", "rawvideo", "-pix_fmt", "rgb48le", "-s", f"{W}x{H}", "-r", "24", "-i", "-", "-vf", "scale=out_color_matrix=bt2020:out_range=tv,format=yuv420p10le",
        "-c:v", "libx265", "-tag:v", "hvc1", "-preset", "medium", "-crf", "14", "-color_primaries", "bt2020", "-color_trc", "smpte2084", "-colorspace", "bt2020nc", "-x265-params",
        "log-level=error:hdr10=1:repeat-headers=1:colorprim=bt2020:transfer=smpte2084:colormatrix=bt2020nc:master-display=G(13250,34500)B(7500,3000)R(34000,16000)WP(15635,16450)L(10000000,1):max-cll=0,0", out], stdin=subprocess.PIPE)
    for f in sorted(Path(sys.argv[3]).glob("*.rgb48")): p.stdin.write(f.read_bytes())
else:
    p = subprocess.Popen([FF, "-y", "-v", "error", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", f"{W}x{H}", "-r", "24", "-i", "-", "-vf", "scale=out_color_matrix=bt709:out_range=tv,format=yuv420p,setparams=color_primaries=bt709:color_trc=iec61966-2-1:colorspace=bt709",
        "-c:v", "libx264", "-preset", "slow", "-crf", "15", "-color_primaries", "bt709", "-color_trc", "iec61966-2-1", "-colorspace", "bt709", "-movflags", "+faststart", out], stdin=subprocess.PIPE)
    if sys.argv[2] == "--one":
        for f in sorted(Path(sys.argv[3]).glob("[0-9]*.png")): p.stdin.write(np.asarray(Image.open(f).convert("RGB")).tobytes())
    else:
        a, b, la, lb = sys.argv[2:6]; font = ImageFont.load_default(size=30)
        for f in sorted(Path(a).glob("[0-9]*.png")):
            s = Image.new("RGB", (W, H), (18, 18, 20)); d = ImageDraw.Draw(s)
            for k, (folder, label) in enumerate(((a, la), (b, lb))):
                s.paste(Image.open(Path(folder)/f.name).convert("RGB").resize((W//2 - 6, (W//2 - 6)*9//16), Image.LANCZOS), (k*(W//2 + 6), 268)); d.text((k*(W//2 + 6) + 16, 218), label, font=font, fill=(235, 235, 235))
            p.stdin.write(np.asarray(s).tobytes())
p.stdin.close(); sys.exit(p.wait())
