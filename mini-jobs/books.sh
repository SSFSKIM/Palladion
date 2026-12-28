cd ~/c1/n2-queue-arms || exit 1
if [ "$1" = build ]; then exec tools/env bash -c "cmake --preset release > /tmp/n2-arms-cm.txt 2>&1 && cmake --build --preset release -j 8 --target palladiond palladion pld-ir > /tmp/n2-arms-cb.txt 2>&1; echo build \$?; grep -E \"error:|FAILED\" /tmp/n2-arms-cb.txt | head"; fi
export PALLADION_GATE_HOST=mac PALLADION_GATE_BLOBS=$HOME/.local/share/palladion-gate/blobs PALLADION_DAEMON_IDLE_EXIT=60
exec tools/env bash books-arms.sh $1
