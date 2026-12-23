W=${W:-Q4,Q2,K44,C,E16,M4,again}; export FULL=exact,Q4,K44; P="venv/bin/python $S/sequence.py"
$P s1_classroom $W 300 --boxes 640,400 1240,480
$P s1_classroom@slow $W 90 --boxes 640,400 1240,480
$P s5_blinds $W 120 --boxes 300,300 1000,500
$P s5_blinds@lamp $W 90 --boxes 300,300 1000,500
$P s3_diorama $W 180 --boxes 1100,150 1200,560
$P s2_math $W 180 --boxes 1000,400 300,500
$P s4_gearbox $W 180 --boxes 1060,560 600,180
$P s4_gearbox@lamp $W 90 --boxes 1060,560 600,180
