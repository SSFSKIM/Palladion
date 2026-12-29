// `_palladion_expr`: what `palladion.expr.Expr` is made of, in C++ (python/palladion/expr/_nodes.py has the same in Python,
// and says what each part means). A scene's build makes hundreds of thousands of nodes, most of them ones it has already.
//
//   Node                   the base class of Expr: an immutable node, the same object for the same key, and the
//                          arithmetic and comparison operators on numbers and nodes
//   Graph                  the base class of palladion.expr.Graph: nodes numbered, operands first, and handed to the
//                          compiled wire writer (cpp/pywire) as records
//   const, lift, f64, boolean, unary, binary, compare    the module's functions of those names
//   pairwise, folded, reads_in    whole lists of numbers and nodes at once
//   packed                 a list of numbers, or of rows of them, as bytes
//   evaluated              a list of numbers and constant expressions as floats
//   setup(cls, ops, types, slow_lift, slow_operator)    called once, with the class Expr
//   made_beside            SHA-256 of the _nodes.py this was built beside
//
// The intern table holds no reference: a node leaves it as it dies, as from a WeakValueDictionary.
#define PY_SSIZE_T_CLEAN
#include <Python.h>
// Python.h comes first, as its documentation asks.
#include <structmember.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <new>
#include <utility>
#include <vector>

#include "palladion/eval/trig.h"
#include "palladion/pywire/expr_record.h"

namespace {

struct Node {
  PyObject_HEAD
  PyObject *op, *type, *args, *value, *index, *owner, *has_time, *has_param, *has_loop;
  PyObject* weakrefs;
  std::uint64_t hash;   // of the key, never 0; 0 for a node that is not in the table
  std::uint64_t bits;   // of the value
  std::uint64_t walked;  // the last walk (`reads_in`) that came by
  long long number;     // the index
  double result;        // of a constant expression `evaluated` has met
  bool known;           // whether it has
  int code, kind;       // the op, the type
  struct State* state;  // the copy of the module it is of
};
Node* node(PyObject* o) { return reinterpret_cast<Node*>(o); }

struct Ops {
  int Const, Param, Time, Read, Sampled, Column, Field, ScaleColor, LoopIndex, LoopState, Loop, Add, Sub, Mul, Div, Pow, Neg, Abs, Lt, Le, Eq, Not;
};
struct Types {
  int F64, Bool;
};
/// The operations `evaluated` does itself; the rest it asks Python for.
#define PLD_RULES(X) \
  X(Const) X(Add) X(Sub) X(Mul) X(Div) X(Neg) X(Pow) X(Sin) X(Cos) X(Tan) X(Asin) X(Acos) X(Atan) X(Atan2) X(Sinh) X(Cosh) \
  X(Tanh) X(Exp) X(Log) X(Sqrt) X(Abs) X(Floor) X(Ceil) X(Min) X(Max) X(Lt) X(Le) X(Eq) X(Not) X(And) X(Or) X(Select) X(Mod)
enum class Rule : unsigned char {
  Asked,
#define PLD_RULE(NAME) NAME,
  PLD_RULES(PLD_RULE)
#undef PLD_RULE
};

// ------------------------------------------------------------------ the intern table

/// Open addressing with linear probing over borrowed pointers; `changes` tells a search that ran Python that the table
/// it was reading is another one now.
class Table {
 public:
  std::uint64_t changes = 0;

  std::size_t start(std::uint64_t hash) const { return hash & (slots_.size() - 1); }
  std::size_t next(std::size_t i) const { return (i + 1) & (slots_.size() - 1); }
  Node* at(std::size_t i) const { return slots_[i]; }
  bool empty() const { return slots_.empty(); }

  void insert(Node* n) {
    if ((used_ + 1) * 2 > slots_.size()) {
      std::vector<Node*> old(slots_.empty() ? 1024 : slots_.size() * 2, nullptr);
      old.swap(slots_);
      for (Node* o : old)
        if (o) put(o);
    }
    put(n);
    ++used_;
    ++changes;
  }

  void remove(Node* n) {
    std::size_t i = start(n->hash);
    while (slots_[i] != n) i = next(i);  // it is there: only a node in the table has a hash
    n->hash = 0;
    --used_;
    ++changes;
    slots_[i] = nullptr;
    for (std::size_t j = next(i); slots_[j]; j = next(j)) {  // close the gap for the entries that probed past it
      const std::size_t home = start(slots_[j]->hash);
      if (i <= j ? (home <= i || home > j) : (home <= i && home > j)) {
        slots_[i] = slots_[j];
        slots_[j] = nullptr;
        i = j;
      }
    }
  }

 private:
  void put(Node* n) {
    std::size_t i = start(n->hash);
    while (slots_[i]) i = next(i);
    slots_[i] = n;
  }
  std::vector<Node*> slots_;
  std::size_t used_ = 0;
};

/// One import of the module: a process that imports `palladion.expr` a second time (a script that puts another checkout
/// first on its path) has a second one, with a class and a table of its own. The module holds it, and every node does: a
/// collection may free them in any order.
struct State {
  std::size_t held = 1;
  Table table;
  std::uint64_t walks = 0;
  PyTypeObject* node_type = nullptr;
  PyObject* no_args = nullptr;
  PyObject* zero = nullptr;  // 0.0
  // What setup() gives.
  PyTypeObject* expr_class = nullptr;
  PyObject *slow_lift = nullptr, *slow_operator = nullptr;
  Ops op{};
  Types type_of{};
  std::array<Rule, 256> rule{};  // by op
};
extern PyModuleDef module;
State& state_of(PyObject* m) { return **static_cast<State**>(PyModule_GetState(m)); }
void release(State* s) {
  if (--s->held == 0) delete s;
}

std::uint64_t mix(std::uint64_t h, std::uint64_t v) {
  h = (h ^ v) * 0x9E3779B97F4A7C15ull;
  return h ^ (h >> 29);
}

/// Objects a search has found unequal to its own, held so that none of them is freed and another put in its place.
struct Unequal {
  std::vector<PyObject*> all;
  ~Unequal() {
    for (PyObject* o : all) Py_DECREF(o);
  }
  bool has(PyObject* o) const { return std::ranges::find(all, o) != all.end(); }
};

PyObject* flag(bool v) { return Py_NewRef(v ? Py_True : Py_False); }

/// The node of this key: the one there is, or a new one of `cls`. Takes the reference to `args`, a tuple of nodes.
PyObject* intern(State& s, PyTypeObject* cls, int code, int kind, PyObject* args, double value, long long index, PyObject* owner) {
  if (!s.expr_class) {  // before setup(), or once a collection has taken the module apart
    Py_DECREF(args);
    PyErr_SetString(PyExc_RuntimeError, "these expression nodes have no class Expr: setup() was not called");
    return nullptr;
  }
  const std::uint64_t bits = std::bit_cast<std::uint64_t>(value);
  const Py_ssize_t n = PyTuple_GET_SIZE(args);
  // Arguments are keyed by identity, and so is the owner of a loop's leaves, the loop; a read's target and a sampled
  // table by equality.
  const bool leaf_of_loop = code == s.op.LoopIndex || code == s.op.LoopState;
  std::uint64_t h = mix(mix(mix(std::uint64_t(code) * 64 + std::uint64_t(kind), std::uint64_t(index)), bits), std::uint64_t(n));
  for (Py_ssize_t i = 0; i < n; ++i) h = mix(h, std::uint64_t(reinterpret_cast<std::uintptr_t>(PyTuple_GET_ITEM(args, i))));
  if (owner != Py_None) {
    const Py_hash_t of = leaf_of_loop ? Py_hash_t(reinterpret_cast<std::uintptr_t>(owner)) : PyObject_Hash(owner);
    if (of == -1 && PyErr_Occurred()) {
      Py_DECREF(args);
      return nullptr;
    }
    h = mix(h, std::uint64_t(of));
  }
  if (h == 0) h = 1;

  Unequal unequal;
search:
  if (!s.table.empty()) {
    for (std::size_t at = s.table.start(h); Node* e = s.table.at(at); at = s.table.next(at)) {
      if (e->hash != h || e->code != code || e->kind != kind || e->number != index || e->bits != bits) continue;
      if (Py_REFCNT(e) == 0 || PyTuple_GET_SIZE(e->args) != n) continue;  // 0: being destroyed
      Py_ssize_t i = 0;
      while (i < n && PyTuple_GET_ITEM(e->args, i) == PyTuple_GET_ITEM(args, i)) ++i;
      if (i < n) continue;
      if (e->owner != owner) {
        if (leaf_of_loop || owner == Py_None || e->owner == Py_None) continue;
        if (unequal.has(e->owner)) continue;
        const std::uint64_t before = s.table.changes;  // __eq__ is Python: it may make nodes, or end them
        Py_INCREF(e);
        const int same = PyObject_RichCompareBool(e->owner, owner, Py_EQ);
        if (same > 0) {
          Py_DECREF(args);
          return reinterpret_cast<PyObject*>(e);
        }
        if (same == 0) unequal.all.push_back(Py_NewRef(e->owner));
        Py_DECREF(e);
        if (same < 0) {
          Py_DECREF(args);
          return nullptr;
        }
        if (s.table.changes != before) goto search;
        continue;
      }
      Py_DECREF(args);
      return Py_NewRef(reinterpret_cast<PyObject*>(e));
    }
  }

  PyObject* made = cls->tp_alloc(cls, 0);  // zeroed; a collection may run here, and take nodes from the table
  if (!made) {
    Py_DECREF(args);
    return nullptr;
  }
  Node* e = node(made);
  e->state = &s;
  ++s.held;
  e->args = args;
  e->code = code, e->kind = kind, e->number = index, e->bits = bits;
  e->op = PyLong_FromLong(code);
  e->type = PyLong_FromLong(kind);
  e->value = PyFloat_FromDouble(value);
  e->index = PyLong_FromLongLong(index);
  e->owner = Py_NewRef(owner);
  bool time = code == s.op.Time || code == s.op.Read || code == s.op.Column, param = code == s.op.Param, loop = leaf_of_loop;
  // A Loop binds its updates' leaves; its initial values belong to the enclosing body.
  const Py_ssize_t outside = leaf_of_loop ? 0 : code == s.op.Loop ? n / 2 : n;
  for (Py_ssize_t i = 0; i < n; ++i) {
    const Node* a = node(PyTuple_GET_ITEM(args, i));
    time = time || a->has_time == Py_True;
    param = param || a->has_param == Py_True;
    loop = loop || (i < outside && a->has_loop == Py_True);
  }
  e->has_time = flag(time), e->has_param = flag(param), e->has_loop = flag(loop);
  if (!e->op || !e->type || !e->value || !e->index) {
    Py_DECREF(made);
    return nullptr;
  }
  e->hash = h;
  try {
    s.table.insert(e);
  } catch (const std::bad_alloc&) {
    e->hash = 0;
    Py_DECREF(made);
    return PyErr_NoMemory();
  }
  return made;
}

// ------------------------------------------------------------------ the module's functions

PyObject* make_const(State& s, double v, int kind) {
  if (!s.no_args) return PyErr_Format(PyExc_RuntimeError, "these expression nodes are being taken apart");
  return intern(s, s.expr_class, s.op.Const, kind, Py_NewRef(s.no_args), v, 0, Py_None);
}

bool is_node(const State& s, PyObject* o) { return s.node_type && PyObject_TypeCheck(o, s.node_type); }

/// What Python's own code gave, which must be a node of this module (a reload may have given that code another).
PyObject* checked_node(const State& s, PyObject* e) {
  if (!e || is_node(s, e)) return e;
  PyErr_Format(PyExc_TypeError, "%.200s is not an expression of this palladion.expr", Py_TYPE(e)->tp_name);
  Py_DECREF(e);
  return nullptr;
}

/// float(v), for a float: a subclass says itself what it is.
bool real(PyObject* v, double& out) {
  if (PyFloat_CheckExact(v)) {
    out = PyFloat_AS_DOUBLE(v);
    return true;
  }
  PyObject* f = PyNumber_Float(v);
  if (!f) return false;
  out = PyFloat_AS_DOUBLE(f);
  Py_DECREF(f);
  return true;
}

/// lift(): Python's own numbers here, everything else (numpy's, arrays, refusals) in Python.
PyObject* lifted(State& s, PyObject* v) {
  if (is_node(s, v)) return Py_NewRef(v);
  double d = 0;
  if (PyFloat_Check(v)) return real(v, d) ? make_const(s, d, s.type_of.F64) : nullptr;
  if (PyBool_Check(v)) return make_const(s, v == Py_True ? 1.0 : 0.0, s.type_of.Bool);
  if (PyLong_CheckExact(v)) {
    d = PyLong_AsDouble(v);
    if (d == -1.0 && PyErr_Occurred()) return nullptr;
    return make_const(s, d, s.type_of.F64);
  }
  if (!s.slow_lift) return make_const(s, 0, 0);  // refuses
  return checked_node(s, PyObject_CallOneArg(s.slow_lift, v));
}

PyObject* of_kind(State& s, PyObject* v, int kind, const char* refusal) {
  PyObject* e = lifted(s, v);
  if (!e || node(e)->kind == kind) return e;
  PyErr_Format(PyExc_TypeError, refusal, e);
  Py_DECREF(e);
  return nullptr;
}
PyObject* as_f64(State& s, PyObject* v) { return of_kind(s, v, s.type_of.F64, "%R is a condition, not a number: both of two is `a & b`, either `a | b`, not one `~a`, and a number by it `where(a, 1, 0)`"); }
PyObject* as_bool(State& s, PyObject* v) { return of_kind(s, v, s.type_of.Bool, "%R is a number; a condition needs a comparison"); }

PyObject* unary(State& s, int code, PyObject* a) {
  PyObject* x = as_f64(s, a);
  if (!x) return nullptr;
  PyObject* args = PyTuple_New(1);
  if (!args) {
    Py_DECREF(x);
    return nullptr;
  }
  PyTuple_SET_ITEM(args, 0, x);
  return intern(s, s.expr_class, code, s.type_of.F64, args, 0.0, 0, Py_None);
}

PyObject* binary(State& s, int code, int kind, PyObject* a, PyObject* b) {
  PyObject* x = as_f64(s, a);
  if (!x) return nullptr;
  PyObject* y = as_f64(s, b);
  PyObject* args = y ? PyTuple_New(2) : nullptr;
  if (!args) {
    Py_DECREF(x);
    Py_XDECREF(y);
    return nullptr;
  }
  PyTuple_SET_ITEM(args, 0, x);
  PyTuple_SET_ITEM(args, 1, y);
  return intern(s, s.expr_class, code, kind, args, 0.0, 0, Py_None);
}

bool code_of(PyObject* o, int& out) {
  int overflow = 0;
  const long v = PyLong_AsLongAndOverflow(o, &overflow);
  if (v == -1 && !overflow && PyErr_Occurred()) return false;
  if (overflow || v < 0 || v > 255) {
    PyErr_SetString(PyExc_ValueError, "an expression's op and type are from 0 to 255 and its index has 64 bits");
    return false;
  }
  out = int(v);
  return true;
}

/// The one argument of const(v) and lift(v), by position or by name.
PyObject* only_v(PyObject* const* a, Py_ssize_t n, PyObject* names) {
  const Py_ssize_t named = names ? PyTuple_GET_SIZE(names) : 0;
  if (n + named == 1 && (!named || PyUnicode_CompareWithASCIIString(PyTuple_GET_ITEM(names, 0), "v") == 0)) return a[0];
  PyErr_SetString(PyExc_TypeError, "expected one argument, v");
  return nullptr;
}
PyObject* py_const(PyObject* m, PyObject* const* a, Py_ssize_t n, PyObject* names) {
  State& s = state_of(m);
  PyObject* v = only_v(a, n, names);
  if (!v) return nullptr;
  if (PyBool_Check(v)) return make_const(s, v == Py_True ? 1.0 : 0.0, s.type_of.Bool);
  double d = 0;
  return real(v, d) ? make_const(s, d, s.type_of.F64) : nullptr;
}
PyObject* py_lift(PyObject* m, PyObject* const* a, Py_ssize_t n, PyObject* names) {
  PyObject* v = only_v(a, n, names);
  return v ? lifted(state_of(m), v) : nullptr;
}
PyObject* py_f64(PyObject* m, PyObject* v) { return as_f64(state_of(m), v); }
PyObject* py_bool(PyObject* m, PyObject* v) { return as_bool(state_of(m), v); }

template <Py_ssize_t N>
bool counted(Py_ssize_t n) {
  if (n != N) PyErr_Format(PyExc_TypeError, "expected %zd arguments, got %zd", N, n);
  return n == N;
}
PyObject* py_unary(PyObject* m, PyObject* const* a, Py_ssize_t n) {
  int code = 0;
  return counted<2>(n) && code_of(a[0], code) ? unary(state_of(m), code, a[1]) : nullptr;
}
PyObject* py_binary(PyObject* m, PyObject* const* a, Py_ssize_t n) {
  int code = 0;
  return counted<3>(n) && code_of(a[0], code) ? binary(state_of(m), code, state_of(m).type_of.F64, a[1], a[2]) : nullptr;
}
PyObject* py_compare(PyObject* m, PyObject* const* a, Py_ssize_t n) {
  int code = 0;
  return counted<3>(n) && code_of(a[0], code) ? binary(state_of(m), code, state_of(m).type_of.Bool, a[1], a[2]) : nullptr;
}

// ------------------------------------------------------------------ whole lists

bool is_list(PyObject* o) {
  if (!PyList_CheckExact(o)) PyErr_Format(PyExc_TypeError, "expected a list, not %.200s", Py_TYPE(o)->tp_name);
  return PyList_CheckExact(o);
}
bool timed(const State& s, PyObject* o) { return Py_TYPE(o) == s.expr_class && node(o)->has_time == Py_True; }

/// `x <op> y`, one at least an expression that reads the time and the other that or a float: the operand itself, or 0,
/// where a 0 or a 1 makes it so.
PyObject* simplified(State& s, int code, PyObject* x, PyObject* y) {
  const bool number_x = PyFloat_CheckExact(x), number_y = PyFloat_CheckExact(y);
  const double a = number_x ? PyFloat_AS_DOUBLE(x) : 2.0, b = number_y ? PyFloat_AS_DOUBLE(y) : 2.0;
  if (code == s.op.Mul) {
    if (a == 0 || b == 0) return Py_NewRef(s.zero);
    if (a == 1) return Py_NewRef(y);
    if (b == 1) return Py_NewRef(x);
  } else {
    if (code == s.op.Add && a == 0) return Py_NewRef(y);
    if (b == 0) return Py_NewRef(x);
  }
  return binary(s, code, s.type_of.F64, x, y);
}

/// The same of two floats: with `folding`, an operand itself too, and the one 0, where a 0 or a 1 makes it so.
PyObject* of_numbers(const State& s, int code, PyObject* x, PyObject* y, bool folding) {
  const double a = PyFloat_AS_DOUBLE(x), b = PyFloat_AS_DOUBLE(y);
  if (folding && code == s.op.Mul) {
    if (a == 0 || a == 1) return Py_NewRef(a == 0 ? s.zero : y);  // 1 * -0.0 is -0.0
    if (b == 0 || b == 1) return Py_NewRef(b == 0 ? s.zero : x);
  } else if (folding && (a == 0 || b == 0)) {
    return Py_NewRef(a == 0 ? y : x);  // -0.0 stays
  }
  return PyFloat_FromDouble(code == s.op.Mul ? a * b : code == s.op.Add ? a + b : a - b);
}

/// pairwise(op, xs, ys, other, folding)
PyObject* py_pairwise(PyObject* m, PyObject* const* a, Py_ssize_t n) {
  State& s = state_of(m);
  int code = 0;
  if (!counted<5>(n) || !code_of(a[0], code) || !is_list(a[1]) || !is_list(a[2])) return nullptr;
  const int folding = PyObject_IsTrue(a[4]);
  if (folding < 0) return nullptr;
  const Py_ssize_t count = PyList_GET_SIZE(a[1]);
  if (PyList_GET_SIZE(a[2]) != count || (code != s.op.Mul && code != s.op.Add && (code != s.op.Sub || folding))) {
    PyErr_SetString(PyExc_ValueError, "pairwise: a sum, a product or a difference of two lists of one length");
    return nullptr;
  }
  PyObject* out = PyList_New(count);
  if (!out) return nullptr;
  for (Py_ssize_t i = 0; i < count; ++i) {
    PyObject* r = nullptr;
    if (i < PyList_GET_SIZE(a[1]) && i < PyList_GET_SIZE(a[2])) {  // `other` is Python's, and may have done anything
      PyObject *x = Py_NewRef(PyList_GET_ITEM(a[1], i)), *y = Py_NewRef(PyList_GET_ITEM(a[2], i));
      const bool number_x = PyFloat_CheckExact(x), number_y = PyFloat_CheckExact(y);
      if (number_x && number_y)
        r = of_numbers(s, code, x, y, folding);
      else if ((number_x || timed(s, x)) && (number_y || timed(s, y)))
        r = simplified(s, code, x, y);
      else
        r = PyObject_CallFunctionObjArgs(a[3], x, y, nullptr);
      Py_DECREF(x);
      Py_DECREF(y);
    } else {
      PyErr_SetString(PyExc_RuntimeError, "pairwise: its lists changed");
    }
    if (!r) {
      Py_DECREF(out);
      return nullptr;
    }
    PyList_SET_ITEM(out, i, r);
  }
  return out;
}

/// folded(values, other) -> (values, whether an expression is among them, whether the rest are finite floats)
PyObject* py_folded(PyObject* m, PyObject* const* a, Py_ssize_t n) {
  State& s = state_of(m);
  if (!counted<2>(n) || !is_list(a[0])) return nullptr;
  bool varies = false, plain = true;
  PyObject* out = PyList_New(PyList_GET_SIZE(a[0]));
  for (Py_ssize_t i = 0; out && i < PyList_GET_SIZE(out); ++i) {
    PyObject* v = i < PyList_GET_SIZE(a[0]) ? Py_NewRef(PyList_GET_ITEM(a[0], i)) : nullptr;
    PyObject* r = nullptr;
    if (!v) {
      PyErr_SetString(PyExc_RuntimeError, "folded: its list changed");
    } else if (PyFloat_CheckExact(v)) {
      r = Py_NewRef(v);
    } else if (is_node(s, v) && node(v)->code == s.op.Const) {
      r = Py_NewRef(node(v)->value);
    } else if (is_node(s, v) && (node(v)->has_time == Py_True || node(v)->has_param == Py_True || node(v)->has_loop == Py_True)) {
      r = Py_NewRef(v);
    } else {
      r = PyObject_CallOneArg(a[1], v);
    }
    Py_XDECREF(v);
    if (!r) {
      Py_CLEAR(out);
      break;
    }
    if (is_node(s, r)) varies = true;
    else if (!PyFloat_CheckExact(r) || !std::isfinite(PyFloat_AS_DOUBLE(r))) plain = false;
    PyList_SET_ITEM(out, i, r);
  }
  return out ? Py_BuildValue("(NOO)", out, varies ? Py_True : Py_False, plain ? Py_True : Py_False) : nullptr;
}

/// reads_in(roots): the owners of the distinct Read leaves under them, as a walk that takes the last put down first
/// meets them (`_nodes.py`'s)
PyObject* py_reads_in(PyObject* m, PyObject* roots) {
  State& s = state_of(m);
  if (!is_list(roots)) return nullptr;
  PyObject* out = PyList_New(0);
  if (!out) return nullptr;
  try {
    std::vector<Node*> stack;  // borrowed: nothing here runs Python that could let go of one
    const std::uint64_t walk = ++s.walks;
    const auto come = [&](PyObject* o) {
      Node* e = node(o);
      if (e->walked != walk && e->has_time == Py_True) stack.push_back(e);
    };
    for (Py_ssize_t i = 0; i < PyList_GET_SIZE(roots); ++i) {
      PyObject* o = PyList_GET_ITEM(roots, i);
      if (!is_node(s, o)) {
        PyErr_Format(PyExc_TypeError, "%.200s is not an expression", Py_TYPE(o)->tp_name);
        Py_DECREF(out);
        return nullptr;
      }
      come(o);
    }
    while (!stack.empty()) {
      Node* e = stack.back();
      stack.pop_back();
      if (e->walked == walk) continue;  // put down more than once
      e->walked = walk;
      if (e->code == s.op.Read && PyList_Append(out, e->owner) < 0) {
        Py_DECREF(out);
        return nullptr;
      }
      for (Py_ssize_t i = 0; i < PyTuple_GET_SIZE(e->args); ++i) come(PyTuple_GET_ITEM(e->args, i));
    }
  } catch (const std::bad_alloc&) {
    Py_DECREF(out);
    return PyErr_NoMemory();
  }
  return out;
}

/// The number `o` as a double and, where it is an int, as one; false for what is neither a float nor an int of 64 bits.
bool plain_number(PyObject* o, double& v, long long& i, bool& whole) {
  if (PyFloat_CheckExact(o)) return v = PyFloat_AS_DOUBLE(o), whole = false, true;
  if (!PyLong_CheckExact(o)) return false;
  int over = 0;
  i = PyLong_AsLongLongAndOverflow(o, &over);
  return v = static_cast<double>(i), over == 0;
}

/// packed(rows, width) -> (the numbers as bytes, whether they are ints, whether they came in rows), or None
PyObject* py_packed(PyObject*, PyObject* const* a, Py_ssize_t n) {
  if (!counted<2>(n)) return nullptr;
  const Py_ssize_t width = PyLong_AsSsize_t(a[1]);
  if (width == -1 && PyErr_Occurred()) return nullptr;
  if (!PyList_CheckExact(a[0]) || PyList_GET_SIZE(a[0]) == 0 || width < 1) Py_RETURN_NONE;
  // Nothing below runs Python: the lists stay as they are.
  PyObject* const* rows = PySequence_Fast_ITEMS(a[0]);
  const Py_ssize_t count = PyList_GET_SIZE(a[0]);
  const auto is_row = [](PyObject* o) { return PyList_CheckExact(o) || PyTuple_CheckExact(o); };
  const bool in_rows = is_row(rows[0]);
  if (count > PY_SSIZE_T_MAX / 8 / width) Py_RETURN_NONE;
  PyObject* out = PyByteArray_FromStringAndSize(nullptr, (in_rows ? count * width : count) * 8);
  if (!out) return nullptr;
  char* to = PyByteArray_AS_STRING(out);
  const auto pack = [&](bool ints) {  // as ints while all are; as doubles from the start again once one is not
    char* at = to;
    for (Py_ssize_t r = 0; r < count; ++r) {
      if (in_rows && (!is_row(rows[r]) || PySequence_Fast_GET_SIZE(rows[r]) != width)) return -1;
      PyObject* const* items = in_rows ? PySequence_Fast_ITEMS(rows[r]) : rows + r;
      for (Py_ssize_t k = 0; k < (in_rows ? width : 1); ++k, at += 8) {
        double v = 0;
        long long i = 0;
        bool whole = true;
        if (!plain_number(items[k], v, i, whole)) return -1;
        if (ints && !whole) return 0;
        ints ? std::memcpy(at, &i, 8) : std::memcpy(at, &v, 8);
      }
    }
    return 1;
  };
  int done = pack(true);
  const bool ints = done == 1;
  if (done == 0) done = pack(false);
  if (done < 0) {
    Py_DECREF(out);
    Py_RETURN_NONE;
  }
  return Py_BuildValue("(NOO)", out, ints ? Py_True : Py_False, in_rows ? Py_True : Py_False);
}

/// An operation on numbers: the operation table's value rules (cpp/eval/src/expr_ops.cpp), as `palladion.expr`'s own
/// `_EVAL` has them.
double applied(Rule rule, double a, double b, double c) {
  switch (rule) {
    case Rule::Asked: case Rule::Const: break;  // not from here
    case Rule::Add: return a + b;
    case Rule::Sub: return a - b;
    case Rule::Mul: return a * b;
    case Rule::Div: return a / b;
    case Rule::Neg: return -a;
    case Rule::Pow: return std::pow(a, b);
    case Rule::Sin: return palladion::eval::trig::of(a).sin;
    case Rule::Cos: return palladion::eval::trig::of(a).cos;
    case Rule::Tan: return std::tan(a);
    case Rule::Asin: return std::asin(a);
    case Rule::Acos: return std::acos(a);
    case Rule::Atan: return std::atan(a);
    case Rule::Atan2: return std::atan2(a, b);
    case Rule::Sinh: return std::sinh(a);
    case Rule::Cosh: return std::cosh(a);
    case Rule::Tanh: return std::tanh(a);
    case Rule::Exp: return std::exp(a);
    case Rule::Log: return std::log(a);
    case Rule::Sqrt: return std::sqrt(a);
    case Rule::Abs: return std::fabs(a);
    case Rule::Floor: return std::floor(a);
    case Rule::Ceil: return std::ceil(a);
    case Rule::Min:
      if (std::isnan(a) || std::isnan(b)) return std::isnan(a) ? a : b;
      return a < b || (a == b && std::signbit(a)) ? a : b;
    case Rule::Max:
      if (std::isnan(a) || std::isnan(b)) return std::isnan(a) ? a : b;
      return a > b || (a == b && !std::signbit(a)) ? a : b;
    case Rule::Lt: return a < b;
    case Rule::Le: return a <= b;
    case Rule::Eq: return a == b;
    case Rule::Not: return a == 0;
    case Rule::And: return a != 0 && b != 0;
    case Rule::Or: return a != 0 || b != 0;
    case Rule::Select: return a != 0 ? b : c;
    case Rule::Mod: {
      const double m = std::fmod(a, b);
      if (m == 0) return std::copysign(0.0, b);
      return (b < 0) != (m < 0) ? m + b : m;
    }
  }
  return 0;
}

bool constant(const Node* n) { return n->has_time == Py_False && n->has_param == Py_False && n->has_loop == Py_False; }

/// The value of `root`, an expression that reads nothing: `other(e)` for each e in it whose operation is not done here.
/// Each node keeps its own, so what two expressions share is worked out once. False with an error set.
bool value_of(const State& s, Node* root, PyObject* other, double& out) {
  std::vector<Node*> stack{root};
  while (!stack.empty()) {
    Node* n = stack.back();
    const Rule rule = s.rule[std::size_t(n->code)];
    if (n->known) {
      stack.pop_back();
    } else if (rule == Rule::Asked) {
      PyObject* v = PyObject_CallOneArg(other, reinterpret_cast<PyObject*>(n));
      const bool good = v && real(v, n->result);
      Py_XDECREF(v);
      if (!good) return false;
      n->known = true;
    } else if (rule == Rule::Const) {
      n->result = std::bit_cast<double>(n->bits), n->known = true;
    } else {
      const std::size_t before = stack.size();
      double v[3] = {};
      for (Py_ssize_t i = 0; i < std::min<Py_ssize_t>(PyTuple_GET_SIZE(n->args), 3); ++i) {
        Node* a = node(PyTuple_GET_ITEM(n->args, i));
        if (a->known) v[i] = a->result;
        else stack.push_back(a);
      }
      if (stack.size() == before) n->result = applied(rule, v[0], v[1], v[2]), n->known = true;
    }
  }
  out = root->result;
  return true;
}

/// evaluated(values, other) -> each as a float, or None where one is no number a float holds and no constant expression
PyObject* py_evaluated(PyObject* m, PyObject* const* a, Py_ssize_t n) {
  State& s = state_of(m);
  if (!counted<2>(n) || !is_list(a[0])) return nullptr;
  PyObject* values = PyList_AsTuple(a[0]);  // `other` is Python's, and may do anything to the list
  PyObject* out = values ? PyList_New(PyTuple_GET_SIZE(values)) : nullptr;
  bool all = true;
  try {
    for (Py_ssize_t i = 0; out && all && i < PyTuple_GET_SIZE(values); ++i) {
      PyObject* v = PyTuple_GET_ITEM(values, i);
      double d = 0;
      bool good = true;
      if (PyFloat_Check(v)) {
        good = real(v, d);
      } else if (is_node(s, v)) {
        all = constant(node(v));
        good = !all || value_of(s, node(v), a[1], d);
      } else if (PyLong_CheckExact(v)) {
        int over = 0;
        const long long k = PyLong_AsLongLongAndOverflow(v, &over);
        all = !over && k >= -(1ll << 53) && k <= 1ll << 53;
        d = double(k);
      } else {
        all = false;
      }
      PyObject* f = good && all ? PyFloat_FromDouble(d) : nullptr;
      if (f) PyList_SET_ITEM(out, i, f);
      else if (all) Py_CLEAR(out);  // an error is set
    }
  } catch (const std::bad_alloc&) {
    Py_CLEAR(out);
    PyErr_NoMemory();
  }
  Py_XDECREF(values);
  if (out && !all) {
    Py_DECREF(out);
    Py_RETURN_NONE;
  }
  return out;
}

// ------------------------------------------------------------------ the class

PyObject* node_new(PyTypeObject* cls, PyObject* args, PyObject* kw) {
  static const char* names[] = {"op", "type_", "args", "value", "index", "owner", nullptr};
  PyObject *op_ = nullptr, *type_ = nullptr, *of = nullptr, *value = nullptr, *index = nullptr, *owner = Py_None;
  if (!PyArg_ParseTupleAndKeywords(args, kw, "OO|OOOO", const_cast<char**>(names), &op_, &type_, &of, &value, &index, &owner))
    return nullptr;
  PyObject* m = PyType_GetModuleByDef(cls, &module);
  if (!m) return nullptr;
  State& s = state_of(m);
  int code = 0, kind = 0;
  if (!code_of(op_, code) || !code_of(type_, kind)) return nullptr;
  double v = 0;
  if (value && PyFloat_Check(value) ? !real(value, v) : value && (v = PyFloat_AsDouble(value)) == -1.0 && PyErr_Occurred()) return nullptr;
  int overflow = 0;
  const long long i = index ? PyLong_AsLongLongAndOverflow(index, &overflow) : 0;
  if (overflow) PyErr_SetString(PyExc_ValueError, "an expression's op and type are from 0 to 255 and its index has 64 bits");
  if (i == -1 && PyErr_Occurred()) return nullptr;
  PyObject* operands = of ? PySequence_Tuple(of) : Py_NewRef(s.no_args);
  if (!operands) return nullptr;
  for (Py_ssize_t k = 0; k < PyTuple_GET_SIZE(operands); ++k)
    if (!is_node(s, PyTuple_GET_ITEM(operands, k))) {
      PyErr_Format(PyExc_TypeError, "an expression's operands are expressions, not %.200s", Py_TYPE(PyTuple_GET_ITEM(operands, k))->tp_name);
      Py_DECREF(operands);
      return nullptr;
    }
  return intern(s, cls, code, kind, operands, v, i, owner);
}

int node_traverse(PyObject* self, visitproc visit, void* arg) {
  Py_VISIT(Py_TYPE(self));
  Py_VISIT(node(self)->args);
  Py_VISIT(node(self)->owner);
  return 0;
}

void leave_table(PyObject* self) {
  if (node(self)->hash) node(self)->state->table.remove(node(self));
}

int node_clear(PyObject* self) {
  leave_table(self);  // before the key's parts go
  Py_CLEAR(node(self)->args);
  Py_CLEAR(node(self)->owner);
  return 0;
}

void node_dealloc(PyObject* self) {
  PyObject_GC_UnTrack(self);
  leave_table(self);
  Node* e = node(self);
  if (e->weakrefs) PyObject_ClearWeakRefs(self);
  State* s = e->state;
  for (PyObject** p : {&e->op, &e->type, &e->args, &e->value, &e->index, &e->owner, &e->has_time, &e->has_param, &e->has_loop})
    Py_CLEAR(*p);
  PyTypeObject* type = Py_TYPE(self);
  type->tp_free(self);
  Py_DECREF(type);
  if (s) release(s);  // none where making the node failed at once
}

/// Whether `o` is a node of any import of this module: its class is laid out on Node's, whatever it overrides.
bool native(PyObject* o) {
  for (PyTypeObject* t = Py_TYPE(o); t; t = t->tp_base)
    if (t->tp_dealloc == node_dealloc) return true;
  return false;
}
/// The import whose operator was called: its node is one of the two operands.
State& state_of(PyObject* a, PyObject* b) { return *node(native(a) ? a : b)->state; }

/// What Python says of `a <op> b`: a node of this module, or NotImplemented.
PyObject* asked(State& s, int code, PyObject* a, PyObject* b) {
  if (!s.slow_operator) return make_const(s, 0, 0);  // refuses
  PyObject* r = PyObject_CallFunction(s.slow_operator, "iOO", code, a, b);
  return r == Py_NotImplemented ? r : checked_node(s, r);
}

/// One operand is a node, the other anything. A Python number is lifted here; for the rest (numpy's arrays broadcast,
/// its scalars are lifted, a list is refused) Python decides.
bool plain(const State& s, PyObject* o) { return is_node(s, o) || PyFloat_Check(o) || PyLong_CheckExact(o); }

template <int Ops::* Code>
PyObject* arithmetic(PyObject* a, PyObject* b) {
  State& s = state_of(a, b);
  if (plain(s, a) && plain(s, b)) return binary(s, s.op.*Code, s.type_of.F64, a, b);
  return asked(s, s.op.*Code, a, b);
}
PyObject* power(PyObject* a, PyObject* b, PyObject* modulus) {
  if (modulus != Py_None) Py_RETURN_NOTIMPLEMENTED;
  return arithmetic<&Ops::Pow>(a, b);
}
template <int Ops::* Code>
PyObject* prefix(PyObject* a) {
  State& s = *node(a)->state;
  return unary(s, s.op.*Code, a);
}
PyObject* same(PyObject* a) { return Py_NewRef(a); }

PyObject* negated(State& s, PyObject* condition) {  // takes the reference
  if (!condition || condition == Py_NotImplemented) return condition;
  PyObject* args = PyTuple_New(1);
  if (!args) {
    Py_DECREF(condition);
    return nullptr;
  }
  PyTuple_SET_ITEM(args, 0, condition);
  return intern(s, s.expr_class, s.op.Not, s.type_of.Bool, args, 0.0, 0, Py_None);
}

PyObject* compare(PyObject* self, PyObject* o, int which) {
  State& s = *node(self)->state;
  const bool swapped = which == Py_GT || which == Py_GE;
  const int code = which == Py_EQ || which == Py_NE ? s.op.Eq : which == Py_LT || which == Py_GT ? s.op.Lt : s.op.Le;
  PyObject *a = swapped ? o : self, *b = swapped ? self : o;
  PyObject* r = plain(s, o) ? binary(s, code, s.type_of.Bool, a, b) : asked(s, code, a, b);
  return which == Py_NE ? negated(s, r) : r;
}

#define PLD_MEMBER(NAME) {#NAME, Py_T_OBJECT_EX, offsetof(Node, NAME), Py_READONLY, nullptr}
PyMemberDef node_members[] = {PLD_MEMBER(op), PLD_MEMBER(type), PLD_MEMBER(args), PLD_MEMBER(value), PLD_MEMBER(index),
                              PLD_MEMBER(owner), PLD_MEMBER(has_time), PLD_MEMBER(has_param), PLD_MEMBER(has_loop),
                              {"__weaklistoffset__", Py_T_PYSSIZET, offsetof(Node, weakrefs), Py_READONLY, nullptr},
                              {nullptr, 0, 0, 0, nullptr}};
#undef PLD_MEMBER

// ------------------------------------------------------------------ the graph

/// Numbers by node, by identity: open addressing over the graph's own list of nodes, so a slot is four bytes.
class Numbers {
 public:
  static constexpr std::uint32_t kNone = 0xFFFFFFFF;

  std::uint32_t find(const std::vector<Node*>& nodes, const Node* n) const {
    if (slots_.empty()) return kNone;
    for (std::size_t i = start(n);; i = (i + 1) & (slots_.size() - 1))
      if (const std::uint32_t at = slots_[i]; at == kNone || nodes[at] == n) return at;
  }
  /// The number of the last node of `nodes`, which has none yet.
  void add(const std::vector<Node*>& nodes) {
    if (nodes.size() * 2 > slots_.size()) {
      slots_.assign(slots_.empty() ? 1024 : slots_.size() * 2, kNone);
      for (std::size_t k = 0; k < nodes.size(); ++k) put(nodes[k], std::uint32_t(k));
    } else {
      put(nodes.back(), std::uint32_t(nodes.size() - 1));
    }
  }

 private:
  std::size_t start(const Node* n) const { return std::size_t(mix(0, std::uint64_t(reinterpret_cast<std::uintptr_t>(n)))) & (slots_.size() - 1); }
  void put(const Node* n, std::uint32_t at) {
    std::size_t i = start(n);
    while (slots_[i] != kNone) i = (i + 1) & (slots_.size() - 1);
    slots_[i] = at;
  }
  std::vector<std::uint32_t> slots_;
};

struct Step {
  Node* n;
  bool ready;  // its operands have their numbers
};
struct Numbered {
  std::vector<Node*> nodes;  // each held
  Numbers numbers;
  std::vector<Step> stack;  // of a call, kept for the next
};
struct Graph {
  PyObject_HEAD
  Numbered* in;
  State* state;
  PyObject *reads, *tables, *columns;  // lists: what Read leaves, Sampled nodes, and Column, Field and ScaleColor leaves read, by first use
  PyObject *read_at, *table_at, *column_at;  // the place of each in its list
  PyObject* unbound;             // the first loop variable numbered that no loop has bound
};
Graph* graph(PyObject* o) { return reinterpret_cast<Graph*>(o); }

/// Keeps `owner` in `list`, unless one equal to it is there.
bool first_use(PyObject* list, PyObject* at, PyObject* owner) {
  const int there = PyDict_Contains(at, owner);
  if (there) return there > 0;
  PyObject* i = PyLong_FromSsize_t(PyList_GET_SIZE(list));
  const bool kept = i && PyDict_SetItem(at, owner, i) == 0 && PyList_Append(list, owner) == 0;
  Py_XDECREF(i);
  return kept;
}

bool number(Graph& g, Node* n) {
  const Ops& op = g.state->op;
  g.in->nodes.push_back(n);
  Py_INCREF(n);
  g.in->numbers.add(g.in->nodes);
  if (n->code == op.Read) return first_use(g.reads, g.read_at, n->owner);
  if (n->code == op.Sampled) return first_use(g.tables, g.table_at, n->owner);
  if (n->code == op.Column || n->code == op.Field || n->code == op.ScaleColor) return first_use(g.columns, g.column_at, n->owner);
  if ((n->code == op.LoopIndex || n->code == op.LoopState) && n->owner != Py_None && g.unbound == Py_None)
    Py_SETREF(g.unbound, Py_NewRef(reinterpret_cast<PyObject*>(n)));
  return true;
}

/// The number of `o`, a node: the one it has, or the next after those of the operands it adds. kNone with an error set.
std::uint32_t index_of(Graph& g, PyObject* o) {
  if (!native(o)) {
    PyErr_Format(PyExc_TypeError, "a graph's nodes are expressions, not %.200s", Py_TYPE(o)->tp_name);
    return Numbers::kNone;
  }
  Numbered& in = *g.in;
  if (const std::uint32_t at = in.numbers.find(in.nodes, node(o)); at != Numbers::kNone) return at;
  std::vector<Step> stack = std::exchange(in.stack, {});  // taken: a read's target may run Python as it is looked up
  stack.clear();
  stack.push_back({node(o), false});
  while (!stack.empty()) {
    const Step s = stack.back();
    if (!s.ready && in.numbers.find(in.nodes, s.n) != Numbers::kNone) {  // met again since it was put here
      stack.pop_back();
      continue;
    }
    if (!s.ready) {
      stack.back().ready = true;
      for (Py_ssize_t i = PyTuple_GET_SIZE(s.n->args); i-- > 0;)
        if (Node* a = node(PyTuple_GET_ITEM(s.n->args, i)); in.numbers.find(in.nodes, a) == Numbers::kNone) stack.push_back({a, false});
      if (stack.back().n != s.n) continue;
    }
    stack.pop_back();
    if (in.nodes.size() >= Numbers::kNone) {
      PyErr_SetString(PyExc_OverflowError, "a graph has at most 2^32 - 1 nodes");
      return Numbers::kNone;
    }
    if (!number(g, s.n)) return Numbers::kNone;
  }
  in.stack = std::move(stack);
  return in.numbers.find(in.nodes, node(o));
}

template <class F>
PyObject* no_memory(F&& f) {
  try {
    return f();
  } catch (const std::bad_alloc&) {
    return PyErr_NoMemory();
  }
}

PyObject* graph_index(PyObject* self, PyObject* e) {
  return no_memory([&]() -> PyObject* {
    const std::uint32_t at = index_of(*graph(self), e);
    return at == Numbers::kNone ? nullptr : PyLong_FromUnsignedLong(at);
  });
}

/// `index` of each of a tuple or list, as uint32 one after another.
PyObject* graph_indices(PyObject* self, PyObject* exprs) {
  return no_memory([&]() -> PyObject* {
    PyObject* const all = PySequence_Tuple(exprs);
    PyObject* made = all ? PyBytes_FromStringAndSize(nullptr, PyTuple_GET_SIZE(all) * 4) : nullptr;
    for (Py_ssize_t i = 0; made && i < PyTuple_GET_SIZE(all); ++i) {
      const std::uint32_t at = index_of(*graph(self), PyTuple_GET_ITEM(all, i));
      if (at == Numbers::kNone) Py_CLEAR(made);
      else std::memcpy(PyBytes_AS_STRING(made) + i * 4, &at, 4);
    }
    Py_XDECREF(all);
    return made;
  });
}

/// (the records, the loops' operands): expr_record.h.
PyObject* graph_records(PyObject* self, PyObject* resources) {
  using palladion::pywire::ExprRecord;
  return no_memory([&]() -> PyObject* {
    const Graph& g = *graph(self);
    const Numbered& in = *g.in;
    const Ops& op = g.state->op;
    PyObject* made = PyBytes_FromStringAndSize(nullptr, Py_ssize_t(in.nodes.size() * sizeof(ExprRecord)));
    if (!made) return nullptr;
    char* out = PyBytes_AS_STRING(made);
    std::vector<std::uint32_t> loops;
    const auto u32 = [&](PyObject* v, std::uint32_t& to) {  // takes `v`
      if (!v) return false;
      const long long x = PyLong_AsLongLong(v);
      const bool fits = x >= 0 && x <= 0xFFFFFFFFll;
      if (!fits && (x != -1 || !PyErr_Occurred() || PyErr_ExceptionMatches(PyExc_OverflowError)))
        PyErr_Format(PyExc_TypeError, "bad number %S for type uint32", v);
      Py_DECREF(v);
      to = std::uint32_t(x);
      return fits;
    };
    for (const Node* n : in.nodes) {
      ExprRecord r{std::uint8_t(n->code), std::uint8_t(n->kind), ExprRecord::None, 0, {Numbers::kNone, Numbers::kNone, Numbers::kNone},
                   std::bit_cast<double>(n->bits), 0, 0};
      const Py_ssize_t count = PyTuple_GET_SIZE(n->args);
      const auto operand = [&](Py_ssize_t i) { return in.numbers.find(in.nodes, node(PyTuple_GET_ITEM(n->args, i))); };
      if (n->code == op.Loop || n->code == op.Field) {
        r.extra = ExprRecord::Operands, r.resource = std::uint32_t(count);
        for (Py_ssize_t i = 0; i < count; ++i) loops.push_back(operand(i));
      } else {
        for (Py_ssize_t i = 0; i < std::min<Py_ssize_t>(count, 3); ++i) r.operands[i] = operand(i);
      }
      bool good = true;
      if (n->code == op.Read || n->code == op.Column || n->code == op.Field || n->code == op.ScaleColor) {
        good = u32(PyObject_GetItem(n->code == op.Read ? g.read_at : g.column_at, n->owner), r.index);
      } else if (n->number >= 0 && n->number <= 0xFFFFFFFFll) {
        r.index = std::uint32_t(n->number);
      } else {
        good = u32(Py_NewRef(n->index), r.index);  // refuses
      }
      if (good && n->code == op.Sampled) {
        r.extra = ExprRecord::Resource;
        good = u32(PyObject_GetItem(resources, n->owner), r.resource);
      }
      if (!good) {
        Py_DECREF(made);
        return nullptr;
      }
      std::memcpy(out, &r, sizeof r);
      out += sizeof r;
    }
    return Py_BuildValue("(Ny#)", made, loops.empty() ? "" : reinterpret_cast<const char*>(loops.data()), Py_ssize_t(loops.size() * 4));
  });
}

PyObject* graph_nodes(PyObject* self, void*) {
  const std::vector<Node*>& nodes = graph(self)->in->nodes;
  PyObject* out = PyList_New(Py_ssize_t(nodes.size()));
  if (out)
    for (std::size_t i = 0; i < nodes.size(); ++i) PyList_SET_ITEM(out, Py_ssize_t(i), Py_NewRef(reinterpret_cast<PyObject*>(nodes[i])));
  return out;
}

PyObject* graph_new(PyTypeObject* cls, PyObject*, PyObject*) {
  PyObject* m = PyType_GetModuleByDef(cls, &module);
  PyObject* self = m ? cls->tp_alloc(cls, 0) : nullptr;
  if (!self) return nullptr;
  Graph& g = *graph(self);
  g.state = &state_of(m);
  ++g.state->held;
  g.in = new (std::nothrow) Numbered;
  g.reads = PyList_New(0), g.tables = PyList_New(0), g.read_at = PyDict_New(), g.table_at = PyDict_New();
  g.columns = PyList_New(0), g.column_at = PyDict_New();
  g.unbound = Py_NewRef(Py_None);
  if (g.in && g.reads && g.tables && g.columns && g.read_at && g.table_at && g.column_at) return self;
  if (!PyErr_Occurred()) PyErr_NoMemory();
  Py_DECREF(self);
  return nullptr;
}

int graph_traverse(PyObject* self, visitproc visit, void* arg) {
  Graph& g = *graph(self);
  Py_VISIT(Py_TYPE(self));
  if (g.in)
    for (Node* n : g.in->nodes) Py_VISIT(n);
  Py_VISIT(g.reads);
  Py_VISIT(g.tables);
  Py_VISIT(g.read_at);
  Py_VISIT(g.table_at);
  Py_VISIT(g.columns);
  Py_VISIT(g.column_at);
  Py_VISIT(g.unbound);
  return 0;
}

int graph_clear(PyObject* self) {
  Graph& g = *graph(self);
  if (g.in) {
    std::vector<Node*> nodes;
    nodes.swap(g.in->nodes);
    g.in->numbers = {};
    for (std::size_t i = nodes.size(); i-- > 0;) Py_DECREF(nodes[i]);  // the last first: none ends its operands with it
  }
  for (PyObject** p : {&g.reads, &g.tables, &g.columns, &g.read_at, &g.table_at, &g.column_at, &g.unbound}) Py_CLEAR(*p);
  return 0;
}

void graph_dealloc(PyObject* self) {
  PyObject_GC_UnTrack(self);
  graph_clear(self);
  delete graph(self)->in;
  State* s = graph(self)->state;
  PyTypeObject* type = Py_TYPE(self);
  type->tp_free(self);
  Py_DECREF(type);
  if (s) release(s);
}

PyMemberDef graph_members[] = {{"reads", Py_T_OBJECT_EX, offsetof(Graph, reads), Py_READONLY, nullptr},
                               {"tables", Py_T_OBJECT_EX, offsetof(Graph, tables), Py_READONLY, nullptr},
                               {"columns", Py_T_OBJECT_EX, offsetof(Graph, columns), Py_READONLY, nullptr},
                               {"unbound", Py_T_OBJECT_EX, offsetof(Graph, unbound), Py_READONLY, nullptr},
                               {nullptr, 0, 0, 0, nullptr}};
PyGetSetDef graph_attributes[] = {{"nodes", graph_nodes, nullptr, "The nodes by number, as a list of its own.", nullptr},
                                  {nullptr, nullptr, nullptr, nullptr, nullptr}};
PyMethodDef graph_methods[] = {{"index", graph_index, METH_O, nullptr},
                               {"indices", graph_indices, METH_O, nullptr},
                               {"records", graph_records, METH_O, nullptr},
                               {nullptr, nullptr, 0, nullptr}};

template <class F>
void* slot(F* f) { return reinterpret_cast<void*>(f); }

PyObject* node_class(PyObject* m) {
  PyType_Slot slots[] = {{Py_tp_doc, const_cast<char*>("The base class of palladion.expr.Expr.")},
                         {Py_tp_new, slot(node_new)}, {Py_tp_dealloc, slot(node_dealloc)}, {Py_tp_traverse, slot(node_traverse)},
                         {Py_tp_clear, slot(node_clear)}, {Py_tp_members, node_members}, {Py_tp_richcompare, slot(compare)},
                         {Py_tp_hash, slot(PyBaseObject_Type.tp_hash)},  // identity's: `==` builds a condition
                         {Py_nb_add, slot(arithmetic<&Ops::Add>)}, {Py_nb_subtract, slot(arithmetic<&Ops::Sub>)},
                         {Py_nb_multiply, slot(arithmetic<&Ops::Mul>)}, {Py_nb_true_divide, slot(arithmetic<&Ops::Div>)},
                         {Py_nb_power, slot(power)}, {Py_nb_negative, slot(prefix<&Ops::Neg>)},
                         {Py_nb_absolute, slot(prefix<&Ops::Abs>)}, {Py_nb_positive, slot(same)}, {0, nullptr}};
  PyType_Spec spec = {"_palladion_expr.Node", int(sizeof(Node)), 0,
                      unsigned(Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC), slots};
  return PyType_FromModuleAndSpec(m, &spec, nullptr);
}

PyObject* graph_class(PyObject* m) {
  PyType_Slot slots[] = {{Py_tp_doc, const_cast<char*>("The base class of palladion.expr.Graph.")},
                         {Py_tp_new, slot(graph_new)}, {Py_tp_dealloc, slot(graph_dealloc)}, {Py_tp_traverse, slot(graph_traverse)},
                         {Py_tp_clear, slot(graph_clear)}, {Py_tp_members, graph_members}, {Py_tp_getset, graph_attributes},
                         {Py_tp_methods, graph_methods}, {0, nullptr}};
  PyType_Spec spec = {"_palladion_expr.Graph", int(sizeof(Graph)), 0,
                      unsigned(Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE | Py_TPFLAGS_HAVE_GC), slots};
  PyObject* cls = PyType_FromModuleAndSpec(m, &spec, nullptr);
  PyObject* layout = cls ? PyLong_FromLong(palladion::pywire::kExprRecords) : nullptr;
  if (!layout || PyObject_SetAttrString(cls, "expr_records", layout) < 0) Py_CLEAR(cls);
  Py_XDECREF(layout);
  return cls;
}

PyObject* setup(PyObject* m, PyObject* args) {
  State& s = state_of(m);
  PyObject *cls = nullptr, *ops = nullptr, *types = nullptr, *lift = nullptr, *operator_ = nullptr;
  if (!PyArg_ParseTuple(args, "O!OOOO", &PyType_Type, &cls, &ops, &types, &lift, &operator_)) return nullptr;
  if (!PyType_IsSubtype(reinterpret_cast<PyTypeObject*>(cls), s.node_type)) {
    PyErr_SetString(PyExc_TypeError, "setup() takes a class derived from this module's Node");
    return nullptr;
  }
  const auto number = [](PyObject* from, const char* name, int& out) {
    PyObject* v = PyObject_GetAttrString(from, name);
    const bool ok = v && code_of(v, out);
    Py_XDECREF(v);
    return ok;
  };
#define PLD_OP(NAME) number(ops, #NAME, s.op.NAME)
  if (!(PLD_OP(Const) && PLD_OP(Param) && PLD_OP(Time) && PLD_OP(Read) && PLD_OP(Sampled) && PLD_OP(Column) && PLD_OP(Field) && PLD_OP(ScaleColor) && PLD_OP(LoopIndex) && PLD_OP(LoopState) && PLD_OP(Loop) &&
        PLD_OP(Add) && PLD_OP(Sub) && PLD_OP(Mul) && PLD_OP(Div) && PLD_OP(Pow) && PLD_OP(Neg) && PLD_OP(Abs) && PLD_OP(Lt) &&
        PLD_OP(Le) && PLD_OP(Eq) && PLD_OP(Not) && number(types, "F64", s.type_of.F64) && number(types, "Bool", s.type_of.Bool)))
    return nullptr;
#undef PLD_OP
  int code = 0;
#define PLD_RULE(NAME) \
  if (!number(ops, #NAME, code)) return nullptr; \
  s.rule[std::size_t(code)] = Rule::NAME;
  PLD_RULES(PLD_RULE)
#undef PLD_RULE
  Py_XSETREF(s.slow_lift, Py_NewRef(lift));
  Py_XSETREF(s.slow_operator, Py_NewRef(operator_));
  Py_XSETREF(s.expr_class, reinterpret_cast<PyTypeObject*>(Py_NewRef(cls)));
  Py_RETURN_NONE;
}

template <class F>
PyCFunction fast(F* f) {
  return reinterpret_cast<PyCFunction>(reinterpret_cast<void (*)()>(f));
}
PyMethodDef functions[] = {{"setup", setup, METH_VARARGS, nullptr},
                           {"const", fast(py_const), METH_FASTCALL | METH_KEYWORDS, "A constant (its exact bits: -0.0 and NaN payloads are kept)."},
                           {"lift", fast(py_lift), METH_FASTCALL | METH_KEYWORDS, "An Expr for a number, or the Expr itself."},
                           {"f64", py_f64, METH_O, nullptr},
                           {"boolean", py_bool, METH_O, nullptr},
                           {"unary", fast(py_unary), METH_FASTCALL, nullptr},
                           {"binary", fast(py_binary), METH_FASTCALL, nullptr},
                           {"compare", fast(py_compare), METH_FASTCALL, nullptr},
                           {"pairwise", fast(py_pairwise), METH_FASTCALL, nullptr},
                           {"folded", fast(py_folded), METH_FASTCALL, nullptr},
                           {"reads_in", py_reads_in, METH_O, nullptr},
                           {"packed", fast(py_packed), METH_FASTCALL, nullptr},
                           {"evaluated", fast(py_evaluated), METH_FASTCALL, nullptr},
                           {nullptr, nullptr, 0, nullptr}};

int executed(PyObject* m) {
  State* s = new (std::nothrow) State;
  if (!s) {
    PyErr_NoMemory();
    return -1;
  }
  *static_cast<State**>(PyModule_GetState(m)) = s;
  PyObject* cls = node_class(m);
  s->node_type = reinterpret_cast<PyTypeObject*>(cls);
  s->no_args = PyTuple_New(0);
  s->zero = PyFloat_FromDouble(0.0);
  if (!cls || !s->no_args || !s->zero) return -1;
  PyObject* graphs = graph_class(m);  // the module's alone
  const int failed = graphs ? PyModule_AddObjectRef(m, "Graph", graphs) : -1;
  Py_XDECREF(graphs);
  if (failed) return -1;
  return PyModule_AddObjectRef(m, "Node", cls) < 0 || PyModule_AddStringConstant(m, "made_beside", PALLADION_MADE_BESIDE) < 0 ? -1 : 0;
}
State* held_by(PyObject* m) {  // null before it is executed
  State** at = static_cast<State**>(PyModule_GetState(m));
  return at ? *at : nullptr;
}
int traverse_module(PyObject* m, visitproc visit, void* arg) {
  if (State* s = held_by(m)) {
    Py_VISIT(s->node_type);
    Py_VISIT(s->expr_class);
    Py_VISIT(s->slow_lift);
    Py_VISIT(s->slow_operator);
  }
  return 0;
}
int clear_module(PyObject* m) {
  if (State* s = held_by(m)) {
    Py_CLEAR(s->node_type);
    Py_CLEAR(s->expr_class);
    Py_CLEAR(s->slow_lift);
    Py_CLEAR(s->slow_operator);
    Py_CLEAR(s->no_args);
  }
  return 0;
}
void free_module(void* m) {
  clear_module(static_cast<PyObject*>(m));
  if (State* s = held_by(static_cast<PyObject*>(m))) {
    Py_CLEAR(s->zero);  // no cycle holds a float: it is there to the end
    release(s);
  }
}
PyModuleDef_Slot module_slots[] = {{Py_mod_exec, reinterpret_cast<void*>(executed)}, {0, nullptr}};
PyModuleDef module = {PyModuleDef_HEAD_INIT, "_palladion_expr", "Expression nodes in C++ (cpp/pyexpr).", sizeof(State*), functions, module_slots,
                      traverse_module, clear_module, free_module};

}  // namespace

PyMODINIT_FUNC PyInit__palladion_expr() { return PyModuleDef_Init(&module); }
