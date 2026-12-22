import subprocess, synth
p = subprocess.Popen(["/opt/homebrew/bin/ffmpeg","-v","error","-y","-f","rawvideo","-pix_fmt","rgb24","-s","1920x1080","-r","60","-i","-","-vf","scale=out_color_matrix=bt709:out_range=tv,format=yuv420p","-c:v","ffv1","-threads","4","../src/unique.mkv"],stdin=subprocess.PIPE)
for i in list(range(0,193))+list(range(500,561)): p.stdin.write(synth.frame(i).tobytes())
p.stdin.close(); print(p.wait())
