// A sheet that is copied and bends by its copy's row (package.fbs Copies, Surface.bend), made by hand.
#pragma once
#include <vector>

#include "shape_build.h"
#include "table_build.h"

namespace palladion::eval::test {

/// A sheet of one sample, whose points are from (0, 0, 0) to (1, 1, 0), copied for the rows of a table of five a unit from each other,
/// each of which leans along x by its own number: three numbers are said for the five.
struct Reeds : Rows {
  std::uint32_t table, copies, reed;
  Reeds() {
    camera();
    light();
    table = Rows::table(5);
    constants(table, "at", Kind::Place, 3, {0, 0, 0, 1, 0, 0, 2, 0, 0, 3, 0, 0, 4, 0, 0});  // 0
    constants(table, "lean", Kind::Number, 1, {.5f, 2, .5f, 3, 2});                         // 1
    S::CopiesT c;
    c.table = table, c.place = 0;
    S::NodeKindUnion k;
    k.Set(std::move(c));
    copies = add(std::move(k), 0, "Copies");
    reed = sheet(*this, copies, 1);
    base(reed, S::PropertyId::SampleTime, constant({0}));
    bend(b.column(reads(table, 1)));
  }
  S::CopiesT& of_copies() { return *pkg->composition->nodes[copies]->kind.AsCopies(); }
  S::SurfaceT& surface() { return *pkg->composition->nodes[reed]->kind.AsSurface(); }
  /// It goes along x by `lean` times its height squared.
  void bend(E lean) {
    surface().bend = std::make_unique<S::ExprRefT>();
    surface().bend->outputs = {(b.param(0) + lean * b.param(1) * b.param(1)).id, b.param(1).id, b.param(2).id};
  }
};

}  // namespace palladion::eval::test
