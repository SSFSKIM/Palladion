#include "palladion/media/sound_work.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

namespace palladion::media {

namespace {

size_t processors() { return std::max(1u, std::thread::hardware_concurrency()); }

struct Turns {
    std::mutex m;
    std::condition_variable free;
    size_t most = 0, taken = 0;  // most 0: any number

    void take() {
        std::unique_lock lock(m);
        free.wait(lock, [&] { return most == 0 || taken < most; });
        ++taken;
    }
    void leave() {
        { std::lock_guard lock(m); --taken; }
        free.notify_one();
    }
};
Turns& turns() {
    static Turns t;
    return t;
}

}  // namespace

void soundThreads(size_t most) {
    { std::lock_guard lock(turns().m); turns().most = most; }
    turns().free.notify_all();
}

size_t soundThreadsBesideAPicture() { return std::max<size_t>(2, processors() / 4); }

void soundWork(size_t count, size_t most, const std::function<void(size_t)>& work) {
    std::atomic<size_t> next{0};
    const auto run = [&] {
        for (;;) {
            turns().take();
            const size_t i = next++;
            if (i < count) work(i);
            turns().leave();
            if (i >= count) return;
        }
    };
    std::vector<std::thread> threads;
    for (size_t t = std::min({most, count, processors()}); t-- > 1;) threads.emplace_back(run);
    run();
    for (std::thread& t : threads) t.join();
}

}  // namespace palladion::media
