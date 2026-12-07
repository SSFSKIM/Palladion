// s3vvtest — Vulkan Video encoder self-test through rhi::VideoEncoder, on synthetic NV12 frames.
//   s3vvtest [--codec hevc|av1] [--size WxH] [--frames N] [--qp Q] [--quality L] [--gop G] [--inflight K]
//            [--no-validation] [--timed F] [--repeat R] [--threads] [--out FILE] [--keep]
// 1. Correctness: N distinct frames (textured, translating by (4,2) px per frame, plus a moving inverted band), each
//    uploaded into a ring of kBufVideoSrc buffers by writeBuffer + its own submission (so `ready` is a real serial),
//    encoded, written as .hevc (Annex B) or .ivf, decoded by FFmpeg through a pipe, and compared with the source:
//    Y/Cb/Cr PSNR per frame, and each decoded frame must be closer to its own source than to its neighbours.
// 2. Throughput (--timed F, --repeat R): F frames from 8 pre-uploaded distinct buffers, K in flight, encode+receive on
//    one thread (--threads: receive on a second thread, as a production encoder would); frames/s and process CPU ms
//    per frame per repeat (the first repeat is reported and not counted).
// QP: HEVC QP for hevc, base_q_idx for av1 (default 22 and 96).
#include "common.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <ctime>
#include <string>
#include <thread>
#include <vector>

namespace {

uint32_t hash2(uint32_t x, uint32_t y) {
    uint32_t h = x * 374761393u + y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}
float unit(uint32_t h) { return float(h & 0xFFFF) / 65535.0f; }

// Precomputed textures sampled at a per-frame offset.
struct Source {
    uint32_t W, H, LW, LH, CW, CH;
    std::vector<uint8_t> luma, chroma;   // chroma interleaved Cb,Cr
    Source(uint32_t w, uint32_t h) : W(w), H(h), LW(w + 1024), LH(h + 512), CW(w / 2 + 512), CH(h / 2 + 256) {
        luma.resize(size_t(LW) * LH);
        for (uint32_t y = 0; y < LH; ++y)
            for (uint32_t x = 0; x < LW; ++x) {
                float f = 0.5f + 0.22f * std::sin(x * 0.021f) * std::cos(y * 0.017f) + 0.12f * std::sin((x * 0.6f + y * 0.8f) * 0.09f) +
                          0.12f * (unit(hash2(x / 24, y / 24)) - 0.5f) + 0.02f * (unit(hash2(x, y)) - 0.5f);
                luma[size_t(y) * LW + x] = uint8_t(std::lround(16.0f + 219.0f * std::fmin(std::fmax(f, 0.0f), 1.0f)));
            }
        chroma.resize(size_t(CW) * CH * 2);
        for (uint32_t y = 0; y < CH; ++y)
            for (uint32_t x = 0; x < CW; ++x) {
                float cb = 128.0f + 60.0f * std::sin(x * 0.013f + y * 0.007f);
                float cr = 128.0f + 55.0f * std::cos(x * 0.009f - y * 0.011f) + 15.0f * (unit(hash2(x / 12 + 7, y / 12)) - 0.5f);
                chroma[(size_t(y) * CW + x) * 2] = uint8_t(std::lround(cb));
                chroma[(size_t(y) * CW + x) * 2 + 1] = uint8_t(std::lround(cr));
            }
    }
    // Frame t as NV12 with the given row pitch.
    void frame(uint32_t t, uint32_t pitch, uint8_t* out) const {
        const uint32_t ox = (4 * t) % 1024, oy = (2 * t) % 512, cx = (2 * t) % 512, cy = t % 256;
        const uint32_t band = (37 * t) % (H - 16);
        for (uint32_t y = 0; y < H; ++y) {
            uint8_t* row = out + size_t(y) * pitch;
            memcpy(row, &luma[size_t(y + oy) * LW + ox], W);
            if (y >= band && y < band + 16)
                for (uint32_t x = 0; x < W; ++x) row[x] = uint8_t(251 - row[x]);
        }
        uint8_t* c = out + size_t(pitch) * H;
        for (uint32_t y = 0; y < H / 2; ++y) {
            uint8_t* row = c + size_t(y) * pitch;
            memcpy(row, &chroma[(size_t(y + cy) * CW + cx) * 2], W);
            if (y >= band / 2 && y < band / 2 + 8)
                for (uint32_t x = 0; x < W; ++x) row[x] = uint8_t(256 - row[x]);
        }
    }
};

double psnr(const uint8_t* a, const uint8_t* b, size_t n) {
    double se = 0;
    for (size_t i = 0; i < n; ++i) { double d = double(a[i]) - double(b[i]); se += d * d; }
    if (se == 0) return 99.0;
    return 10.0 * std::log10(255.0 * 255.0 / (se / double(n)));
}
// Chroma of tightly packed NV12: deinterleaved PSNR of Cb (k=0) or Cr (k=1).
double psnrChroma(const uint8_t* a, const uint8_t* b, size_t pairs, int k) {
    double se = 0;
    for (size_t i = 0; i < pairs; ++i) { double d = double(a[2 * i + k]) - double(b[2 * i + k]); se += d * d; }
    if (se == 0) return 99.0;
    return 10.0 * std::log10(255.0 * 255.0 / (se / double(pairs)));
}

double cpuSeconds() {
    timespec ts;
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}

void put32(std::vector<uint8_t>& v, uint32_t x) { for (int i = 0; i < 4; ++i) v.push_back(uint8_t(x >> (8 * i))); }
void put16(std::vector<uint8_t>& v, uint16_t x) { v.push_back(uint8_t(x)); v.push_back(uint8_t(x >> 8)); }

} // namespace

int main(int argc, char** argv) {
    std::string codec = app::argValue(argc, argv, "--codec", "hevc");
    uint32_t W = 1920, H = 1080;
    sscanf(app::argValue(argc, argv, "--size", "1920x1080"), "%ux%u", &W, &H);
    const bool av1 = codec == "av1";
    const uint32_t N = uint32_t(atoi(app::argValue(argc, argv, "--frames", "120")));
    const uint32_t K = uint32_t(atoi(app::argValue(argc, argv, "--inflight", "4")));
    const uint32_t timed = uint32_t(atoi(app::argValue(argc, argv, "--timed", "0")));
    const uint32_t repeat = uint32_t(atoi(app::argValue(argc, argv, "--repeat", "1")));
    rhi::VideoEncoderDesc ed;
    ed.codec = av1 ? rhi::VideoCodec::AV1 : rhi::VideoCodec::HEVC;
    ed.width = W;
    ed.height = H;
    ed.fps = 60;
    ed.gop = uint32_t(atoi(app::argValue(argc, argv, "--gop", "60")));
    ed.qp = uint32_t(atoi(app::argValue(argc, argv, "--qp", av1 ? "96" : "22")));
    ed.quality = uint32_t(atoi(app::argValue(argc, argv, "--quality", "0")));
    ed.maxInFlight = K;
    std::string outPath = app::argValue(argc, argv, "--out", av1 ? "vvtest.ivf" : "vvtest.hevc");

    rhi::DeviceOptions opt;
    opt.validation = !app::argFlag(argc, argv, "--no-validation");
    opt.videoEncode = true;
    auto dev = rhi::createVulkanDevice(opt);
    fprintf(stderr, "[vvtest] %s, %s %ux%u, qp %u, quality %u, gop %u, %u in flight\n", dev->caps().adapter.c_str(), av1 ? "AV1" : "HEVC", W, H, ed.qp, ed.quality, ed.gop, K);
    if (!(av1 ? dev->caps().videoEncodeAV1 : dev->caps().videoEncodeHEVC)) { fprintf(stderr, "[vvtest] codec not offered by the device\n"); return 2; }
    std::unique_ptr<rhi::VideoEncoder> enc(dev->createVideoEncoder(ed));
    if (!enc) { fprintf(stderr, "[vvtest] encoder creation failed\n"); return 2; }

    const uint32_t pitch = (W + 255) / 256 * 256;
    const size_t bytes = size_t(pitch) * H * 3 / 2, packed = size_t(W) * H * 3 / 2;
    auto t0 = std::chrono::steady_clock::now();
    Source src(W, H);
    fprintf(stderr, "[vvtest] source textures %.0f ms\n", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());

    int rc = 0;
    if (N > 0) {
        // ---- correctness
        std::vector<rhi::Buffer*> ring(K);
        for (auto& b : ring) b = dev->createBuffer({bytes, rhi::kBufVideoSrc | rhi::kBufCopyDst, "nv12 ring"});
        std::vector<uint8_t> frame(bytes, 0), bits;
        std::vector<std::vector<uint8_t>> units;
        size_t total = 0;
        for (uint32_t i = 0; i < N + K; ++i) {
            if (i >= K) {
                if (!enc->receive(bits)) { fprintf(stderr, "[vvtest] receive failed at frame %u\n", i - K); return 1; }
                total += bits.size();
                units.push_back(bits);
            }
            if (i < N) {
                src.frame(i, pitch, frame.data());
                dev->writeBuffer(ring[i % K], 0, frame.data(), bytes);
                rhi::SubmitSerial ready = dev->submit(dev->beginCommands());
                if (!enc->encode(ring[i % K], pitch, ready)) { fprintf(stderr, "[vvtest] encode failed at frame %u\n", i); return 1; }
            }
        }
        dev->wait(dev->submit(dev->beginCommands()));
        std::vector<uint8_t> file;
        if (av1) {   // IVF
            file.insert(file.end(), {'D', 'K', 'I', 'F'});
            put16(file, 0); put16(file, 32);
            file.insert(file.end(), {'A', 'V', '0', '1'});
            put16(file, uint16_t(W)); put16(file, uint16_t(H));
            put32(file, ed.fps); put32(file, 1); put32(file, uint32_t(units.size())); put32(file, 0);
            for (size_t i = 0; i < units.size(); ++i) {
                put32(file, uint32_t(units[i].size()));
                put32(file, uint32_t(i)); put32(file, 0);
                file.insert(file.end(), units[i].begin(), units[i].end());
            }
        } else {
            for (auto& u : units) file.insert(file.end(), u.begin(), u.end());
        }
        FILE* fo = fopen(outPath.c_str(), "wb");
        if (!fo) { fprintf(stderr, "cannot write %s\n", outPath.c_str()); return 2; }
        fwrite(file.data(), 1, file.size(), fo);
        fclose(fo);
        fprintf(stderr, "[vvtest] %u frames, %.1f kB/frame mean, key frame %.1f kB, %s\n", N, total / 1024.0 / N, units[0].size() / 1024.0, outPath.c_str());

        // ---- decode and compare
        std::string cmd = std::string(getenv("HOME")) + "/ffmpeg/bin/ffmpeg -v error -i " + outPath + " -f rawvideo -pix_fmt nv12 -";
        FILE* p = popen(cmd.c_str(), "r");
        std::vector<uint8_t> dec(packed);
        std::vector<std::vector<uint8_t>> exp(3, std::vector<uint8_t>(packed));
        auto expected = [&](int t, std::vector<uint8_t>& v) {
            if (t < 0 || t >= int(N)) return false;
            src.frame(uint32_t(t), W, v.data());
            return true;
        };
        uint32_t got = 0, orderFails = 0;
        double sumY = 0, sumCb = 0, sumCr = 0, minY = 1e9, minMargin = 1e9;
        const size_t ySize = size_t(W) * H, pairs = ySize / 4;
        while (fread(dec.data(), 1, packed, p) == packed) {
            const int i = int(got);
            bool hasPrev = expected(i - 1, exp[0]), hasCur = expected(i, exp[1]), hasNext = expected(i + 1, exp[2]);
            if (!hasCur) { got++; continue; }
            double y = psnr(dec.data(), exp[1].data(), ySize);
            double cb = psnrChroma(dec.data() + ySize, exp[1].data() + ySize, pairs, 0), cr = psnrChroma(dec.data() + ySize, exp[1].data() + ySize, pairs, 1);
            double prev = hasPrev ? psnr(dec.data(), exp[0].data(), ySize) : 0, next = hasNext ? psnr(dec.data(), exp[2].data(), ySize) : 0;
            double margin = y - std::max(prev, next);
            if (margin <= 0) orderFails++;
            minMargin = std::min(minMargin, margin);
            sumY += y; sumCb += cb; sumCr += cr;
            minY = std::min(minY, y);
            if (getenv("S3_VV_PERFRAME") || i < 3 || i % 30 == 0)
                fprintf(stderr, "[vvtest] frame %3d: PSNR Y %.2f Cb %.2f Cr %.2f dB | vs previous source %.2f, next %.2f | %zu bytes\n", i, y, cb, cr, prev, next,
                        size_t(i) < units.size() ? units[i].size() : 0);
            got++;
        }
        int st = pclose(p);
        bool pass = got == N && orderFails == 0 && minY > 35.0 && st == 0;
        printf("VVTEST %s %ux%u qp=%u quality=%u frames=%u decoded=%u PSNR mean Y %.2f Cb %.2f Cr %.2f min Y %.2f | order fails %u (min margin %.2f dB) | %.1f kB/frame | errors=%u | %s\n",
               av1 ? "av1" : "hevc", W, H, ed.qp, ed.quality, N, got, got ? sumY / got : 0, got ? sumCb / got : 0, got ? sumCr / got : 0, minY, orderFails, minMargin,
               total / 1024.0 / N, dev->errorCount(), pass && dev->errorCount() == 0 ? "PASS" : "FAIL");
        if (!(pass && dev->errorCount() == 0)) rc = 1;
        if (!app::argFlag(argc, argv, "--keep")) remove(outPath.c_str());
        for (auto* b : ring) dev->destroy(b);
    }

    if (timed > 0) {
        // ---- throughput: 8 distinct pre-uploaded frames
        const uint32_t M = 8;
        std::vector<rhi::Buffer*> bufs(M);
        std::vector<uint8_t> frame(bytes, 0), bits;
        for (uint32_t m = 0; m < M; ++m) {
            bufs[m] = dev->createBuffer({bytes, rhi::kBufVideoSrc | rhi::kBufCopyDst, "nv12 timed"});
            src.frame(1000 + 7 * m, pitch, frame.data());
            dev->writeBuffer(bufs[m], 0, frame.data(), bytes);
        }
        rhi::SubmitSerial ready = dev->submit(dev->beginCommands());
        dev->wait(ready);
        double sumFps = 0, mnFps = 1e9, mxFps = 0, sumCpu = 0;
        uint32_t counted = 0;
        for (uint32_t r = 0; r < repeat; ++r) {
            auto w0 = std::chrono::steady_clock::now();
            double c0 = cpuSeconds();
            size_t total = 0;
            if (app::argFlag(argc, argv, "--threads")) {
                std::atomic<uint32_t> fails{0};
                std::atomic<size_t> sum{0};
                std::thread rx([&] {
                    std::vector<uint8_t> b;
                    for (uint32_t i = 0; i < timed; ++i) {
                        uint32_t spins = 0;
                        while (!enc->receive(b) && ++spins < 200000)   // false: nothing queued yet; poll without burning a core
                            std::this_thread::sleep_for(std::chrono::microseconds(50));
                        if (spins >= 200000) { fails++; return; }
                        sum += b.size();
                    }
                });
                for (uint32_t i = 0; i < timed; ++i)
                    if (!enc->encode(bufs[i % M], pitch, ready)) fails++;
                rx.join();
                total = sum;
                if (fails) { fprintf(stderr, "[vvtest] encode failed (timed, threaded)\n"); return 1; }
            } else {
                for (uint32_t i = 0; i < timed + K; ++i) {
                    if (i >= K) {
                        if (!enc->receive(bits)) { fprintf(stderr, "[vvtest] receive failed (timed)\n"); return 1; }
                        total += bits.size();
                    }
                    if (i < timed && !enc->encode(bufs[i % M], pitch, ready)) { fprintf(stderr, "[vvtest] encode failed (timed)\n"); return 1; }
                }
            }
            double wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - w0).count(), cpu = cpuSeconds() - c0;
            double fps = timed / wall, cpuMs = cpu * 1000.0 / timed;
            printf("VVTIME %s %ux%u qp=%u quality=%u repeat %u%s: %u frames in %.3f s = %.1f fps, CPU %.3f ms/frame, %.1f kB/frame\n", av1 ? "av1" : "hevc", W, H, ed.qp, ed.quality,
                   r, r == 0 && repeat > 1 ? " (discarded)" : "", timed, wall, fps, cpuMs, total / 1024.0 / timed);
            if (r > 0 || repeat == 1) {
                sumFps += fps; mnFps = std::min(mnFps, fps); mxFps = std::max(mxFps, fps); sumCpu += cpuMs; counted++;
            }
        }
        if (counted)
            printf("VVTIME-SUMMARY %s %ux%u qp=%u quality=%u: %.1f fps [%.1f-%.1f], CPU %.3f ms/frame, %u repeats x %u frames, %u in flight, errors=%u\n", av1 ? "av1" : "hevc", W, H, ed.qp,
                   ed.quality, sumFps / counted, mnFps, mxFps, sumCpu / counted, counted, timed, K, dev->errorCount());
        for (auto* b : bufs) dev->destroy(b);
    }
    enc.reset();
    return rc;
}
