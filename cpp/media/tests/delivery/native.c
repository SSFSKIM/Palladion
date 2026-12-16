// Single-TU driver. All frame generation is outside the packet bank.
#include "grid.c"
#include "../sparse/packet_bank.c"

// Independent dense source and conventional readback layout, including
// a nontrivial global tile permutation. No GPU in this test.
int make_strip(int n, int rgb, int t, int count, const uint32_t *ids,
               uint8_t *data, uint32_t *order) {
    AVFrame *f = av_frame_alloc();
    CHECK(f);
    f->format = rgb ? AV_PIX_FMT_BGRA : AV_PIX_FMT_YUV420P;
    f->width = 1920;
    f->height = 1080;
    OK(av_frame_get_buffer(f,32));
    pattern(f,t,10,rgb,n,0,0);
    int cols = n == 100 ? 10 : n == 225 ? 15 : 30;
    int w = 1920/cols, h = 1080/(n/cols);
    int cells = count*8100/n;
    int k = 0;
    for (int s = 0; s < count; ++s) {
        int left = ids[s]%cols*w, top = ids[s]/cols*h;
        for (int y = top; y < top+h; y += 4) {
            for (int x = left; x < left+w; x += 64) {
                int tile = (cells-1-k+t)%cells;
                order[k++] = tile;
                for (int r = 0; r < 4; ++r) {
                    uint8_t *src = f->data[0]+(y+r)*f->linesize[0];
                    if (rgb) {
                        uint8_t *dst = data+tile*1024+r*256;
                        for (int j = 0; j < 256; ++j) dst[j] = src[4*x+(j%2 ? j : j^2)];
                    } else {
                        memcpy(data+tile*256+r*64,src+x,64);
                        if (r%2) continue;
                        uint8_t *uv = data+cells*256+tile*128+r/2*64;
                        for (int j = 0; j < 64; ++j)
                            uv[j] = f->data[1+j%2][(y+r)/2*f->linesize[1+j%2]+(x+j)/2];
                    }
                }
            }
        }
    }
    av_frame_free(&f);
    CHECK(k == cells);
    return 0;
}
