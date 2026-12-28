# tools/come.sh: draws plates/hands_come.mov on the build machine and shows its join in out/work/p/ja.png
cd ~/.local/share/palladion-c10/disc_method
R=c10-films-work/on51/disc_method/sound; S="ssh -o BatchMode=yes -o ConnectTimeout=400"
rsync -a -e "$S" tools palladion-eng6:$R/; $S palladion-eng6 "cd ~/$R && export PATH=\$PWD/bin:\$PATH PYTHONPATH=\$PWD/cv && nice py tools/come.py" 2>&1 | tail -5
rsync -a -e "$S" palladion-eng6:$R/plates/hands_come.mov plates/; rsync -a -e "$S" "palladion-eng6:$R/plates/mask_*.jpg" out/work/p/
nice ffmpeg -v error -y -i plates/hands_come.mov -vf "select='gte(n,355)*lte(n,385)*not(mod(n-355,6))',crop=1500:560:200:290,scale=1000:-1,tile=2x3" -fps_mode passthrough -frames:v 1 out/work/p/ja.png
