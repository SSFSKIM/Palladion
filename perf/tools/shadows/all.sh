# The films and their numbers. S: the directory the harness was copied to; every program takes a turn of its own through m.sh, which runs it under the machine's measuring lock.
W=${W:-Z4,Z2,L16,again,L64s}; p="./m.sh env FULL=exact,Z4,L16 venv/bin/python $S/sequence.py"
B=Z4,Z2,Z2r,again; q="./m.sh env FULL=exact,Z2r venv/bin/python $S/sequence.py"
$p s3_diorama $W 180 --boxes 560,380,3 1500,740,2
$p s6_wires $W 120 --boxes 300,250,3 1300,260,3
$q s3_diorama $B 120 blur --boxes 1100,150 560,380,3
$p s4_gearbox $W 120 --boxes 1060,560 600,180
$q s4_gearbox $B 90 blur --boxes 1060,560 600,180
$p s1_classroom $W 180 --boxes 640,400 1100,780,3
$p s5_blinds $W 120 --boxes 300,300 340,820,3
$p s1_classroom@slow $W 90 --boxes 640,400 1100,780,3
$q s1_classroom $B 60 blur --boxes 640,400 1240,480
$p s4_gearbox@lamp $W 60 --boxes 1060,560 600,180
$p s2_math $W 90 --boxes 1000,400 300,500
