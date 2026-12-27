#include "one_entry.h"

#include <algorithm>
#include <cstring>

#define SPV_ENABLE_UTILITY_CODE
#include <spirv/unified1/spirv.h>

namespace palladion::gpu {
namespace {

constexpr size_t kHeader = 5;

struct Word {  // an instruction
    size_t at = 0;
    uint32_t n = 0;
    SpvOp op = SpvOpNop;
};

struct Function {
    size_t first = 0, end = 0;  // among the instructions
    uint32_t id = 0;
    bool kept = false;
};

uint32_t resultAt(SpvOp op) {  // which word of it names what it makes; 0: it makes nothing that has a name
    bool result = false, type = false;
    SpvHasResultAndType(op, &result, &type);
    return result ? type ? 2 : 1 : 0;
}

bool tells(SpvOp op) {  // of something else, its first operand
    switch (op) {
        case SpvOpName: case SpvOpMemberName: case SpvOpDecorate: case SpvOpMemberDecorate: case SpvOpDecorateId:
        case SpvOpDecorateString: case SpvOpMemberDecorateString: case SpvOpExecutionMode: case SpvOpExecutionModeId:
        case SpvOpTypeForwardPointer: return true;
        default: return false;
    }
}

}  // namespace

std::vector<uint8_t> withEntries(std::span<const uint8_t> spirv, std::span<const std::string_view> entries) {
    std::vector<uint32_t> w(spirv.size() / 4);
    if (spirv.size() % 4 || w.size() <= kHeader) return {};
    std::memcpy(w.data(), spirv.data(), spirv.size());
    if (w[0] != SpvMagicNumber) return {};
    const uint32_t bound = w[3];

    std::vector<Word> all;
    std::vector<Function> functions;
    size_t head = 0;  // how many instructions stand before the first function
    for (size_t i = kHeader; i < w.size();) {
        const Word x{i, w[i] >> SpvWordCountShift, SpvOp(w[i] & SpvOpCodeMask)};
        if (!x.n || x.n > w.size() - i) return {};
        const uint32_t names = resultAt(x.op);
        if (names && (names >= x.n || w[i + names] >= bound)) return {};
        if (tells(x.op) && (x.n < 2 || w[i + 1] >= bound)) return {};
        if (x.op == SpvOpDecorationGroup || x.op == SpvOpGroupDecorate || x.op == SpvOpGroupMemberDecorate) return {};
        // A constant that is a kernel's size by its decoration alone: nothing of the kernel reads it.
        if (x.op == SpvOpDecorate && x.n > 3 && w[i + 2] == SpvDecorationBuiltIn && w[i + 3] == SpvBuiltInWorkgroupSize) return {};
        if (x.op == SpvOpFunction) {
            if (functions.empty()) head = all.size();
            functions.push_back({all.size(), 0, w[i + 2], false});
        }
        all.push_back(x);
        if (x.op == SpvOpFunctionEnd) {
            if (functions.empty()) return {};
            functions.back().end = all.size();
        }
        i += x.n;
    }
    if (functions.empty() || std::ranges::any_of(functions, [](const Function& f) { return !f.end; })) return {};

    std::vector<uint32_t> whose(bound, 0);  // the function of that name, from 1
    for (size_t k = 0; k < functions.size(); ++k) whose[functions[k].id] = uint32_t(k) + 1;
    std::vector<char> kept(all.size(), 0);
    std::vector<char> read(bound, 0), made(bound, 0);
    const auto reads = [&](const Word& x) {
        for (uint32_t k = 1; k < x.n; ++k)
            if (w[x.at + k] < bound) read[w[x.at + k]] = 1;
    };
    std::vector<uint32_t> next;
    const auto takes = [&](uint32_t id) {
        if (id < bound && whose[id] && !functions[whose[id] - 1].kept) functions[whose[id] - 1].kept = true, next.push_back(whose[id] - 1);
    };

    size_t found = 0;
    for (size_t k = 0; k < head; ++k) {
        if (all[k].op != SpvOpEntryPoint || all[k].n < 4) continue;
        const char* name = reinterpret_cast<const char*>(&w[all[k].at + 3]);
        const std::string_view is(name, strnlen(name, 4 * (all[k].n - 3)));
        if (std::ranges::find(entries, is) == entries.end()) continue;
        ++found, kept[k] = 1, reads(all[k]);
        takes(w[all[k].at + 2]);
    }
    if (found < entries.size()) return {};
    while (!next.empty()) {
        const Function f = functions[next.back()];
        next.pop_back();
        for (size_t k = f.first; k < f.end; ++k) {
            const Word& x = all[k];
            kept[k] = 1, reads(x);
            if (const uint32_t names = resultAt(x.op)) made[w[x.at + names]] = 1;
            if (x.op == SpvOpFunctionCall && x.n > 3) takes(w[x.at + 3]);
        }
    }

    // What stands before the functions, from the last on, since each is made of earlier ones; again for what is told of them and
    // for pointers named ahead of what they point to.
    for (bool more = true; more;) {
        more = false;
        for (size_t k = head; k-- > 0;) {
            const Word& x = all[k];
            if (kept[k] || x.op == SpvOpEntryPoint) continue;
            const uint32_t names = resultAt(x.op);
            if (tells(x.op) ? !made[w[x.at + 1]] : names && x.op != SpvOpExtInstImport && !read[w[x.at + names]]) continue;
            kept[k] = 1, more = true;
            if (names) made[w[x.at + names]] = 1;
            if (x.op != SpvOpName && x.op != SpvOpMemberName) reads(x);
        }
    }

    std::vector<uint32_t> out(w.begin(), w.begin() + kHeader);
    for (size_t k = 0; k < all.size(); ++k)
        if (kept[k]) out.insert(out.end(), w.begin() + ptrdiff_t(all[k].at), w.begin() + ptrdiff_t(all[k].at + all[k].n));
    std::vector<uint8_t> bytes(4 * out.size());
    std::memcpy(bytes.data(), out.data(), bytes.size());
    return bytes;
}

}  // namespace palladion::gpu
