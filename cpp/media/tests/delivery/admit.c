#include <libavcodec/avcodec.h>

static int countdown;
void fail_after(int n) { countdown = n; }

static int delayed_failure(AVCodecContext *c, const AVCodec *codec, AVDictionary **opts) {
    if (countdown && !--countdown) return AVERROR(ENOMEM);
    return avcodec_open2(c,codec,opts);
}

#define avcodec_open2 delayed_failure
#include "lag_test.c"
