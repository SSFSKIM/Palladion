// What every command does with a job's request and reply: the payload's bytes, the reply verified,
// its diagnostics printed, a string as JSON.
#pragma once

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include <flatbuffers/flatbuffers.h>

#include "palladion/daemon/cli/client.h"
#include "palladion/daemon/jobs/wire/jobs_generated.h"
#include "said.h"

namespace palladion::daemon::cli::io {

namespace W = palladion::daemon::jobs::wire;

inline std::string escape(const std::string& s) {
  std::string o = "\"";
  for (char c : s) {
    if (c == '"' || c == '\\') o += '\\', o += c;
    else if (static_cast<unsigned char>(c) < 0x20) {
      char b[8];
      std::snprintf(b, sizeof b, "\\u%04x", c);
      o += b;
    } else o += c;
  }
  return o + "\"";
}

// The outcome's diagnostics, printed (said.h); true when ok.
inline bool print_outcome(const W::Outcome* o) {
  std::vector<std::string> all;
  if (o && o->diagnostics())
    for (const auto* d : *o->diagnostics()) all.push_back(d->str());
  for (const std::string& line : lines_of(all)) std::fprintf(stderr, "%s\n", line.c_str());
  return o && o->ok();
}

template <class T>
const T* reply_as(const Reply& r) {
  flatbuffers::Verifier v(r.payload.data(), r.payload.size());
  if (!v.VerifyBuffer<T>(nullptr)) throw DaemonError("the daemon's reply does not verify");
  return flatbuffers::GetRoot<T>(r.payload.data());
}
// The reply must outlive the table read from it.
template <class T>
const T* reply_as(const Reply&&) = delete;

inline std::vector<std::uint8_t> bytes(flatbuffers::FlatBufferBuilder& b) {
  return {b.GetBufferPointer(), b.GetBufferPointer() + b.GetSize()};
}

}  // namespace palladion::daemon::cli::io
