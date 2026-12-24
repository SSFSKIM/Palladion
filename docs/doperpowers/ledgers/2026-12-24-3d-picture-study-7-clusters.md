# Drawing triangles in clusters

Study 7 of the [3D picture's design](../specs/2026-12-24-c12-3d-picture-design.md). The question: today the raster that finds each sample's nearest triangle shades three vertices for every triangle of the scene, the unseen ones too. How much faster is it if triangles go in clusters of up to 128, which are left out whole where they lie outside the view or are hidden, and if a corner that triangles share is shaded once?

## The verdict

**Not now.** Clusters take 0.08 to 0.10 ms off a 1080p raster of 0.28 to 0.41 ms, in the two large films, and nothing off the small one. With everything unseen left out it would be 0.14 to 0.19 ms, but a frame would have to know beforehand what is hidden. The bar was half of `container_port`'s raster, and only that bound comes near it.

**An index stream gains nothing**, though it shades a corner about once instead of three times: the raster's time isn't in shading vertices. (The program's vertex shader is lighter than the engine's: one matrix, and no look-up of the chunk, run and place. A lighter shader in the engine is the cheaper way to what that may hide.)

Take it up again when a scene of several million triangles spends more than half a millisecond in one raster, or when the structure for rays wants clusters.

## Times

Milliseconds of GPU time for one raster of triangle numbers and depth; L4, 1920 × 1080, 4 samples, the least of the rounds (medians are 1 to 20% higher, most for the commands culled by compute). The clock was asked for at 2,040 MHz and read 1,935 in 3 of 22 samples. The films' real triangles of one frame, in the scene's space, written out by the engine.

| | `classroom`, frame 300 | `reading_room`, 200 | `container_port`, 900 |
|---|---:|---:|---:|
| Triangles | 103,834 | 741,550 | 1,250,958 |
| Draws | 46 | 182 | 821 |
| Clusters; triangles in each | 1,190; 87 | 10,763; 69 | 15,327; 82 |
| Clusters in the view; seen in the picture | 497; 349 | 2,626; 794 | 4,930; 1,986 |
| **Today: vertices pulled, three a triangle** | **0.164** | **0.278** | **0.407** |
| the same, with the hardware leaving out a draw's back faces | 0.156 | 0.235 | 0.416 |
| Indexed, in today's order | 0.156 | 0.268 | 0.443 |
| Indexed, in the clusters' order | 0.165 | 0.306 | 0.460 |
| A command a cluster, culled by compute, 32-bit indices | 0.184 | 0.201 | 0.331 |
| ... 8-bit indices | 0.186 | 0.191 | 0.314 |
| ... and the draws' order kept | 0.174 | 0.224 | 0.355 |
| Mesh shader, clusters culled by compute | 0.178 | 0.171 | 0.289 |
| **Mesh shader that culls for itself, order kept** | **0.165** | **0.200** | **0.311** |
| The last, with only the clusters that the picture shows | 0.163 | 0.140 | 0.221 |

Culling by compute is in these figures: 0.004 to 0.008 ms.

## What to know before building it

- **The order of draws must be kept.** Where two surfaces have the same depth the later draw wins. Commands compacted by an atomic counter come in any order, so a frame's bytes could change from run to run: 21 to 24 of 8.3 million samples showed another triangle than today in `container_port`. Each form that keeps the clusters in order shows 20 there: the clusters reorder the triangles within a draw, which would change once and not from run to run.
- **Faces.** Draws that leave out other faces than their neighbours split the raster into runs, since the state is the pipeline's.
- **Each cluster should keep its own copies of its corners**, one after another. That is what a structure for rays made of clusters asks for (`VK_NV_cluster_acceleration_structure`), it saves the table of corners, and shading then reads one word for a triangle.
- In the engine a cluster can be a chunk of the draw set (128 triangles, `TriangleIds::bits` of 7), so the kernels that shade from triangle numbers stay as they are. The GPU layer has neither mesh shaders nor indexed indirect draws yet.

## The program

`perf/tools/clusters` on the branch `scratch/n4-clusters`, with the switch in the engine that writes a frame's triangles (`PLD_DUMP3D`). It makes the clusters (greedy, at most 64 corners), draws every form, compares each picture with today's sample by sample, and times them in turns. The clusterizer is a plain one: a second for 1.25 million triangles on one core.
