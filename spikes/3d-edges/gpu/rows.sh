#!/bin/bash
# rows.sh OUT: the study's last timed rows, one after another (row.sh), under the lock of the machine it runs on
cd ~/3d-edges; O=$1
row() { for t in 1 2 3; do bash row.sh ~/3d-edges $1 $2 - $3 ${REPEATS:-200} > $O.now 2>> $O.err && { cat $O.now >> $O; break; }; done; }
for k in 1 2; do row 1920 1080 classroom.90; row 1920 1080 kirchhoff.1200; row 3840 2160 kirchhoff.1200; row 1920 1080 kirchhoff.2515; done
for f in hub_gear.894 container_port.1200 forces.180 kirchhoff.1800; do row 1920 1080 $f; done
