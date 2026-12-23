W=Z4,Z2,K44,again,E16; export FULL=exact,Z4,K44; P="./m.sh env FULL=$FULL venv/bin/python $S/sequence.py"
$P s1_classroom $W 300 --boxes 640,400 1240,480
$P s4_gearbox@slow $W 90 --boxes 1060,560 600,180
$P s4_gearbox@lamp $W 90 --boxes 1060,560 600,180
$P s5_blinds $W 120 --boxes 300,300 1000,500
$P s5_blinds@lamp $W 90 --boxes 300,300 1000,500
$P s1_classroom@slow $W 90 --boxes 640,400 1240,480
$P s3_diorama $W 180 --boxes 1100,150 1200,560
$P s2_math $W 180 --boxes 1000,400 300,500
$P s4_gearbox $W 180 --boxes 1060,560 600,180
B=Z4,Z2,Z2r,again; P="./m.sh env FULL=exact,Z2r venv/bin/python $S/sequence.py"
$P s3_diorama $B 120 blur --boxes 1100,150 1200,560
$P s4_gearbox $B 120 blur --boxes 1060,560 600,180
$P s5_blinds $B 90 blur --boxes 300,300 1000,500
$P s1_classroom $B 120 blur --boxes 640,400 1240,480
