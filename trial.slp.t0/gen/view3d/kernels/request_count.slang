// A raw request, including one for which no node remains. Once any
// increment reaches 4097, the value stays >=4097; every later increment
// must clamp it before returning. Even a simultaneous burst can overshoot
// only by the number of in-flight invocations (gpu::kBumpInFlight).
void countRequest(Atomic<uint>* counts, uint pixel) {
    uint before = counts[pixel].add(1u);
    if (before >= 4097u) counts[pixel].exchange(4097u);
}
