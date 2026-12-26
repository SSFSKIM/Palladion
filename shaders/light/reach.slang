// Which of a frame's lamps have to do with a thing: which light it, and which have it in their way (package.fbs Light.lights
// and casts). Of a frame in which some lamp leaves something out; view3d/lit.h's put_reach writes the table.
#pragma once
// Words: how many of them come before the things'; 0; then rows of four, the lamps that light and those that are blocked, 64
// bits each, the first of them all lamps; then for each draw and then each card the row that it has, 16 bits.
static const uint kReachRows = 2u;
uint reachRow(uint* table, uint thing) {
    const uint w = table[table[0] + (thing >> 1)];
    return kReachRows + 4u * ((thing & 1u) != 0u ? w >> 16 : w & 0xffffu);
}
uint2 lampsThatLight(uint* table, uint thing) {
    uint* row = table + reachRow(table, thing);
    return uint2(row[0], row[1]);
}
uint2 lampsBlockedBy(uint* table, uint thing) {
    uint* row = table + reachRow(table, thing);
    return uint2(row[2], row[3]);
}
bool hasLamp(uint2 lamps, uint lamp) { return ((lamp < 32u ? lamps.x : lamps.y) >> (lamp & 31u) & 1u) != 0u; }
