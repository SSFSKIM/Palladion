#include <malloc.h>
#include <libavcodec/avcodec.h>

static int fail_next;
void fail_open(void) { fail_next=1; }

static int controlled_open(AVCodecContext *c, const AVCodec *codec, AVDictionary **opts) {
    if (fail_next) {
        fail_next=0;
        return AVERROR(ENOMEM);
    }
    return avcodec_open2(c,codec,opts);
}

#define avcodec_open2 controlled_open
#include "native.c"
#undef avcodec_open2

int64_t heap_now(void) {
    struct mallinfo2 m = mallinfo2();
    return m.uordblks + m.hblkhd;
}
