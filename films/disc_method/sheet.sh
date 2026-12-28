#!/bin/bash
# sheet.sh <scene> <from> <step> [columns]: twelve pictures out of the scene's video, in out/work
ffmpeg -v error -y -ss $2 -i out/film.$1.mp4 -vf "fps=1/$3,scale=640:-1,tile=3x4" -frames:v 1 -update 1 out/work/S_$1_$2.png
