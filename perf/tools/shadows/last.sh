# last.sh: the final form's times on a quiet GPU, then its pictures, each program a turn of its own
bash $S/turn.sh bash -c "for s in s1_classroom s3_diorama s4_gearbox s2_math s5_blinds; do venv/bin/python $S/pair.py \$s 1 ms; done; for s in s1_classroom s4_gearbox; do venv/bin/python $S/steps.py \$s Z2,Z4; done; for s in s1_classroom s3_diorama s4_gearbox; do TAG=mac venv/bin/python $S/timing.py \$s L16,L64s; done"
for s in "s1_classroom 0" "s3_diorama 1" "s4_gearbox 1" "s2_math 1" "s5_blinds 1"; do ./m.sh venv/bin/python $S/beside.py $s; done
for s in s1_classroom s4_gearbox s3_diorama s2_math s5_blinds; do ./m.sh venv/bin/python $S/split.py $s 1,3 Z4,Z2; ./m.sh venv/bin/python $S/pair.py $s 1; done
for s in s6_wires s5_blinds s3_diorama; do ./m.sh venv/bin/python $S/tiles.py $s 60; done
bash $S/all.sh
