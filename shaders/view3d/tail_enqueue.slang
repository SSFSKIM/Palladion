// Each pixel has a single owner, irrespective of the order of reservations.
// Word offsets are relative to the first queue, not to the head plane.
void tailEnqueue(BumpCounter* queues, uint* tickets, uint bucket, uint pixel, uint head) {
    uint offset = bumpTakeGuarded(queues + bucket, 2u);
    if (bumpRefused(offset)) return;
    for (uint k = 0; k < bucket; ++k) offset += queues[k].capacity;
    tickets[offset] = pixel;
    tickets[offset + 1] = head;
}
