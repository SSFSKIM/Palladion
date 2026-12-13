// The reload child's checked removal (reload_cache.h) on a stand-in cache root in a temporary directory: every refusal
// deletes nothing, and the one removal takes the reload child's folder and nothing beside it. No device, no Apple
// cache: a CPU test (unit, unit-sanitize).
#include "reload_cache.h"

#include <gtest/gtest.h>

#include <fstream>
#include <random>
#include <string>
#include <unistd.h>

namespace palladion::gpu::battery {
namespace {

namespace fs = std::filesystem;

// A stand-in cache root, physical, with what a real one holds around the reload child's folder: the shared entries at
// its top, and another program's folder.
class Root : public ::testing::Test {
protected:
    void SetUp() override {
        std::random_device rd;
        base = fs::canonical(fs::temp_directory_path()) /
               ("pld-reload-cache-" + std::to_string(getpid()) + "-" + std::to_string(rd()));
        fs::create_directories(base / "root");
        root = base / "root";
        for (const char* shared : {"com.apple.metal", "com.apple.gpuarchiver"}) file(root / shared / "kept");
        file(root / "org.example.other" / "com.apple.metal" / "kept");
    }
    void TearDown() override { fs::remove_all(base); }
    static void file(const fs::path& p) {
        fs::create_directories(p.parent_path());
        std::ofstream(p) << "x";
    }
    fs::path folder() const { return root / std::string(kReloadChildIdentifier); }
    // What must survive every call: the shared entries and the other program's folder.
    void expectNeighboursKept() const {
        EXPECT_TRUE(fs::exists(root / "com.apple.metal" / "kept"));
        EXPECT_TRUE(fs::exists(root / "com.apple.gpuarchiver" / "kept"));
        EXPECT_TRUE(fs::exists(root / "org.example.other" / "com.apple.metal" / "kept"));
    }
    void expectRefused(const FolderEmptied& r, const std::string& why) const {
        EXPECT_FALSE(r.ok);
        EXPECT_NE(r.refusal.find(why), std::string::npos) << r.refusal;
        EXPECT_NE(r.refusal.find("nothing removed"), std::string::npos) << r.refusal;
        EXPECT_EQ(r.refusal.find(base.string()), std::string::npos) << "a refusal names no path: " << r.refusal;
        expectNeighboursKept();
    }
    fs::path base, root;
};

TEST_F(Root, AnAbsentFolderIsNothingToDo) {
    const FolderEmptied r = emptyCacheFolder(root, kReloadChildIdentifier);
    EXPECT_TRUE(r.ok) << r.refusal;
    EXPECT_FALSE(r.existed);
    expectNeighboursKept();
}

TEST_F(Root, TheReloadChildsFolderIsRemovedWithItsEntriesCountedAndNothingBesideIt) {
    file(folder() / "com.apple.metal" / "a" / "b");
    file(folder() / "com.apple.metalfe" / "c");
    file(folder() / "com.apple.gpuarchiver" / "gpuarchiver-1" / "d");
    const FolderEmptied r = emptyCacheFolder(root, kReloadChildIdentifier);
    EXPECT_TRUE(r.ok) << r.refusal;
    EXPECT_TRUE(r.existed);
    EXPECT_EQ(r.entries, 3u);
    EXPECT_FALSE(fs::exists(folder()));
    expectNeighboursKept();
}

TEST_F(Root, TheSharedEntriesAtTheRootAreRefusedByName) {
    for (const char* shared : {"com.apple.metal", "com.apple.gpuarchiver", "com.apple.metalfe"})
        expectRefused(emptyCacheFolder(root, shared), "a shared entry of Apple's cache root");
}

TEST_F(Root, AnotherIdentifierIsRefused) {
    file(root / "org.palladion.gpu-archive-child" / "com.apple.metal" / "kept");
    for (const char* other : {"org.palladion.gpu-archive-child", "org.example.other", "", "..", "."})
        expectRefused(emptyCacheFolder(root, other), "not the reload child's identifier");
    EXPECT_TRUE(fs::exists(root / "org.palladion.gpu-archive-child" / "com.apple.metal" / "kept"));
}

TEST_F(Root, AMissingRelativeLinkedOrUnresolvedRootIsRefused) {
    file(folder() / "com.apple.metal" / "a");
    expectRefused(emptyCacheFolder(base / "missing", kReloadChildIdentifier), "does not exist");
    expectRefused(emptyCacheFolder(fs::path("root"), kReloadChildIdentifier), "not an absolute path");
    expectRefused(emptyCacheFolder(fs::path(), kReloadChildIdentifier), "not an absolute path");
    fs::create_directory_symlink(root, base / "link");
    expectRefused(emptyCacheFolder(base / "link", kReloadChildIdentifier), "not a real directory");
    expectRefused(emptyCacheFolder(root / ".." / "root", kReloadChildIdentifier), "physical form");
    file(base / "plain");
    expectRefused(emptyCacheFolder(base / "plain", kReloadChildIdentifier), "not a real directory");
    EXPECT_TRUE(fs::exists(folder() / "com.apple.metal" / "a"));
}

TEST_F(Root, AFolderThatIsALinkOrAFileIsRefused) {
    file(base / "elsewhere" / "com.apple.metal" / "kept");
    fs::create_directory_symlink(base / "elsewhere", folder());
    expectRefused(emptyCacheFolder(root, kReloadChildIdentifier), "not a real directory");
    EXPECT_TRUE(fs::exists(base / "elsewhere" / "com.apple.metal" / "kept"));
    fs::remove(folder());
    file(folder());
    expectRefused(emptyCacheFolder(root, kReloadChildIdentifier), "not a real directory");
    EXPECT_TRUE(fs::exists(folder()));
}

TEST_F(Root, AnEntryThatIsNotAnAppleCacheDirectoryRefusesTheWholeFolder) {
    file(folder() / "com.apple.metal" / "a");
    file(folder() / "notes.txt");
    expectRefused(emptyCacheFolder(root, kReloadChildIdentifier), "notes.txt");
    EXPECT_TRUE(fs::exists(folder() / "com.apple.metal" / "a"));
    fs::remove(folder() / "notes.txt");
    file(base / "elsewhere" / "kept");
    fs::create_directory_symlink(base / "elsewhere", folder() / "com.apple.metalfe");
    expectRefused(emptyCacheFolder(root, kReloadChildIdentifier), "com.apple.metalfe");
    EXPECT_TRUE(fs::exists(base / "elsewhere" / "kept"));
    EXPECT_TRUE(fs::exists(folder() / "com.apple.metal" / "a"));
}

}  // namespace
}  // namespace palladion::gpu::battery
