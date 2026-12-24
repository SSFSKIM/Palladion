"""pic.py SCRIPT STEPS FRAME...: frames through the CPU references, as PNGs in ~/c4w/pics"""
import sys, os, importlib, zlib, struct, subprocess
from build import build
name, steps, frames = sys.argv[1], sys.argv[2], sys.argv[3:]
sys.argv=[name+".py"]
d=os.path.expanduser("~/c4w/pics"); os.makedirs(d+"/"+name, exist_ok=True)
if ":" in name: m,f=name.split(":"); s=getattr(importlib.import_module(m),f)()
if ":" in name: build(s, [], keep=d+"/"+name); pk="s.pldn"
else:
    pk=name+".pldn"; r=subprocess.run([sys.executable,"-W","ignore",os.path.abspath(name+".py"),"--out",d+"/"+name],capture_output=True,text=True)
    if not os.path.exists(f"{d}/{name}/{pk}"): sys.exit(r.stdout[-1500:]+r.stderr[-1500:])
W,H=800,450
o=f"{d}/{name}/f"
r=subprocess.run([os.path.expanduser("~/c1/c4-camera-words/build/release/bin/pld-world-frames"),f"{d}/{name}/{pk}",str(W),str(H),steps,"180","16",o,*frames],capture_output=True,text=True)
print(r.stdout,r.stderr)
import numpy as np
ims=[np.frombuffer(open(f"{o}_{f}.rgb","rb").read(),np.uint8).reshape(H,W,3) for f in frames]
for f in frames: os.remove(f"{o}_{f}.rgb")
while len(ims)%2: ims.append(ims[-1]*0)
im=np.vstack([np.hstack(ims[i:i+2]) for i in range(0,len(ims),2)]) if len(ims)>1 else ims[0]
h,w=im.shape[:2]
c=lambda t,b: struct.pack(">I",len(b))+t+b+struct.pack(">I",zlib.crc32(t+b))
open(f"{d}/{name}.png","wb").write(b"\x89PNG\r\n\x1a\n"+c(b"IHDR",struct.pack(">IIBBBBB",w,h,8,2,0,0,0))+c(b"IDAT",zlib.compress(b"".join(b"\0"+r.tobytes() for r in im)))+c(b"IEND",b""))
print("ok")
