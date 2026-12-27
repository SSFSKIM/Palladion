// A package shader's compiled code, read by the engine (C12 N6, the checker's parts 2 and 3): what it may do is held to a
// list, and it is run here on numbers of our choosing before a GPU sees it. Both read the SPIR-V that is shipped, with
// the lines it was compiled from, so what is wrong is told at the author's line, and one reference stands for both
// backends without a compiler for this processor.
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace palladion::shaderc {

struct Place {
  std::string file;  // without its directory
  std::uint32_t line = 0;
};
struct Fault {
  Place at;  // no line: nothing of the author's led there
  std::string what;
};

struct Type {
  enum Kind : std::uint8_t { None, Void, Bool, Int, Float, Vector, Matrix, Array, RuntimeArray, Struct, Pointer, Function, Image, Sampler, SampledImage };
  Kind kind = None;
  bool is_signed = false;
  std::uint32_t width = 0;    // of a number, in bits
  std::uint32_t of = 0;       // the type of an element, a column, what a pointer points to, or a texel's component
  std::uint32_t count = 0;    // elements, columns
  std::uint32_t storage = 0;  // a pointer's class
  std::uint32_t leaves = 0;   // the scalars it is made of, one after another; a matrix's by column
  std::vector<std::uint32_t> members;
};

struct Instruction {
  std::uint16_t op = 0;
  std::uint32_t type = 0, result = 0;  // 0: none
  std::uint32_t at = 0, count = 0;     // its other operands, in the module's words
  std::uint32_t file = 0, line = 0;    // the id of the file's name; 0 and 0 where the compiler gave none
};

/// One module of SPIR-V taken apart. Everything an id names is looked up by the id.
struct Module {
  std::vector<std::uint32_t> words;
  std::vector<Instruction> instructions;
  std::vector<Type> types;
  std::vector<std::vector<std::uint32_t>> constants;  // a constant's leaves; empty for what is none
  std::vector<std::string> names, strings;
  std::vector<std::uint32_t> type_of;  // of a result
  std::vector<std::int64_t> where;     // the instruction whose result it is, or -1
  std::vector<std::vector<std::array<std::uint32_t, 2>>> decorations;  // {decoration, its first operand}
  std::uint32_t entry = 0;             // the function an entry point names
  std::array<std::uint32_t, 3> group{1, 1, 1};
  std::uint32_t standard = 0;          // the import of GLSL.std.450

  std::span<const std::uint32_t> operands(const Instruction& i) const { return {words.data() + i.at, i.count}; }
};

/// Null with `error` where the words are no module this reads: a number of another width than 32 bits is refused by name.
/// `far`: a kernel that reads its values through an address, which only shipped() takes.
std::optional<Module> parse(std::span<const std::uint32_t> words, Fault& error, bool far = false);

/// What the wrapper hands a shader: which leaves of the pushed block are the handles of textures and samplers, and which
/// of the module's files are the engine's own, whose lines mean nothing to an author.
struct Given {
  std::uint32_t handles_from = 0, handles_to = 0;
  std::vector<std::string> engine_files;  // beside the wrapper made for the shader
  /// A leaf of the pushed block that is a number of this kind between these, whatever the scene gives.
  struct Held {
    std::uint32_t leaf = 0;
    Type::Kind kind = Type::Float;
    bool is_signed = false;
    double low = 0, high = 0;
  };
  std::vector<Held> held;
  /// What it runs once for is a call that gives rows, each number of which it writes for itself: what it takes is told of a call and not of a
  /// pixel, and a run keeps all that it writes (Outcome::writes).
  bool call = false;
  static constexpr double kMostExtent = 32768;  // of a texture or a picture on any device, in texels

  bool is_engines(const std::string& file) const {
    return file.empty() || file.ends_with("pld_wrapper.slang") || file.ends_with("pld_formulas.slang") || std::find(engine_files.begin(), engine_files.end(), file) != engine_files.end();
  }
};

/// Part 2: every fault the module holds, each once. It reads its pushed block, and textures and samplers through the
/// handles there; nothing else that differs from one place it runs to another, nothing of a neighbouring pixel, no memory
/// it shares, no bits of a handle, and nothing that it returns, branches by or finds its way with is made of a value that no
/// path set. One that some path left unset is found by the run (part 3), at a pixel.
std::vector<Fault> scan(const Module& module, const Given& given);

/// Which leaves of its pushed block a module reads to any purpose, by any way it may take; of one that scan() found nothing in.
std::vector<bool> pushed_leaves_read(const Module& module, const Given& given);

/// Whether an output that a call writes at the second coordinate `at` is ever anything but 0 or a value never set, for all that the code
/// says: an author who begins a row with `{}` says nothing of it.
bool says(const Module& module, const Given& given, std::uint32_t at);

/// Whether an author's own lines draw by where a surface's point lies (MaterialPoint's own, position, uv, uv2, color and value, and a
/// Matter's place): only by that does a line come out that is thinner than a pixel. No where they do no more than hand it, moved and scaled,
/// to the kit's noise or to a picture that is read as wide as the pixel, which fade by themselves. Of a module that no step has shortened.
bool draws_by_place(const Module& plain, const Given& given);

/// What one pixel or texel can take at most, each loop going round as often as its text allows. Every loop has to be counted
/// by a step in one direction towards a limit with a greatest value, whatever the shader is given and reads: such a shader
/// ends. Of a module that scan() found nothing in.
struct Work {
  /// A loop's most rounds, and one pixel's operations above which its author is advised, and above which it is refused.
  /// Measured (cpp/render/package/tests/shader_cost.cpp): at 1920 x 1080 the first is a sixth of a second a frame on an L4
  /// and a second on an M2 Pro, which draws no wider a frame than 3840 with it; the second is minutes.
  static constexpr double kMostRounds = 1 << 20, kAdvised = 1.3e6, kMost = 1e9;
  static constexpr double kReadAsOperations = 50;
  /// The same of a call that gives rows, which is one thread: what it does it does one after another, at about 1e9 a second, whatever else
  /// the card does beside it.
  static constexpr double kAdvisedCall = 1e7, kMostCall = 1e8, kWriteAsOperations = 24;

  std::uint64_t operations = 0;  // on one number, in additions
  std::uint64_t reads = 0;       // of a texel, or of the few a sampler joins
  std::vector<Fault> faults, advice;
};
Work work(const Module& module, const Given& given);

/// The words to ship: without names, lines and files, and with no product and sum contracted into one rounding.
/// `differ`: one dispatch runs it with other textures and samplers from one thread to the next, as a material's kernel does,
/// which shades surfaces of many values at once. A device has to be told where one is used (NonUniform), and an author's
/// own Load or SampleGrad does not say it.
std::vector<std::uint32_t> shipped(const Module& module, bool differ = false);

/// A texture of a run. `texel` gives four components' bits, within the size of `level`.
struct RunTexture {
  std::uint32_t width = 0, height = 0, levels = 1;
  std::function<std::array<std::uint32_t, 4>(std::uint32_t level, std::uint32_t x, std::uint32_t y)> texel;
  bool single = false;  // a table of floats of 32 bits, whose means not every GPU takes
};
struct RunSampler {
  bool smooth = true;
  std::uint8_t wrap_u = 0, wrap_v = 0;  // clamp, repeat, mirror
};
struct RunResource {
  std::optional<RunTexture> texture;
  RunSampler sampler;
};

struct Outcome {
  /// One of a call that gives rows.
  struct Write {
    std::array<std::uint32_t, 2> at{};
    std::array<std::uint32_t, 4> bits{};
    std::uint32_t instruction = 0;  // Runner::place
  };
  std::vector<Write> writes;  // in order, where Given::call; such a run ends at the first number that is none
  bool stored = false;
  std::array<std::uint32_t, 2> at{};      // the texel written
  std::array<std::uint32_t, 4> bits{};
  std::uint64_t steps = 0;                // instructions run
  std::optional<Fault> fault;             // it ended there, and stored nothing
  std::array<std::optional<Fault>, 4> odd;  // of a component that is no finite number, what made it so
};

/// Part 3: the module's entry point, run one invocation at a time as the standard has it, each number a float or an integer
/// of 32 bits. A result the standard leaves open is a fault, as two devices need not agree on it.
class Runner {
 public:
  Runner(const Module& module, const Given& given);
  /// `push`: the pushed block's leaves, where a handle's first word is an index into `resources`. A texture's texels may
  /// come from another run of this same one, and what they throw goes through.
  Outcome run(std::span<const std::uint32_t> push, std::array<std::uint32_t, 3> thread, std::span<const RunResource> resources, std::uint64_t most_steps) {
    return within(++most_steps, push, thread, resources);
  }
  /// The same out of an allowance that it shares with what it reads: each step takes one off `left` as it is run, and the one that
  /// takes the last doesn't.
  Outcome within(std::uint64_t& left, std::span<const std::uint32_t> push, std::array<std::uint32_t, 3> thread, std::span<const RunResource> resources);
  /// The author's line that an instruction stands in or follows.
  Place place(std::uint32_t instruction) const { return fault_at(instruction, {}).at; }

 private:
  struct Leaf {
    std::uint32_t v = 0;
    // Of what is no finite number, the instruction that made it, plus 1. With kUnset, a value that was never set, or was made
    // of one: the instruction that first computed with it, plus 1, or 0.
    std::uint32_t from = 0;
  };
  static constexpr std::uint32_t kUnset = 0x80000000u;
  struct Stop {
    std::string what;
    std::uint32_t from;  // as Leaf's, where another instruction than the last is the cause; else 0
  };
  friend struct RunnerOps;

  Fault fault_at(std::uint32_t instruction, std::string what) const;

  const Module& m_;
  std::vector<bool> engines_;  // by the id of a file's name
  const bool call_;            // Given's
  std::vector<std::uint32_t> reg_;        // by id, where its leaves lie
  std::vector<std::uint32_t> memory_of_;  // by a variable's id, likewise in memory
  std::vector<std::uint32_t> function_;   // by id, a function's first instruction
  std::vector<Leaf> first_regs_, regs_, first_memory_, memory_;
  std::vector<std::uint32_t> authors_;    // by instruction, the last one of the author's at or before it, plus 1
};

}  // namespace palladion::shaderc
