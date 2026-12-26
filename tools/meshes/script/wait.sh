# waits on one connection until the turn is over, then fetches the pictures
cd "$(dirname "$0")"; ssh -n l40s 'cd ~/mc/script; until [ -e done.txt ] || ! pgrep -u $(id -u) -f "name meshes: script" >/dev/null; do sleep 5; done; grep -v "^queue: waiting" log.txt | cut -c1-600 | tail -90' 2>/dev/null
mkdir -p ~/.local/share/meshes-script; scp -qr l40s:mc/script/out ~/.local/share/meshes-script/ 2>/dev/null; date
