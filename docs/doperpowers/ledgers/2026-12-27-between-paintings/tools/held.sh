export TORCH_HOME=$HOME/.local/share/c2-between/torch HF_HOME=$HOME/.local/share/c2-between/hf PYTORCH_CUDA_ALLOC_CONF=expandable_segments:True
../v/bin/python raw.py wipe_gap16/s_w4__i_w4_w5 girl_gap16/j_2b_k__g_kneel
for c in 4 6; do
../v/bin/python held.py s_w4__i_w4_w5 cell=$c zoom=2.5 crop=440,120,400,400 at=.05,.2,.35,.5,.65,.8,.95 frames=1
../v/bin/python held.py j_2b_k__g_kneel cell=$c zoom=2.5 crop=250,380,400,400 at=.05,.2,.35,.5,.65,.8,.95 frames=1
done
