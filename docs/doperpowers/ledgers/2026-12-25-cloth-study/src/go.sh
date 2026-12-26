#!/bin/bash
# go.sh SECONDS args: sends the study to the build machine and runs it on the processor
M=${M:-palladion-eng3}; cd "$(dirname "$0")"; rsync -a --exclude vk.so --exclude __pycache__ . $M:p3/src2/ && ssh $M "bash ~/p3/src2/lvp.sh $*"
