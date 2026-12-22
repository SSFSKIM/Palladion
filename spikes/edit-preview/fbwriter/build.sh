#!/usr/bin/env bash
# Builds the two prototype extensions beside their sources, for the python3 on the path.
cd "$(dirname "$0")"; inc=$(python3 -c 'import sysconfig;print(sysconfig.get_paths()["include"])'); ext=$(python3 -c 'import sysconfig;print(sysconfig.get_config_var("EXT_SUFFIX"))')
flags=(-O2 -shared -fPIC -w -I"$inc"); [ "$(uname)" = Darwin ] && flags+=(-undefined dynamic_lookup)
python3 gen.py || exit 1
for m in _fbw _exprc; do cc "${flags[@]}" $m.c -o "$m$ext" || exit 1; done
