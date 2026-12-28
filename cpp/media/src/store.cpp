#include "palladion/media/store.h"

#include "palladion/ir/hash.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <random>
#include <span>
#include <sstream>
#include <vector>

#include <fcntl.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace palladion::media {

namespace fs = std::filesystem;

namespace {

constexpr char kFormat[] = "palladion.entry/1";

std::string randomName() {
    std::random_device rd;
    char b[20];
    std::snprintf(b, sizeof b, "%08x%08x", rd(), rd());
    return b;
}

bool fail(std::string* error, const std::string& why) {
    if (error) *error = why;
    return false;
}

std::optional<ir::Hash> digestOf(const fs::path& file, uint64_t* bytes) {
    struct Fd {
        int fd;
        ~Fd() {
            if (fd >= 0) ::close(fd);
        }
    } f{::open(file.c_str(), O_RDONLY | O_CLOEXEC)};
    struct stat st{};
    if (f.fd < 0 || ::fstat(f.fd, &st) != 0 || !S_ISREG(st.st_mode)) return std::nullopt;
    *bytes = uint64_t(st.st_size);
    if (st.st_size == 0) return ir::blake3({});
    void* p = ::mmap(nullptr, size_t(st.st_size), PROT_READ, MAP_PRIVATE, f.fd, 0);
    if (p == MAP_FAILED) return std::nullopt;
    const ir::Hash h = ir::blake3({static_cast<const uint8_t*>(p), size_t(st.st_size)});
    ::munmap(p, size_t(st.st_size));
    return h;
}

// One path component, never a hidden one, "." or "..".
bool plainName(const std::string& s) { return !s.empty() && s[0] != '.' && s.find('/') == std::string::npos; }

std::string checkOf(const std::string& lines) {
    return ir::blake3({reinterpret_cast<const uint8_t*>(lines.data()), lines.size()}).hex();
}

std::optional<Entry> readRecord(const fs::path& dir) {
    std::ifstream in(dir / "record", std::ios::binary);
    const std::string all(std::istreambuf_iterator<char>(in), {});
    // "check <64 digits>\n" ends it.
    if (all.size() < 71 || all.compare(all.size() - 71, 6, "check ") != 0) return std::nullopt;
    const std::string text = all.substr(0, all.size() - 71);
    if (all.substr(all.size() - 65, 64) != checkOf(text)) return std::nullopt;
    std::istringstream lines(text);
    std::string line;
    if (!std::getline(lines, line) || line != kFormat) return std::nullopt;
    Entry e;
    std::string file;
    while (std::getline(lines, line)) {
        const size_t space = line.find(' ');
        if (space == std::string::npos) return std::nullopt;
        const std::string name = line.substr(0, space), value = line.substr(space + 1);
        if (name == "key") e.key = value;
        else if (name == "file") file = value;
        else if (name == "bytes") e.bytes = std::strtoull(value.c_str(), nullptr, 10);
        else e.facts[name] = value;
    }
    if (!plainName(file) || e.fact("digest").empty()) return std::nullopt;
    e.file = dir / file;
    return e;
}

}  // namespace

std::string Entry::fact(const std::string& name) const {
    const auto it = facts.find(name);
    return it == facts.end() ? std::string() : it->second;
}

EntryDir::Staged& EntryDir::Staged::operator=(Staged&& o) noexcept {
    std::swap(path_, o.path_);
    return *this;
}

EntryDir::Staged::~Staged() {
    std::error_code e;
    if (!path_.empty()) fs::remove_all(path_, e);
}

std::optional<EntryDir::Staged> EntryDir::stage(std::string* error) const {
    Staged s;
    std::error_code ec;
    if (create_) fs::create_directories(dir_, ec);
    const fs::path path = dir_ / ("." + randomName() + ".tmp");
    if (ec || !fs::create_directory(path, ec) || ec) {
        fail(error, "cannot create " + path.string() + ": " + ec.message());
        return std::nullopt;
    }
    s.path_ = path;
    return s;
}

bool EntryDir::rename(Staged& s, const std::string& key, std::string* error) const {
    const fs::path to = dir_ / key;
    // A directory does not replace one that holds something, so an entry in the way goes aside first. Whoever puts
    // another there in between wrote the same entry.
    for (int i = 0; i < 8; ++i) {
        if (::rename(s.path_.c_str(), to.c_str()) == 0) {
            s.path_.clear();
            return true;
        }
        if (errno != ENOTEMPTY && errno != EEXIST) break;
        remove(key);
    }
    return fail(error, "cannot rename an entry to " + to.string() + ": " + std::strerror(errno));
}

std::optional<Entry> EntryDir::publish(Staged s, const std::string& key, const std::string& file, Facts facts,
                                       std::string* error) const {
    Entry e;
    const std::optional<ir::Hash> digest = digestOf(s.path() / file, &e.bytes);
    if (!digest) {
        fail(error, "cannot read back " + (s.path() / file).string());
        return std::nullopt;
    }
    facts["digest"] = digest->hex();
    {
        std::ostringstream lines;
        lines << kFormat << "\nkey " << key << "\nfile " << file << "\nbytes " << e.bytes << "\n";
        for (const auto& [name, value] : facts) lines << name << " " << value << "\n";
        std::ofstream out(s.path() / "record", std::ios::binary | std::ios::trunc);
        out << lines.str() << "check " << checkOf(lines.str()) << "\n";
        out.close();
        if (!out) {
            fail(error, "cannot write " + (s.path() / "record").string());
            return std::nullopt;
        }
    }
    if (!rename(s, key, error)) return std::nullopt;
    e.key = key, e.file = dir_ / key / file, e.facts = std::move(facts);
    return e;
}

std::optional<Entry> EntryDir::find(const std::string& key) const {
    if (!plainName(key)) return std::nullopt;
    std::optional<Entry> e = readRecord(dir_ / key);
    std::error_code ec;
    if (!e || e->key != key || fs::file_size(e->file, ec) != e->bytes || ec) return std::nullopt;
    return e;
}

bool EntryDir::intact(const Entry& e) {
    uint64_t bytes = 0;
    const std::optional<ir::Hash> h = digestOf(e.file, &bytes);
    return h && bytes == e.bytes && h->hex() == e.fact("digest");
}

std::optional<Entry> EntryDir::link(const EntryDir& from, const std::string& key, std::string* error) const {
    const std::optional<Entry> e = from.find(key);
    if (!e) return std::nullopt;
    std::optional<Staged> s = stage(error);
    if (!s) return std::nullopt;
    const fs::path record = from.dir_ / key / "record";
    if (const std::string beside = e->fact("beside"); plainName(beside)) {  // the entry is whole without it
        const fs::path f = from.dir_ / key / beside;
        std::error_code ec;
        fs::create_hard_link(f, s->path() / beside, ec);
        if (ec) fs::copy_file(f, s->path() / beside, ec);
    }
    for (const fs::path& f : {e->file, record}) {
        std::error_code ec;
        fs::create_hard_link(f, s->path() / f.filename(), ec);
        if (ec) fs::copy_file(f, s->path() / f.filename(), ec);
        if (ec) {  // evicted meanwhile, or no room: a miss
            fail(error, "cannot take " + f.string() + ": " + ec.message());
            return std::nullopt;
        }
    }
    std::error_code ec;
    fs::last_write_time(record, fs::file_time_type::clock::now(), ec);
    if (!rename(*s, key, error)) return std::nullopt;
    return find(key);
}

void EntryDir::remove(const std::string& key) const {
    if (!plainName(key)) return;
    // Its name goes in one step, so a reader finds the entry or none.
    const fs::path aside = dir_ / ("." + randomName() + ".tmp");
    std::error_code e;
    fs::rename(dir_ / key, aside, e);
    if (!e) fs::remove_all(aside, e);
}

EntryDir chunkStore(const fs::path& chunks, const std::string& epochHex) { return EntryDir(chunks / epochHex.substr(0, 16)); }
EntryDir soundStore(const fs::path& chunks) { return EntryDir(chunks / "sound"); }
fs::path workDirs(const fs::path& chunks) { return chunks / "work"; }

namespace {
int lock(const fs::path& path, int flags, int how) {
    const int fd = ::open(path.c_str(), flags | O_CLOEXEC, 0666);
    if (fd >= 0 && ::flock(fd, how | LOCK_NB) == 0) return fd;
    if (fd >= 0) ::close(fd);
    return -1;
}

// Removes the directories of runs whose owner is gone and in which nobody writes. Every one appears with its lock held (it is
// named after that), so one whose lock can be taken alone, or that has none, is nobody's.
void removeLeft(const fs::path& all) {
    std::error_code ec;
    std::vector<fs::path> runs;
    for (fs::directory_iterator it(all, ec), end; !ec && it != end; it.increment(ec))
        if (plainName(it->path().filename().string())) runs.push_back(it->path());
    for (const fs::path& dir : runs) {
        std::error_code e;
        const int fd = lock(dir / "lock", O_RDONLY, LOCK_EX);
        if (fd < 0 && (fs::exists(dir / "lock", e) || e)) continue;
        fs::remove_all(dir, e);
        if (fd >= 0) ::close(fd);
    }
}
}  // namespace

std::unique_ptr<WorkDir> WorkDir::make(const fs::path& all, std::string* error) {
    std::error_code ec;
    fs::create_directories(all, ec);
    removeLeft(all);

    std::unique_ptr<WorkDir> w(new WorkDir);
    for (int i = 0;; ++i) {
        const std::string id = randomName();
        const fs::path hidden = all / ("." + id + ".tmp");
        ec.clear();
        fs::create_directories(all, ec);  // another run may just have removed it, empty
        if (fs::create_directory(hidden, ec) && (w->lock_ = lock(hidden / "lock", O_RDWR | O_CREAT, LOCK_SH)) >= 0) {
            w->path_ = hidden;
            fs::rename(hidden, all / id, ec);
            if (!ec) {
                w->path_ = all / id;
                return w;
            }
        }
        if (i == 4 || !w->path_.empty()) break;
    }
    fail(error, "cannot make a working directory in " + all.string() + (ec ? ": " + ec.message() : ""));
    return nullptr;
}

WorkDir::~WorkDir() {
    std::error_code e;
    if (!path_.empty()) fs::remove_all(path_, e);
    if (lock_ >= 0) ::close(lock_);
    if (!path_.empty()) removeLeft(path_.parent_path());  // those that were still InUse as this one came
}

InUse::InUse(const fs::path& dir) {
    // What WorkDir::make made under workDirs(): beside any other output a file of that name is not this store's.
    for (const fs::path& d : {dir, dir.parent_path()})
        if (fd_ < 0 && d.parent_path().filename() == workDirs({}).filename()) fd_ = lock(d / "lock", O_RDONLY, LOCK_SH);
}

InUse::~InUse() {
    if (fd_ >= 0) ::close(fd_);
}

uint64_t boundStore(const fs::path& chunks, uint64_t most) {
    struct Kept {
        fs::path dir;
        uint64_t bytes;
        fs::file_time_type used;
    };
    std::vector<Kept> kept;
    std::vector<fs::path> stale;
    uint64_t total = 0;
    const auto dayAgo = fs::file_time_type::clock::now() - std::chrono::hours(24);
    std::error_code ec;
    for (fs::directory_iterator dir(chunks, ec), end; !ec && dir != end; dir.increment(ec)) {
        const bool work = dir->path().filename() == "work";
        std::error_code e;
        for (fs::directory_iterator it(dir->path(), e), last; !e && it != last; it.increment(e)) {
            std::error_code x;
            if (it->path().filename().string()[0] == '.') {
                if (const auto t = fs::last_write_time(it->path(), x); !x && t < dayAgo) stale.push_back(it->path());
            } else if (!work) {
                const auto used = fs::last_write_time(it->path() / "record", x);
                const std::optional<Entry> r = x ? std::nullopt : readRecord(it->path());
                // What does not read is nobody's entry: it goes first.
                kept.push_back({it->path(), r ? r->bytes : 0, r ? used : fs::file_time_type::min()});
                total += r ? r->bytes : 0;
            }
        }
    }
    std::sort(kept.begin(), kept.end(), [](const Kept& a, const Kept& b) { return a.used < b.used; });
    for (const Kept& k : kept) {
        if (total <= most && k.used != fs::file_time_type::min()) break;
        EntryDir(k.dir.parent_path()).remove(k.dir.filename().string());
        total -= k.bytes;
    }
    for (const fs::path& s : stale) fs::remove_all(s, ec);
    return total;
}

uint64_t storeBound() {
    const char* v = std::getenv("PALLADION_CHUNK_STORE_GB");
    char* end = nullptr;
    const double gb = v && *v ? std::strtod(v, &end) : 8;
    return uint64_t(std::clamp(v && *v && *end ? 8.0 : gb, 0.0, 1e9) * 1e9);
}

}  // namespace palladion::media
