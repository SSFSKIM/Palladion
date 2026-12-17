// Private shim over the unmodified packet transport. A separate logical
// allowance for the one output under construction is NOT a process limit.
#include "rates.c"

typedef struct {
    int64_t keep, work, actual, logical, peak, packet;
    int slots, abandon, spending, refused, policy;
} Cache;

int cache_probe(PQLag *j, int first, int proposed, int *available) {
    CHECK(j && !j->blocked && available && j->depth==4 && first==j->next && first%6==0);
    CHECK(first<j->positions && proposed>=0 && proposed<=4 && 6*proposed<=first);
    *available = proposed!=0;
    // Check every required generation before receiving any mask. Preserve
    // the original proposal; a miss never searches for a different donor.
    for (int k=0; k<6 && first+k<j->positions; ++k) {
        int from = first+k-6*proposed;
        if (j->origin[from%24]!=from) *available = 0;
    }
    return 0;
}

static void forget(PQLag *j, int part, int phase) {
    for (int i=0; i<24; ++i) {
        int at = j->origin[i];
        if (at<0 || at/6!=part || at%6>phase) continue;
        av_packet_unref(j->phase[i]);
        j->origin[i] = -1;
    }
    lag_count(j);
}

int cache_step(PQLag *j, Cache *q) {
    CHECK(j && !j->blocked && j->next>0 && j->depth==4 && j->joined);
    int last = j->next-1, part = last/6, phase = last%6;
    int source = j->back ? part-j->back : -1;
    q->peak = j->live.workspace_peak;
    q->packet = j->phase[last%24]->buf->size;
    if (q->peak>q->work) {
        // Detect and invalidate an overrun. Production has already spent
        // the allocation and private write: this is NOT an allocator guard.
        j->blocked = q->refused = 1;
        return __LINE__;
    }
    if (phase==0) {
        q->abandon = q->spending = 0;
        // Policies 1 and 2 use the known film length, never the next
        // proposal or mask. There is no consumer of a final donor.
        if (q->policy && part==(j->positions-1)/6) q->abandon = 1;
        if (part>=4 && source!=part-4) forget(j,part-4,5);
    }
    if (q->spending) forget(j,source,phase);

    // Before evicting any optional history, check whether the new
    // prefix fits alongside the unread donor suffix. Count aliases once.
    int64_t mandatory = 0;
    AVBuffer *seen[12];
    int used = 0;
    for (int i=0; i<24; ++i) {
        int at = j->origin[i];
        if (at<0 || (at/6!=part && !(at/6==source && at%6>phase))) continue;
        AVBufferRef *ref = j->phase[i]->buf;
        int k=0;
        while (k<used && seen[k]!=ref->buffer) ++k;
        if (k==used) {
            CHECK(used<12);
            seen[used++] = ref->buffer;
            mandatory += ref->size;
        }
    }
    if (mandatory>q->keep) q->abandon = 1;
    // At phase 5 the exact complete cost is known. Before that,
    // deferred admission uses only spare space after natural expiry.
    if (q->policy==2 && phase<5 && j->live.unique>q->keep) q->abandon = 1;
    if (q->abandon) forget(j,part,5);

    // Otherwise prefer recent histories. Giving up a donor which is
    // still being consumed clears ONLY the consumed prefix now. Release
    // the other phases one by one after their final use in this cut.
    for (int victim=part>4 ? part-4 : 0; victim<part && j->live.unique>q->keep; ++victim) {
        if (victim==source) {
            q->spending = 1;
            forget(j,victim,phase);
        } else forget(j,victim,5);
    }
    CHECK(j->live.unique<=q->keep);
    q->actual = j->live.unique;
    q->logical = j->live.logical;
    q->slots = 0;
    for (int i=0; i<24; ++i) if (j->origin[i]>=0) {
        int age = last-j->origin[i];
        CHECK(age>=0 && age<24);
        q->slots |= 1<<age;
    }
    return 0;
}
