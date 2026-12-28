// Encoded pieces kept by key (C7 D8, D9, D11): chunks of picture and whole sound tracks, each a directory
//
//   <dir>/<key>/<file>     the bytes, a file a player or ffmpeg reads
//   <dir>/<key>/record     "palladion.entry/1", then "name value" lines: `key`, `file`, `bytes`, `digest` (the BLAKE3-256
//                          of the file) and what its maker says of it; last `check`, the same of the lines before it
//   <dir>/<key>/<beside>   where a maker's fact `beside` names one: a second file that goes where the entry goes. Nobody
//                          checks it but its reader, for whom it may be missing, and the bound does not count it
//
// that appears by one rename, so a kill leaves a whole entry or none. Entries are never changed; `record`'s modification
// time is when one was last used. Under <cache root>/chunks/:
//
//   <epoch>/     chunks by render epoch (its first 16 hex digits, as the frame cache's directories)
//   sound/       sound tracks
//   work/<id>/   one run's own directory (WorkDir): hard links to the entries it will join, so that nothing evicted or
//                replaced meanwhile is missed (D11)
#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace palladion::media {

using Facts = std::map<std::string, std::string>;  // names without spaces; values of one line

struct Entry {
    std::string key;
    std::filesystem::path file;
    uint64_t bytes = 0;
    Facts facts;  // the maker's, and `digest`
    std::string fact(const std::string& name) const;  // "" when it has none
};

class EntryDir {
public:
    // With `create`, the directory is made by the first entry put in it. Without, putting one into a directory that is
    // gone fails: a run's own, whose owner was killed, is not brought back by a daemon still working for it.
    explicit EntryDir(std::filesystem::path dir, bool create = true) : dir_(std::move(dir)), create_(create) {}
    const std::filesystem::path& dir() const { return dir_; }

    // A hidden directory in this one to write an entry's file into; removed with what it holds unless published.
    class Staged {
    public:
        Staged() = default;
        Staged(Staged&& o) noexcept : path_(std::exchange(o.path_, {})) {}
        Staged& operator=(Staged&& o) noexcept;
        ~Staged();
        const std::filesystem::path& path() const { return path_; }

    private:
        friend class EntryDir;
        std::filesystem::path path_;
    };
    std::optional<Staged> stage(std::string* error) const;

    // Reads the staged `file` for its size and digest, writes the record and gives the entry its name, replacing any.
    std::optional<Entry> publish(Staged, const std::string& key, const std::string& file, Facts, std::string* error) const;

    // The entry, when its record reads and its file has the size it states. The bytes are intact()'s to check.
    std::optional<Entry> find(const std::string& key) const;
    // Whether the entry's file still has its digest.
    static bool intact(const Entry&);
    // Makes `from`'s entry one of this directory's too, by hard links (a copy where the filesystem has none), and marks
    // it used. Nothing when `from` has no such entry.
    std::optional<Entry> link(const EntryDir& from, const std::string& key, std::string* error) const;
    void remove(const std::string& key) const;

private:
    bool rename(Staged&, const std::string& key, std::string* error) const;
    std::filesystem::path dir_;
    bool create_;
};

// The first 16 hex digits of a render epoch, as a directory of `chunks` (the store's root, <cache root>/chunks).
EntryDir chunkStore(const std::filesystem::path& chunks, const std::string& epochHex);
EntryDir soundStore(const std::filesystem::path& chunks);
std::filesystem::path workDirs(const std::filesystem::path& chunks);  // where WorkDir::make makes them

// A run's own directory under `all`, locked while this lives and removed with it.
class WorkDir {
public:
    // Also removes the directories of runs that ended without doing so; those still InUse, when this one goes. Null, with the
    // reason, when it cannot be made.
    static std::unique_ptr<WorkDir> make(const std::filesystem::path& all, std::string* error);
    ~WorkDir();
    WorkDir(const WorkDir&) = delete;
    WorkDir& operator=(const WorkDir&) = delete;
    const std::filesystem::path& path() const { return path_; }

private:
    WorkDir() = default;
    std::filesystem::path path_;
    int lock_ = -1;
};

// For who writes into a run's directory, or into one in it: while this lives, no other run removes that directory, though its
// own was killed. So what is being made still gets whole and into the store, where the next run finds it.
class InUse {
public:
    explicit InUse(const std::filesystem::path& dir);
    ~InUse();
    InUse(const InUse&) = delete;
    InUse& operator=(const InUse&) = delete;

private:
    int fd_ = -1;  // the run's lock, which its owner shares
};

// Removes the entries used longest ago until those that stay hold at most `most` bytes, and the temporaries of writers
// gone for a day. Returns the bytes that stay.
uint64_t boundStore(const std::filesystem::path& chunks, uint64_t most);
// The store's bound: $PALLADION_CHUNK_STORE_GB (a number, 0 keeps nothing), else 8 GB.
uint64_t storeBound();

}  // namespace palladion::media
