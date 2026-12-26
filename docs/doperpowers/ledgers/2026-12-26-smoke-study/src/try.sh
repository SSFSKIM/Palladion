#!/bin/bash
# try.sh SECONDS args: the study on a build machine's processor, and the sheet it made
cd "$(dirname "$0")"; rsync -a --exclude vk.so --exclude __pycache__ . palladion-eng3:p3/smoke/; ssh palladion-eng3 "cd ~/p3/smoke; . ~/p3/env.sh; timeout $1 python ${*:2} 2>&1 | grep -v 'warning\|^ *|\|^ *-->\|^---\|^[0-9 ]*|' | tail -30"
