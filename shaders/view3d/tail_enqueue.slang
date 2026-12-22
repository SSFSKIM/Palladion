// Each pixel has a single owner, irrespective of the order of reservations.
// Word offsets are relative to the first queue, not to the head plane.
uint queueStart(BumpCounter* queues, uint bucket) {
    uint start = 0;
    for (uint k = 0; k < bucket; ++k) start += queues[k].capacity;
    return start;
}
uint tailTicket(BumpCounter* queues, uint bucket) {
    uint offset = bumpTakeGuarded(queues + bucket, 2u);
    return bumpRefused(offset) ? offset : queueStart(queues, bucket) + offset;
}
void putTicket(uint* tickets, uint ticket, uint pixel, uint head) {
    tickets[ticket] = pixel;
    tickets[ticket + 1] = head;
}
