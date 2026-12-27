# on this Mac: sends the files and takes a place in the line; the job reads the files when its turn comes
cd "$(dirname "$0")"; scp -q kit.py look.slang made_diver.py made_cacao.py both.sh l40s:mc/script/ 2>/dev/null
ssh -o ServerAliveInterval=15 -o ServerAliveCountMax=4 -n l40s "cd ~/mc/script; rm -f done.txt; nohup setsid ~/bin/l4-run --name 'meshes: script' --limit ${L:-5} --cores 1 --gb 3 --gpu -- bash both.sh $* > log.txt 2>&1 < /dev/null & sleep 1" 2>/dev/null
