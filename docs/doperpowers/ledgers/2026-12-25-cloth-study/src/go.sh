#!/bin/bash
# go.sh SECONDS args: sends the study to the build machine and runs it on the processor
cd "$(dirname "$0")"; rsync -a --exclude vk.so --exclude __pycache__ . palladion-eng3:p3/src2/ && ssh palladion-eng3 "bash ~/p3/src2/lvp.sh $*"
