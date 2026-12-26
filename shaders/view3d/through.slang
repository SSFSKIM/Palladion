// The see-through fragments of a view that wear a package's material, and their looks (engine.materials.through): each pixel's
// in a list of its own, which worn_through.slang links together, and find_materials.slang and the kernels round the authors' code
// go through one after another. What shades such a fragment finds it by its pixel and its triangle (see_through.slang).
#pragma once
struct ThroughEntry {
    uint pixel;     // x | y << 16
    uint triangle;  // its number (shade.slang)
    uint samples;
    uint next;      // the pixel's next, one more than its place; 0: none
};
// One more than the place of a pixel's fragment of this triangle; 0: there was no room for it, and the frame is drawn again.
uint throughAt(uint* heads, ThroughEntry* entries, uint width, uint2 p, uint triangle) {
    uint at = heads[p.y * width + p.x];
    while (at != 0u) {
        const ThroughEntry e = entries[at - 1u];
        if (e.triangle == triangle) break;
        at = e.next;
    }
    return at;
}
