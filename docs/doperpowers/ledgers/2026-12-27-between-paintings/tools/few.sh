export TORCH_HOME=$HOME/.local/share/c2-between/torch HF_HOME=$HOME/.local/share/c2-between/hf
cd /scratch/c2-between; ln -sfn wipe_mixed guide/wipefew_mixed; ln -sfn girl3_mixed guide/girlfew_mixed
v/bin/python tools/film.py wipefew_mixed; v/bin/python tools/film.py girlfew_mixed; ls out/*few*paint | wc -l
