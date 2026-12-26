#pragma once
// Where a store begins that is known by how many times 256 bytes it lies from another's beginning on: signed, for either may lie
// first. Counted in whole numbers: on an L4 (driver 615.71.10) a pointer stepped by a negative index led to another place.
uint64_t beside(uint64_t from, uint by) { return from + uint64_t(int64_t(int(by)) * 256); }
