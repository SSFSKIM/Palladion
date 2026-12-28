// Count links, not covered or unique layers. 0 is the shallow path,
// with the queue after the others', classes 1..4 own the first four, and 5 exceeds the walk guard.
static const uint kListQueue = 4;
uint tailClass(uint links) {
    if (links <= 8) return 0;
    if (links <= 32) return 1;
    if (links <= 128) return 2;
    if (links <= 512) return 3;
    if (links <= 4096) return 4;
    return 5;
}

// The guarded allocator deals in words, two per ticket. The CPU has
// reserved pages of at most quantum tickets and will record them all.
// Unused pages get zero groups. Even a condemned pool must dispatch only
// the complete tickets it granted, never the in-flight overshoot.
uint tailPages(uint capacity, uint quantum) {
    uint count = capacity / 2;
    if (count == 0 || quantum == 0) return 0;
    return 1 + (count - 1) / quantum;
}

uint tailGroups(uint used, uint capacity, uint quantum, uint page) {
    if (page >= tailPages(capacity, quantum)) return 0;
    uint granted = (used < capacity ? used : capacity) / 2;
    uint start = page * quantum;
    if (start >= granted) return 0;
    return granted - start < quantum ? granted - start : quantum;
}

// Partial node lists cannot be sorted as full ones. Shallow has already
// written a defined value at every pixel (placeholders for deferred ones).
uint requestedGroups(uint used, uint capacity, uint quantum, uint page, uint missingLo, uint missingHi) {
    if ((missingLo | missingHi) != 0u) return 0;
    return tailGroups(used, capacity, quantum, page);
}
