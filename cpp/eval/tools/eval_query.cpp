// Interim build-only bridge. Delete when the Python bake runs through
// session.build (V1 integration). No daemon job; one published .pldn per
// process. Each input line is
//   CALL_ID FRAME READ_HEX TAG [SELECTOR_HEX]
// with a whitespace-free call id (a change opens a new call), decimal frame,
// jobs.fbs's 15-byte record and build_query.h's selector (including any
// recursively recorded producing cuts, v2 track indices; "-" = present but empty). One flushed line per turn: ok <16 hex digits of the double's u64
// bits>, or error <code> <reason>. A refusal doesn't end the batch.
#include <bit>
#include <charconv>
#include <iomanip>
#include <iostream>
#include <sstream>

#include "palladion/eval/build_query.h"

namespace {
using namespace palladion;

std::optional<std::vector<std::uint8_t>> hex(std::string_view s) {
  if (s == "-") return std::vector<std::uint8_t>{};
  if (s.size() % 2) return {};
  std::vector<std::uint8_t> out(s.size() / 2);
  for (auto& byte : out) {
    const auto x = std::from_chars(s.data(), s.data() + 2, byte, 16);
    if (x.ec != std::errc{} || x.ptr != s.data() + 2) return {};
    s.remove_prefix(2);
  }
  return out;
}

void error(std::string_view code, std::string message) {
  for (char& c : message)
    if (c == '\n' || c == '\r') c = ' ';
  std::cout << "error " << code << " " << message << std::endl;
}
}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: pld-eval-query <package.pldn>\n";
    return 2;
  }
  std::string why;
  auto bytes = ir::read_file(argv[1], why);
  ir::Diagnostics d;
  auto pkg = bytes ? ir::parse_container(*bytes, ir::Verify::Full, d) : std::nullopt;
  if (pkg && !pkg->built()) {
    std::cerr << "PACKAGE_INVALID: expected a built package, not the builder wire\n";
    return 1;
  }
  auto evaluator = pkg ? eval::SceneEvaluator::create(*pkg, d) : std::nullopt;
  if (!evaluator) {
    std::cerr << "PACKAGE_INVALID: " << (d.items().empty() ? why : d.items().front().message) << '\n';
    return 1;
  }
  eval::BuildQueries queries(*evaluator);
  std::string call, line;
  std::int64_t frame = -1;
  while (std::getline(std::cin, line)) {
    std::istringstream in(line);
    std::string id, read, tag, cut, extra;
    std::int64_t k;
    if (!(in >> id >> k >> read >> tag) || ((in >> cut) && (in >> extra))) {
      error("STEP_REPLY_INVALID", "expected CALL_ID FRAME READ_HEX TAG [SELECTOR_HEX]");
      continue;
    }
    if (id != call) {
      queries.open_call();
      call = id;
      frame = k;
    }
    if (frame != k) {
      error("STEP_REPLY_INVALID", "frame changed within a call");
      continue;
    }
    const auto record = hex(read);
    if (!record) {
      error("STEP_READ_INVALID", "expected hex bytes");
      continue;
    }
    const auto key = eval::decode_read(*record, *pkg->package()->composition());
    if (auto invalid = std::get_if<std::string>(&key)) {
      error("STEP_READ_INVALID", *invalid);
      continue;
    }
    const auto selector = cut.empty() ? std::nullopt : hex(cut);
    if (!cut.empty() && !selector) {
      error("BAKE_ANIMATED_READ", "expected selector hex bytes");
      continue;
    }
    ir::Diagnostics diag;
    const auto v = queries.query(k, std::get<eval::ReadKey>(key), tag, selector, diag);
    if (!v) {
      error(diag.items().front().code->code, diag.items().front().message);
      continue;
    }
    std::cout << "ok " << std::hex << std::setfill('0') << std::setw(16) << std::bit_cast<std::uint64_t>(*v)
              << std::endl;
  }
}
