// pld-measure: the `measure` job without the daemon (C1 K3.i), for the typesetting tool's
// provider (palladion.glyphs.structure.TypesetToolProvider, through palladion.client.tool).
//
//   pld-measure [--outlines] [--blobs DIR] < REQUEST
//
// REQUEST is one wire::MeasureRequest (cpp/daemon/ipc/schema/measure.fbs), as the Python
// client's encode_measure writes it. Each item is read, measured and answered by the job's own
// code (measure_input, refused_kind, measure_uncached, encode_reply), with no cache: the same
// library call, the same structure, the same outline signature and rectangle flag, written
// by the one function that writes an item's outline for the build (item_outline). Writes:
//
//   - the reply's length, 4 bytes little-endian, and the wire::MeasureReply;
//   - one JSON line {"faces": [...]}: per result, null when it has no structure, else per
//     item, in the structure's order, [glyph id or null, font or null] (the outline's
//     PldTsOutline.glyph and .font, which the reply does not carry); with --outlines, also
//     "outlines": per result, null or per item [the hex of its outline resource as item_outline
//     writes it (the bytes its signature hashes and its rectangle flag reads), its transform
//     a b c d e f], for evidence over a corpus.
//
// Exits 2, writing nothing to stdout, when the input is not a MeasureRequest; 1, naming why
// on stderr, when the job would fail: the library refuses the batch or returns a structure
// the job refuses, or a structured reply passes what one daemon message can carry (refused
// at the same item as the job refuses it, so the two never answer differently).
#include <unistd.h>

#include <charconv>
#include <cmath>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <exception>
#include <optional>
#include <string>
#include <vector>

#include "palladion/daemon/core/measure.h"
#include "palladion/daemon/ipc/wire.h"
#include "palladion_typeset.h"

namespace {

using namespace palladion::daemon;

bool read_all(int fd, std::vector<std::uint8_t>& out) {
  std::uint8_t buf[1 << 16];
  for (;;) {
    const ssize_t n = ::read(fd, buf, sizeof buf);
    if (n == 0) return true;
    if (n < 0) {
      if (errno == EINTR) continue;
      return false;
    }
    out.insert(out.end(), buf, buf + n);
  }
}

bool write_all(const void* data, std::size_t size) {
  const auto* p = static_cast<const std::uint8_t*>(data);
  while (size > 0) {
    const ssize_t n = ::write(STDOUT_FILENO, p, size);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) return false;
    p += n;
    size -= static_cast<std::size_t>(n);
  }
  return true;
}

void put_json_string(std::string& out, const std::string& s) {
  out += '"';
  for (const char c : s) {
    const auto u = static_cast<unsigned char>(c);
    if (c == '"' || c == '\\') {
      out += '\\';
      out += c;
    } else if (u < 0x20) {
      char esc[8];
      std::snprintf(esc, sizeof esc, "\\u%04x", u);
      out += esc;
    } else {
      out += c;
    }
  }
  out += '"';
}

// `v` in the fewest digits that read back as `v` (a float32 widened, so exact in a double).
std::string shortest(double v) {
  if (!std::isfinite(v)) return "null";
  char buf[32];
  const auto [end, ec] = std::to_chars(buf, buf + sizeof buf, v);
  return ec == std::errc() ? std::string(buf, end) : std::string("null");
}

std::string faces_line(const std::vector<std::optional<std::vector<ItemFace>>>& faces, bool outlines) {
  std::string out = "{\"faces\": [";
  for (std::size_t i = 0; i < faces.size(); ++i) {
    if (i) out += ", ";
    if (!faces[i]) {
      out += "null";
      continue;
    }
    out += '[';
    for (std::size_t k = 0; k < faces[i]->size(); ++k) {
      const ItemFace& f = (*faces[i])[k];
      if (k) out += ", ";
      out += '[';
      out += f.glyph == PLD_TS_NONE ? std::string("null") : std::to_string(f.glyph);
      out += ", ";
      if (f.font.empty()) {
        out += "null";
      } else {
        put_json_string(out, f.font);
      }
      out += ']';
    }
    out += ']';
  }
  out += ']';
  if (outlines) {
    static constexpr char kHex[] = "0123456789abcdef";
    out += ", \"outlines\": [";
    for (std::size_t i = 0; i < faces.size(); ++i) {
      if (i) out += ", ";
      if (!faces[i]) {
        out += "null";
        continue;
      }
      out += '[';
      for (std::size_t k = 0; k < faces[i]->size(); ++k) {
        if (k) out += ", ";
        const ItemFace& f = (*faces[i])[k];
        out += "[\"";
        for (const std::uint8_t b : f.outline) {
          out += kHex[b >> 4];
          out += kHex[b & 15];
        }
        out += "\", [";
        for (std::size_t j = 0; j < f.transform.size(); ++j) {
          if (j) out += ", ";
          out += shortest(double(f.transform[j]));
        }
        out += "]]";
      }
      out += ']';
    }
    out += ']';
  }
  out += "}\n";
  return out;
}

}  // namespace

int main(int argc, char** argv) {
  if (const std::string why = palladion::daemon::typeset_abi_mismatch(); !why.empty()) {
    std::fprintf(stderr, "pld-measure: %s\n", why.c_str());
    return 1;
  }
  bool outlines = false;
  std::filesystem::path blobs;  // the store with the font files the request names
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--outlines") == 0) {
      outlines = true;
    } else if (std::strcmp(argv[i], "--blobs") == 0 && i + 1 < argc) {
      blobs = argv[++i];
    } else {
      std::fprintf(stderr, "usage: pld-measure [--outlines] [--blobs DIR] < MeasureRequest\n");
      return 2;
    }
  }
  std::vector<std::uint8_t> request;
  if (!read_all(STDIN_FILENO, request)) {
    std::fprintf(stderr, "pld-measure: cannot read the request: %s\n", std::strerror(errno));
    return 2;
  }
  if (!ipc::verify_root<wire::MeasureRequest>(request)) {
    std::fprintf(stderr, "pld-measure: stdin is not a MeasureRequest\n");
    return 2;
  }
  const auto* root = flatbuffers::GetRoot<wire::MeasureRequest>(request.data());
  const std::size_t n = root->items() ? root->items()->size() : 0;
  try {
    // Every item the job would measure goes into one library call; an item of a kind the
    // job does not take is answered as the job answers it, without the library.
    std::vector<MeasureValue> values(n);
    std::vector<std::optional<std::vector<ItemFace>>> faces(n);
    std::vector<MeasureInput> batch;
    std::vector<std::size_t> at;
    bool structured = false;
    for (std::size_t i = 0; i < n; ++i) {
      const MeasureInput in = measure_input(*root->items()->Get(i));
      structured = structured || in.structure;
      std::optional<MeasureValue> refused = refused_kind(in);
      if (!refused) refused = refused_font(in, blobs);
      if (refused) {
        values[i] = std::move(*refused);
      } else {
        batch.push_back(in);
        at.push_back(i);
      }
    }
    std::vector<std::vector<ItemFace>> measured_faces;
    std::vector<MeasureValue> measured = measure_uncached(batch, &measured_faces, outlines);
    for (std::size_t k = 0; k < at.size(); ++k) {
      if (measured[k].structure) faces[at[k]] = std::move(measured_faces[k]);
      values[at[k]] = std::move(measured[k]);
    }
    const std::vector<std::uint8_t> reply = encode_reply(values, structured);
    const std::uint32_t size = static_cast<std::uint32_t>(reply.size());
    const std::uint8_t prefix[4] = {static_cast<std::uint8_t>(size), static_cast<std::uint8_t>(size >> 8),
                                    static_cast<std::uint8_t>(size >> 16), static_cast<std::uint8_t>(size >> 24)};
    const std::string line = faces_line(faces, outlines);
    if (!write_all(prefix, sizeof prefix) || !write_all(reply.data(), reply.size()) ||
        !write_all(line.data(), line.size())) {
      std::fprintf(stderr, "pld-measure: cannot write the reply: %s\n", std::strerror(errno));
      return 1;
    }
  } catch (const std::exception& e) {
    std::fprintf(stderr, "pld-measure: %s\n", e.what());
    return 1;
  }
  return 0;
}
