#!/bin/bash
# lvp.sh SECONDS script args: the study's Python on a build machine's processor
cd ~/p3/src2; . ~/p3/env.sh; timeout "$1" python "${@:2}" 2>&1 | tail -40
