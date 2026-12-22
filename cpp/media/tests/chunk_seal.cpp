// pld-chunk-seal DIR KEY NAME VALUE: the entry KEY of DIR, its record saying VALUE for NAME and sound in itself, as
// another engine would have written it. For worker_check.py.
#include "palladion/media/store.h"

#include <cstdio>

using namespace palladion::media;

int main(int argc, char** argv) {
    if (argc != 5) return 2;
    const EntryDir dir(argv[1], false);
    const std::optional<Entry> e = dir.find(argv[2]);
    std::string error = "no such entry";
    std::optional<EntryDir::Staged> s = e ? dir.stage(&error) : std::nullopt;
    if (s) {
        std::error_code ec;
        std::filesystem::copy_file(e->file, s->path() / e->file.filename(), ec);
        Facts facts = e->facts;
        facts[argv[3]] = argv[4];
        if (!ec && dir.publish(std::move(*s), argv[2], e->file.filename().string(), facts, &error)) return 0;
    }
    std::fprintf(stderr, "pld-chunk-seal: %s\n", error.c_str());
    return 1;
}
