# Vendored mitex crates

`mitex-spec`, `mitex-glob`, `mitex-lexer` and `mitex-parser` from
[mitex-rs/mitex](https://github.com/mitex-rs/mitex) at commit `23ab8dff`, under the
Apache License 2.0 (`LICENSE`, beside each crate). Each crate's `Cargo.toml` is
written here (upstream's inherit workspace keys). What changed, and why:

- **mitex-lexer: a macro-expansion budget.** `\def\x{\x\x}\x` and its relatives expand
  without end upstream. `MacroEngine` now counts expansions and expanded tokens
  (`MAX_MACRO_EXPANSIONS` = 100,000, `MAX_EXPANDED_TOKENS` = 4,000,000); past either,
  it emits one error token ("macro expansion budget exceeded"), discards the pending
  expansion and drains the input, and `Lexer::bumper()` lets the parser ask whether the
  budget ran out.
- **mitex-lexer: a trailing `#` in a macro body** (`\newcommand{\a}{x#}`) indexed past
  the end of the body and panicked; it is now left as text.
- **mitex-parser: a nesting limit.** The parser recurses per group, so 100,000 nested
  braces overflowed the stack. `Parser` counts its depth (`MAX_DEPTH` = 200); past it,
  the rest of the input becomes one error node. `parse_limited` returns the tree or
  `ParseLimit::{MacroBudget, Depth}` when either limit was hit, so the library reports a
  limit instead of a half-parsed equation.
- **mitex-spec: no rkyv.** The zero-copy archive format (`stream.rs`) is not used here;
  the specification is read from JSON (`../../mitex-specs/default-spec.json`).
- **mitex-glob:** upstream's reference copy of the glob matcher (`src/origin`) is
  dropped; it is not compiled.

`../../mitex-specs/` is mitex's Typst scope (`packages/mitex/specs`) at the same commit,
unmodified, with its licence; `regen_spec.py` there regenerates the JSON the parser
reads. Two command shapes are overridden at load time in `src/spec.rs` (the extensible
arrows' optional argument), not in these files.
