// spikes/quality: raw 4:2:0 frames on stdin (nv12, or p010 with 10 bits) through the frame loop's encoder into a file.
//     pld-encode-trial WIDTH HEIGHT FPS BITS OUT.mp4 [COUNT,COUNT,...]   (how many equal frames each one stands for)
#include "loop_feed.h"

#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <sstream>

int main(int argc, char** argv) {
    using namespace palladion::media;
    if (argc < 6) return 2;
    LoopEncoderOptions o;
    o.format.width = std::atoi(argv[1]), o.format.height = std::atoi(argv[2]);
    o.format.rate = {uint32_t(std::atoi(argv[3])), 1}, o.format.bits = std::atoi(argv[4]);
    std::vector<uint32_t> counts;
    if (argc > 6)
        for (std::stringstream s(argv[6]); s.good();) {
            std::string n;
            std::getline(s, n, ',');
            counts.push_back(uint32_t(std::atoi(n.c_str())));
        }
    std::vector<uint8_t> frames;
    std::vector<uint8_t> part(64 << 20);
    while (const size_t n = std::fread(part.data(), 1, part.size(), stdin)) frames.insert(frames.end(), part.begin(), part.begin() + long(n));
    loopfeed::Feeder feed(o, false);
    std::string why = feed.why();
    if (why.empty()) {
        const uint32_t written = feed.run(frames, argv[5], loopfeed::Fault::None, &why, counts);
        if (why.empty()) return std::printf("%u\n", written), 0;
    }
    std::fprintf(stderr, "%s\n", why.c_str());
    return 1;
}
