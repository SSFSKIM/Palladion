// Single-TU private fixture. Faults affect only the next mux call.
#include <libavformat/avformat.h>
static int pending_fault;
static int rate_write(AVFormatContext *s, AVPacket *p) {
    if (pending_fault==1) {
        ++p->pts;
        ++p->dts;
        --p->duration; // Keep Segment Duration right; only PTS is wrong.
    }
    if (pending_fault==2) ++p->duration; // All packet starts remain right.
    pending_fault = 0;
    return av_write_frame(s,p);
}
#define av_write_frame rate_write
#include "lag_test.c"
#undef av_write_frame
#include "../sparse/rate_check.inc"

int64_t test_tick(int i, int num, int den) {
    return lag_tick(i,(AVRational){num,den});
}

int test_fault(PQLag *job, int value) {
    CHECK(job && job->next==job->positions-1 && !pending_fault);
    pending_fault = value;
    return 0;
}
