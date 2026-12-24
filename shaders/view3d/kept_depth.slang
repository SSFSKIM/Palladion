// A depth as the textures of halves keep it. A perspective view's is about one over the distance, which a half tells apart
// as well far away as near by. An orthographic one's is near 1 for most of its range, where halves are coarse, and is kept
// as one over the distance too: `range` is (far - near) / near, and 0 for a perspective view.
#pragma once
float keptDepth(float z, float range) { return range > 0.0 ? 1.0 / (1.0 + (1.0 - z) * range) : z; }
float depthOf(float kept, float range) { return range > 0.0 ? 1.0 - (1.0 / kept - 1.0) / range : kept; }
