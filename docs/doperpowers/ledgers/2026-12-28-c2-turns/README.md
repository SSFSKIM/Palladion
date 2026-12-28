# How people turn on the spot, measured (2026-12-28)

For `specs/2026-12-28-c2-turns-design.md`. The recordings are the CMU Graphics Lab's (mocap.cs.cmu.edu, free for all uses) as .bvh, some 1.8 GB, not kept. `files.txt` names those that were used:

```bash
mkdir cmu; tr ' ' '\n' < files.txt | grep . | xargs -P 16 -I{} bash -c 'n={}; curl -sf -o cmu/$n.bvh https://raw.githubusercontent.com/una-dinosauria/cmu-mocap/master/data/$(printf %03d $((10#${n%_*})))/$n.bvh'
python3 measure.py cmu turns.json    # numpy; half a minute on four cores
python3 whole.py turns.json
```

`whole.txt` is what that gives. A turn is a stretch in which the hips go round by 12 degrees or more while the figure stays within .55 of a leg of where it was; a whole one is made by head, chest and both feet alike (.8 to 1.3 of the hips' way). "Half" is when a part has gone half its way. So looks in which the head goes alone are not among the glances.
