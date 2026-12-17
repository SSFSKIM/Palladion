// Single-TU private fixture. Faults affect only the next mux call.
#include <libavformat/avformat.h>
static int pending_fault;
static int wrong_default;
void test_default(void) { wrong_default = 1; }

static int rate_header(AVFormatContext *s, AVDictionary **opts) {
    if (wrong_default) {
        // Let the muxer write the complete header and its CRC. Preserve
        // the 60 Hz tag and 0..17 ms interval; change only nominal rate.
        s->streams[0]->avg_frame_rate = (AVRational){60000,1001};
        wrong_default = 0;
    }
    return avformat_write_header(s,opts);
}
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
#define avformat_write_header rate_header
#include "lag_test.c"
#undef avformat_write_header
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
