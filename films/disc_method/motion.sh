#!/bin/bash
# motion.sh <from> <step> <name>: twenty-four pictures out of the whole film's video, for looking at a motion
ffmpeg -v error -y -ss $1 -i out/film.mp4 -vf "fps=1/$2,scale=480:-1,tile=4x6" -frames:v 1 -update 1 out/work/M_$3.png
