// What every command does with a job's request and reply: the payload's bytes, the reply verified,
// its diagnostics printed, a string as JSON.
#pragma once

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include <flatbuffers/flatbuffers.h>

#include "json.h"
#include "palladion/daemon/cli/client.h"
#include "palladion/daemon/jobs/wire/jobs_generated.h"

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

// The outcome's diagnostics, printed as file:line: severity CODE: message (fix); true when ok.
inline bool print_outcome(const W::Outcome* o) {
  if (o && o->diagnostics())
    for (const auto* d : *o->diagnostics()) {
      std::string error;
      auto v = json::parse(d->string_view(), error);
      if (!v) {
        std::fprintf(stderr, "%s\n", d->c_str());
        continue;
      }
      auto str = [&](const char* k) { const auto* x = v->get(k); return x ? x->text : std::string(); };
      const auto* line = v->get("line");
      std::string where = str("file").empty() ? "" : str("file") + ":" + (line ? line->text : "0") + ": ";
      std::fprintf(stderr, "%s%s %s: %s%s\n", where.c_str(), str("severity").c_str(), str("code").c_str(),
                   str("message").c_str(), str("fix").empty() ? "" : (" (" + str("fix") + ")").c_str());
    }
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
