# crop.sh FRAME NAMES X,Y,W,H,ZOOM OUT: enlarged side by side (truth last), small enough for a slow line
cd ~/c1/scratch-3d-rays-git/spikes/3d-rays; P="env -u PYTHONPATH $HOME/3d-rays/venv/bin/python"
$P worst.py $1 1920 1080 $2 ${5:-0} --png $3 >&2; $P - <<X
from PIL import Image
im=Image.open('$HOME/3d-rays/out/side.png'); im.quantize(96).save('/tmp/side-$4.png', optimize=True)
X
base64 -w0 /tmp/side-$4.png
