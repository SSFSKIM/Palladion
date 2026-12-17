#include "native.c"
#include "../sparse/lag.c"

int make_input(int n, int rgb, int t, uint8_t *data, int version) {
    AVFrame *f = av_frame_alloc();
    CHECK(f);
    f->format = rgb ? AV_PIX_FMT_BGRA : AV_PIX_FMT_YUV420P;
    f->width = 1920;
    f->height = 1080;
    OK(av_frame_get_buffer(f,32));
    pattern(f,t,version,rgb,n,0,0);
    for (int y = 0; y < 1080; ++y) {
        uint8_t *v = f->data[0]+y*f->linesize[0];
        if (rgb) {
            for (int x = 0; x < 7680; ++x)
                data[7680*y+x] = v[(x%2) ? x : x^2];
        } else memcpy(data+y*1920,v,1920);
    }
    if (!rgb) for (int y = 0; y < 540; ++y)
        for (int x = 0; x < 1920; ++x)
            data[(1080+y)*1920+x] = f->data[1+x%2][y*f->linesize[1+x%2]+x/2];
    av_frame_free(&f);
    return 0;
}

int make_dense(int n, int rgb, int t, uint8_t *data) {
    return make_input(n,rgb,t,data,10);
}
