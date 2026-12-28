// Entries on disk (C7 D8, D9, D11): whole or absent, found by key, bounded, and never taken from a run that holds them.
#include "palladion/media/store.h"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <fstream>
#include <thread>

#include <signal.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

using namespace palladion::media;
namespace fs = std::filesystem;

namespace {

struct Store : ::testing::Test {
    fs::path root;
    std::string error;
    void SetUp() override {
        std::string name = ::testing::TempDir() + "pld_store_XXXXXX";
        ASSERT_NE(::mkdtemp(name.data()), nullptr);
        root = name;
    }
    void TearDown() override { fs::remove_all(root); }

    std::optional<Entry> put(const EntryDir& d, const std::string& key, const std::string& bytes) {
        std::optional<EntryDir::Staged> s = d.stage(&error);
        if (!s) return std::nullopt;
        std::ofstream(s->path() / "stream.hevc") << bytes;
        return d.publish(std::move(*s), key, "stream.hevc", {{"frames", "7"}, {"device", "an L4, say"}}, &error);
    }
    void used(const EntryDir& d, const std::string& key, int hoursAgo) {
        fs::last_write_time(d.dir() / key / "record", fs::file_time_type::clock::now() - std::chrono::hours(hoursAgo));
    }
    static size_t entriesIn(const fs::path& dir) {
        std::error_code ec;
        size_t n = 0;
        for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) ++n;
        return n;
    }
};

std::string text(const fs::path& p) {
    std::ifstream in(p);
    return {std::istreambuf_iterator<char>(in), {}};
}

}  // namespace

TEST_F(Store, AnEntryIsFoundWithWhatItsMakerSaid) {
    const EntryDir d = chunkStore(root, std::string(64, 'a'));
    EXPECT_EQ(d.dir(), root / std::string(16, 'a'));
    EXPECT_FALSE(d.find("k1"));
    ASSERT_TRUE(put(d, "k1", "hello")) << error;
    const std::optional<Entry> e = d.find("k1");
    ASSERT_TRUE(e);
    EXPECT_EQ(e->bytes, 5u);
    EXPECT_EQ(e->fact("frames"), "7");
    EXPECT_EQ(e->fact("device"), "an L4, say");
    EXPECT_EQ(e->fact("nothing"), "");
    EXPECT_EQ(text(e->file), "hello");
    EXPECT_TRUE(EntryDir::intact(*e));
    ASSERT_TRUE(put(d, "k1", "hello again")) << error;  // one in the way is replaced
    EXPECT_EQ(text(d.find("k1")->file), "hello again");
    { const auto left = d.stage(&error); }  // one never published leaves nothing
    EXPECT_EQ(entriesIn(d.dir()), 1u);
}

TEST_F(Store, ADamagedEntryIsAMissOrCaughtByItsDigest) {
    const EntryDir d(root / "e");
    ASSERT_TRUE(put(d, "k", "hello"));
    std::ofstream(d.dir() / "k" / "stream.hevc") << "hellp";
    ASSERT_TRUE(d.find("k"));
    EXPECT_FALSE(EntryDir::intact(*d.find("k")));
    std::ofstream(d.dir() / "k" / "stream.hevc") << "hell";
    EXPECT_FALSE(d.find("k")) << "another size";
    ASSERT_TRUE(put(d, "k", "hello"));
    fs::rename(d.dir() / "k", d.dir() / "j");
    EXPECT_FALSE(d.find("j")) << "a record of another key";
    ASSERT_TRUE(put(d, "k", "hello"));
    const std::string record = text(d.dir() / "k" / "record");
    for (size_t n : {size_t(0), size_t(20), record.size() - 80, record.size() - 71, record.size() - 1}) {
        std::ofstream(d.dir() / "k" / "record") << record.substr(0, n);
        EXPECT_FALSE(d.find("k")) << "a record cut short at " << n;
    }
    EXPECT_FALSE(d.find("../e/j"));
}

TEST_F(Store, ALinkedEntryOutlivesTheOneItCameFrom) {
    const EntryDir store = chunkStore(root, "0123456789abcdef0123");
    ASSERT_TRUE(put(store, "k", "hello"));
    used(store, "k", 5);
    const std::unique_ptr<WorkDir> w = WorkDir::make(workDirs(root), &error);
    ASSERT_TRUE(w) << error;
    const EntryDir mine(w->path());
    EXPECT_FALSE(mine.link(store, "other", &error));
    ASSERT_TRUE(mine.link(store, "k", &error)) << error;
    EXPECT_TRUE(fs::file_time_type::clock::now() - fs::last_write_time(store.dir() / "k" / "record") < std::chrono::hours(1))
        << "marked used";
    EXPECT_EQ(boundStore(root, 0), 0u);
    EXPECT_FALSE(store.find("k"));
    ASSERT_TRUE(mine.find("k"));
    EXPECT_TRUE(EntryDir::intact(*mine.find("k")));
}

TEST_F(Store, AFileBesideAnEntrysGoesWhereItGoes) {
    const EntryDir store = chunkStore(root, "0123456789abcdef0123"), mine(root / "run");
    std::optional<EntryDir::Staged> s = store.stage(&error);
    ASSERT_TRUE(s) << error;
    std::ofstream(s->path() / "stream.hevc") << "hello";
    std::ofstream(s->path() / "small") << "h";
    ASSERT_TRUE(store.publish(std::move(*s), "k", "stream.hevc", {{"beside", "small"}}, &error)) << error;
    ASSERT_TRUE(mine.link(store, "k", &error)) << error;
    EXPECT_EQ(text(mine.dir() / "k" / "small"), "h");
    fs::remove(store.dir() / "k" / "small");  // without it the entry is as good
    ASSERT_TRUE(mine.link(store, "k", &error)) << error;
    EXPECT_FALSE(fs::exists(mine.dir() / "k" / "small"));
}

TEST_F(Store, TheBoundTakesWhatWasUsedLongestAgo) {
    const EntryDir a = chunkStore(root, "aaaaaaaaaaaaaaaaaa"), b = chunkStore(root, "bbbbbbbbbbbbbbbbbb"), s = soundStore(root);
    int hours = 0;
    for (const auto& [d, k] : {std::pair{&a, "1"}, {&b, "2"}, {&s, "3"}, {&a, "4"}}) {
        ASSERT_TRUE(put(*d, k, std::string(100, 'x')));
        used(*d, k, 10 - hours++);
    }
    used(a, "1", 0);
    fs::create_directories(a.dir() / "nothing");
    fs::create_directories(a.dir() / ".dead.tmp");
    fs::last_write_time(a.dir() / ".dead.tmp", fs::file_time_type::clock::now() - std::chrono::hours(30));
    fs::create_directories(a.dir() / ".live.tmp");
    EXPECT_EQ(boundStore(root, 1000), 400u);
    EXPECT_FALSE(fs::exists(a.dir() / "nothing")) << "what is no entry goes whatever the room";
    EXPECT_FALSE(fs::exists(a.dir() / ".dead.tmp"));
    EXPECT_TRUE(fs::exists(a.dir() / ".live.tmp"));
    EXPECT_EQ(boundStore(root, 250), 200u);
    EXPECT_TRUE(a.find("1"));
    EXPECT_FALSE(b.find("2"));
    EXPECT_FALSE(s.find("3"));
    EXPECT_TRUE(a.find("4"));
}

TEST_F(Store, AWorkingDirectoryGoesWithItsOwnerHoweverItEnds) {
    std::unique_ptr<WorkDir> mine = WorkDir::make(workDirs(root), &error);
    ASSERT_TRUE(mine) << error;
    int ready[2];
    ASSERT_EQ(::pipe(ready), 0);
    const pid_t child = ::fork();
    ASSERT_GE(child, 0);
    if (child == 0) {
        const std::unique_ptr<WorkDir> w = WorkDir::make(workDirs(root), nullptr);
        (void)!::write(ready[1], w ? "y" : "n", 1);
        for (;;) ::pause();
    }
    char c = 0;
    ASSERT_EQ(::read(ready[0], &c, 1), 1);
    ASSERT_EQ(c, 'y');
    EXPECT_EQ(entriesIn(root / "work"), 2u);
    ::kill(child, SIGKILL);
    ::waitpid(child, nullptr, 0);
    std::unique_ptr<WorkDir> again;
    {
        fs::path killed;
        for (const auto& d : fs::directory_iterator(root / "work"))
            if (d.path() != mine->path()) killed = d.path();
        const InUse daemon(killed / "epoch");
        again = WorkDir::make(workDirs(root), &error);
        EXPECT_TRUE(again) << error;
        EXPECT_TRUE(fs::exists(killed)) << "a daemon is still at work in it";
        EXPECT_TRUE(EntryDir(killed, false).stage(&error)) << error;
    }
    again.reset();
    EXPECT_EQ(entriesIn(root / "work"), 1u) << "the run that found it in use removes it as it ends";
    const std::unique_ptr<WorkDir> next = WorkDir::make(workDirs(root), &error);
    ASSERT_TRUE(next) << error;
    EXPECT_EQ(entriesIn(root / "work"), 2u) << "the killed one's is gone";
    EXPECT_TRUE(fs::exists(mine->path()));
    // A daemon still at work for the killed run: it cannot bring its directory back, and one without a lock goes too.
    const EntryDir gone(root / "work" / "0123", false);
    EXPECT_FALSE(gone.stage(&error));
    fs::create_directories(root / "work" / "4567" / "k");
    const std::unique_ptr<WorkDir> third = WorkDir::make(workDirs(root), &error);
    ASSERT_TRUE(third) << error;
    EXPECT_EQ(entriesIn(root / "work"), 3u);
    EXPECT_FALSE(fs::exists(root / "work" / "4567"));
    mine.reset();
    EXPECT_EQ(entriesIn(root / "work"), 2u);
    ::close(ready[0]), ::close(ready[1]);
}

// Many writers and one that evicts everything: whoever linked an entry has it whole.
TEST_F(Store, WritersAndEvictionTogether) {
    const EntryDir store = chunkStore(root, "cccccccccccccccccc");
    std::vector<std::thread> threads;
    std::atomic<int> held{0};
    for (int t = 0; t < 4; ++t)
        threads.emplace_back([&, t] {
            const EntryDir mine(root / "work" / ("w" + std::to_string(t)));
            for (int i = 0; i < 60; ++i) {
                const std::string key = "k" + std::to_string(i % 5);
                std::string e;
                std::optional<EntryDir::Staged> s = mine.stage(&e);
                ASSERT_TRUE(s) << e;
                std::ofstream(s->path() / "f") << key;
                ASSERT_TRUE(mine.publish(std::move(*s), key, "f", {}, &e)) << e;
                store.link(mine, key, &e);  // may find another's in the way
                const std::optional<Entry> got = EntryDir(root / "work" / ("r" + std::to_string(t))).link(store, key, &e);
                if (got) {
                    EXPECT_EQ(text(got->file), key);
                    ++held;
                }
            }
        });
    for (int i = 0; i < 100; ++i) boundStore(root, 0);
    for (std::thread& t : threads) t.join();
    EXPECT_GT(held.load(), 0);
}
