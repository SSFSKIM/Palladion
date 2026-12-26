#!/bin/bash
# the study's files to a machine: sync.sh HOST
cd "$(dirname "$0")/../.." && rsync -a --relative spikes/fine-things shaders/light/strand.slang "$1:fine-things/code/"
