# Copies inside copies (C5)

A subtree can be a repeatable thing even when some of its parts are repeats:
leaves on twigs on a tree, rivets on a ship, windows of a house. The author
writes `P.Copies(tree, places)`. The frame still sees one table for the trees.
Neither geometry nor the work of building it grows with the number of trees.

After roundness and placement, the SDK works from the leaves up. For each
mesh it joins the inner rows in arrays, putting a row's transform R in the
mesh's space by A⁻¹ R A, where A takes the mesh into its Copies. Nothing
that reads the original nodes' transforms loses them. Normals travel by
the inverse transpose; a reflection reverses winding and tangent handedness.
UVs and values repeat; a row's linear colour multiplies vertex colours.
A place on or in another surface is taken within the enclosing prototype.
The package holds ordinary meshes, including for shadows and rays. The
compile refuses over 256 MiB of new meshes rather than exhausting memory.

When an inner row moves, has a finish of its own or wears a shader, the SDK
writes just those inner groups out, as by hand. Each reads its stated row;
the outer row stays live. This keeps a material's own space on each piece
and composes skew exactly, which a product table's turn and size cannot.
It costs nodes and draws: at most 4096 nodes per set, then a build diagnostic.
Larger moving sets need nested instance transforms in the engine. Marks
and lights among the inner parts need their own instance bindings too.

Later, behind the same words: inner copies of a `P.Sphere` as a list of
centres and radii in the prototype, met by a ray's formula under the outer
table. Exact outlines at any distance, and a molecule doesn't weigh what its
finest ball needs. The science study measured 7,700 molecules of 4,516 atoms:
1.5 ms at 1080p and 5.9 ms at 4K on an L4, as a kernel by itself.
