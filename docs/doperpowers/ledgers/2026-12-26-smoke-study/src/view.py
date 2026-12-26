import os, subprocess
import numpy as np
def film(path, frames, fps):
    h, w = frames[0].shape[:2]; p = subprocess.Popen([os.environ['FFMPEG'], '-y', '-loglevel', 'error', '-f', 'rawvideo', '-pix_fmt', 'rgb24', '-s', f'{w}x{h}', '-r', str(fps), '-i', '-', *(('-c:v', 'h264_nvenc', '-cq', '18', '-preset', 'p5') if 'NVIDIA' in os.environ.get('P3_CARD', 'NVIDIA') else ('-c:v', 'mpeg4', '-q:v', '3')), '-pix_fmt', 'yuv420p', path], stdin=subprocess.PIPE); [p.stdin.write(f.tobytes()) for f in frames]; p.stdin.close(); p.wait()
def sheet(path, frames, cols=4):
    from PIL import Image
    h, w = frames[0].shape[:2]; r = (len(frames) + cols - 1) // cols; a = np.zeros((h * r, w * cols, 3), np.uint8)
    for i, f in enumerate(frames): a[i // cols * h:i // cols * h + h, i % cols * w:i % cols * w + w] = f
    Image.fromarray(a).save(path, quality=88)
