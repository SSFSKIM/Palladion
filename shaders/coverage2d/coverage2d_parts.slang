// A list drawn in several dispatches, for a GPU that ends a long one (cpp/render/coverage2d/src/front_cost.h). `word`: from
// bit 16 on in how many, 0 where it is at once, and in bits 1 to 15 which of them this is. Of each so many of the list in a
// row every part has one, by an order that changes from row to row: tiles lie in it as in the frame, and dear ones above one
// another would else all be one part's.
#pragma once
uint turn(uint row) { return row*0x9e3779b9u>>16u; }
// Whether a group is another part's, of a dispatch that has the whole list's.
bool elsewhere(uint word, uint group) {
  const uint parts = word >> 16u;
  return parts != 0u && (group+turn(group/parts)) % parts != (word >> 1u & 0x7fffu);
}
// Of a dispatch that has only as many groups as a part draws, where in the list one of them is: past its end, maybe, in the last row.
uint placed(uint word, uint group) {
  const uint parts = word >> 16u;
  return parts == 0u ? group : group*parts+((word >> 1u & 0x7fffu)+parts-turn(group)%parts)%parts;
}
