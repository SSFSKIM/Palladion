#!/bin/bash
# eng.sh <command>: runs it in this film's sound folder on the build machine (sounds/, locks and out/ go there first), because this Mac is loaded; what lies in back/ there comes back to out/work/sound
S="ssh -o BatchMode=yes -o ConnectTimeout=400"; R=c10-films-work/on51/disc_method/sound
rsync -a -e "$S" sounds tools film.*.lock film.py out/*.storyboard.md palladion-eng6:$R/ 2>&1 | grep -v "^$"
$S palladion-eng6 "cd ~/$R && mkdir -p back out && mv -f *.storyboard.md out/ 2>/dev/null; export PATH=\$HOME/$R/bin:\$PATH; mkdir -p bin; ln -sf \$(ls \$HOME/c10-films-work/venv/lib/python3*/site-packages/imageio_ffmpeg/binaries/ffmpeg-*) bin/ffmpeg; rm -f bin/py; printf '#!/bin/bash\nexec \$HOME/c10-films-work/venv/bin/python \"\$@\"\n' > bin/py; chmod +x bin/py; $1"
mkdir -p out/work/sound; rsync -a -e "$S" palladion-eng6:$R/back/ out/work/sound/
