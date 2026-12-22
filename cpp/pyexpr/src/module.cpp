// `_palladion_expr`: what `palladion.expr.Expr` is made of, in C++ (python/palladion/expr/_nodes.py has the same in Python,
// and says what each part means). A scene's build makes hundreds of thousands of nodes, most of them ones it has already.
//
//   Node                   the base class of Expr: an immutable node, the same object for the same key, and the
//                          arithmetic and comparison operators on numbers and nodes
//   const, lift, f64, boolean, unary, binary, compare    the module's functions of those names
//   setup(cls, ops, types, slow_lift, slow_operator)    called once, with the class Expr
//   made_beside            SHA-256 of the _nodes.py this was built beside
//
// The intern table holds no reference: a node leaves it as it dies, as from a WeakValueDictionary.
#define PY_SSIZE_T_CLEAN
#include <Python.h>
// Python.h comes first, as its documentation asks.
#include <structmember.h>

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <new>
#include <vector>

namespace {

struct Node {
  PyObject_HEAD
  PyObject *op, *type, *args, *value, *index, *owner, *has_time, *has_param, *has_loop;
  PyObject* weakrefs;
  std::uint64_t hash;   // of the key, never 0; 0 for a node that is not in the table
  std::uint64_t bits;   // of the value
  long long number;     // the index
  int code, kind;       // the op, the type
  struct State* state;  // the copy of the module it is of
};
Node* node(PyObject* o) { return reinterpret_cast<Node*>(o); }

struct Ops {
  int Const, Param, Time, Read, LoopIndex, LoopState, Loop, Add, Sub, Mul, Div, Pow, Neg, Abs, Lt, Le, Eq, Not;
};
struct Types {
  int F64, Bool;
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
  PyTypeObject* node_type = nullptr;
  PyObject* no_args = nullptr;
  // What setup() gives.
  PyTypeObject* expr_class = nullptr;
  PyObject *slow_lift = nullptr, *slow_operator = nullptr;
  Ops op{};
  Types type_of{};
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
  bool time = code == s.op.Time || code == s.op.Read, param = code == s.op.Param, loop = leaf_of_loop;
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
PyObject* as_f64(State& s, PyObject* v) { return of_kind(s, v, s.type_of.F64, "%R is a boolean; arithmetic needs a number (use where())"); }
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
  if (!(PLD_OP(Const) && PLD_OP(Param) && PLD_OP(Time) && PLD_OP(Read) && PLD_OP(LoopIndex) && PLD_OP(LoopState) && PLD_OP(Loop) &&
        PLD_OP(Add) && PLD_OP(Sub) && PLD_OP(Mul) && PLD_OP(Div) && PLD_OP(Pow) && PLD_OP(Neg) && PLD_OP(Abs) && PLD_OP(Lt) &&
        PLD_OP(Le) && PLD_OP(Eq) && PLD_OP(Not) && number(types, "F64", s.type_of.F64) && number(types, "Bool", s.type_of.Bool)))
    return nullptr;
#undef PLD_OP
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
  if (!cls || !s->no_args) return -1;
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
  if (State* s = held_by(static_cast<PyObject*>(m))) release(s);
}
PyModuleDef_Slot module_slots[] = {{Py_mod_exec, reinterpret_cast<void*>(executed)}, {0, nullptr}};
PyModuleDef module = {PyModuleDef_HEAD_INIT, "_palladion_expr", "Expression nodes in C++ (cpp/pyexpr).", sizeof(State*), functions, module_slots,
                      traverse_module, clear_module, free_module};

}  // namespace

PyMODINIT_FUNC PyInit__palladion_expr() { return PyModuleDef_Init(&module); }
