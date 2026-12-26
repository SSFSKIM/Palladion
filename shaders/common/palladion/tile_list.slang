// A picture's tiles sorted into classes, so that each class is drawn by a kernel that has the code it needs and no more:
// one buffer, read the same way whoever fills it.
//
//   class c   words 4c to 4c + 3: the groups of its indirect dispatch (x, 1, 1), then where its tiles begin
//   tiles     after the classes' words, a word each: y << 16 | x, in tiles
//
// Nobody knows a picture's width here: a caller whose view has a margin counts its tiles with the margin, another without.
// The buffer is zero before the first tile is filed, but for what openTileList writes. The pass that finds out a tile's
// class files it, with one atomic add. Which tiles a class has never depends on timing; their order does. (Counting first and
// placing afterwards would keep the order and pack the classes, for two passes more: 0.006 ms of an L4's, where sorting the
// shutter's tiles takes 0.010 at 1080p in all, and to save half a megabyte.)
//
// A kernel finds its tile from its group's number and its class: the place where the class begins is read here and needs no push
// constant.
#pragma once

static const uint kTileClassWords = 4u;

// By one thread for each class, in the pass that files the first tiles or before it. `room`: the tiles a class can hold.
void openTileList(uint* list, uint c, uint classes, uint room) {
    list[kTileClassWords * c + 1u] = 1u;
    list[kTileClassWords * c + 2u] = 1u;
    list[kTileClassWords * c + 3u] = kTileClassWords * classes + c * room;
}
// `groups`: how many of its kernel's draw one tile; the same for all of a class. By one thread for each tile.
void fileTile(uint* list, uint c, uint classes, uint room, uint2 tile, uint groups = 1u) {
    uint before;
    InterlockedAdd(list[kTileClassWords * c], groups, before);
    list[kTileClassWords * classes + c * room + before / groups] = tile.y << 16u | tile.x;
}
// The tile of a group of class c's dispatch; which part of it, where it has several, is group % groups.
uint2 tileOf(uint* list, uint c, uint group, uint groups = 1u) {
    const uint word = list[list[kTileClassWords * c + 3u] + group / groups];
    return uint2(word & 0xffffu, word >> 16u);
}
