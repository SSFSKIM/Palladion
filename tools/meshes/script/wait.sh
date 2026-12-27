# waits on one connection until the turn is over, then fetches the pictures
cd "$(dirname "$0")"; ssh -o ServerAliveInterval=15 -o ServerAliveCountMax=4 -n l40s 'cd ~/mc/script; until [ -e done.txt ] || ! pgrep -u $(id -u) -f "name meshes: script" >/dev/null; do sleep 5; done; grep -v "^queue: waiting" log.txt | cut -c1-600 | tail -90' 2>/dev/null
for k in diver cacao; do mkdir -p ~/.local/share/meshes-script/out/$k; done; ssh -o ServerAliveInterval=15 -n l40s "cd ~/mc/script/out && tar cf - */*.jpg" 2>/dev/null | tar xf - -C ~/.local/share/meshes-script/out; date
