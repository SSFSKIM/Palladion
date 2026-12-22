// The pinned ffmpeg binary as a child process fed over a pipe (C1 FD12): the software encoders and the MP4 container
// sit behind a process boundary, so a crash there ends one stream and nothing else.
#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace palladion::media {

// A child whose standard input is a pipe written from a thread of its own; its standard output is discarded and the
// tail of its standard error kept for diagnostics.
class ChildProcess {
public:
    // Starts `exe` (searched on PATH) with `args`. Null, with the reason in *error, if it cannot be started.
    static std::unique_ptr<ChildProcess> start(const std::string& exe, const std::vector<std::string>& args,
                                               std::string* error = nullptr);
    ~ChildProcess();  // closes the pipe and waits, if close() was not called
    ChildProcess(const ChildProcess&) = delete;
    ChildProcess& operator=(const ChildProcess&) = delete;

    // Queues bytes for the child's standard input. Blocks while `maxQueued` writes are waiting (back-pressure from a
    // slow child). False once the child has stopped reading (it exited or failed); the bytes are then dropped.
    bool write(std::vector<uint8_t> bytes);
    // The same, returning once the child's pipe has taken every byte of it (false: the child stopped reading first).
    // `bytes` is read in place, and not after the return.
    bool writeThrough(std::span<const uint8_t> bytes);
    // Writes what is queued, closes the pipe and waits for the child. True when every byte was written and it exited
    // with status 0.
    bool close();
    // What the child wrote to its standard error (the last few kilobytes), and how it ended.
    std::string diagnostics() const;
    static constexpr size_t maxQueued = 8;

private:
    struct Impl;
    explicit ChildProcess(std::unique_ptr<Impl>);
    std::unique_ptr<Impl> impl_;
};

// A child whose standard output is read here as it is written; its standard input is empty. The pipe holds it back while
// nothing is read, so its output takes no memory of ours.
class ChildReader {
public:
    static std::unique_ptr<ChildReader> start(const std::string& exe, const std::vector<std::string>& args,
                                              std::string* error = nullptr);
    ~ChildReader();  // ends the child, whatever it was doing
    ChildReader(const ChildReader&) = delete;
    ChildReader& operator=(const ChildReader&) = delete;

    // Fills `to`. False when the child's output ended before: diagnostics() then says how it did.
    bool read(std::span<uint8_t> to);
    std::string diagnostics() const;

private:
    struct Impl;
    explicit ChildReader(std::unique_ptr<Impl>);
    std::unique_ptr<Impl> impl_;
};

// Runs `exe` with `args` to completion; its standard output and standard error are returned.
struct RunResult {
    int status = -1;  // the exit status; -1 when it could not run or was killed
    std::string out, err;
};
RunResult run(const std::string& exe, const std::vector<std::string>& args);

// The dependency install's binary `name` ($PALLADION_INSTALL/bin, which tools/env sets): the pinned ffmpeg and ffprobe
// whatever else the host's PATH holds first (missing there: a spawn error, never another binary). Outside tools/env,
// `name` itself, found on PATH.
std::string pinnedTool(const std::string& name);

}  // namespace palladion::media
