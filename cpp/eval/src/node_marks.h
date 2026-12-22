// Marks over an expression graph's nodes for one walk of the part some roots reach. The table is as
// long as the graph and is the thread's, reused by its next walk: a walk costs the nodes it marks,
// not the graph's length. (A package's graph holds the whole video's expressions, and creating an
// evaluator walks it once per expression, so a table made per walk costs the square of its length.)
#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace palladion::eval {

class NodeMarks {
 public:
  /// Over nodes 0 .. size - 1, none marked.
  explicit NodeMarks(std::size_t size);
  ~NodeMarks();
  NodeMarks(const NodeMarks&) = delete;
  NodeMarks& operator=(const NodeMarks&) = delete;

  /// Marks `x`; whether it was not marked before.
  bool mark(std::uint32_t x) {
    Slot& s = table_->slots[x];
    if (s.walk == table_->walk) return false;
    s.walk = table_->walk;
    return true;
  }
  /// The value kept with marked node `x`, set by the caller before it is read.
  std::uint32_t& value(std::uint32_t x) { return table_->slots[x].value; }

  /// Slots this thread has made or cleared, for tests: what its walks cost beyond the nodes they mark.
  static std::uint64_t slots_cleared();

 private:
  struct Slot {
    std::uint32_t walk = 0;  // the walk that marked it last
    std::uint32_t value = 0;
  };
  struct Table {
    std::vector<Slot> slots;
    std::uint32_t walk = 0;
  };
  static std::vector<std::unique_ptr<Table>>& free_tables();  // the thread's: one per depth of nested walks
  std::unique_ptr<Table> table_;
};

}  // namespace palladion::eval
