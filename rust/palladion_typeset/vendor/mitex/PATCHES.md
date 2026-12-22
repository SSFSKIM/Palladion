# Vendored mitex crates

`mitex-spec`, `mitex-glob`, `mitex-lexer` and `mitex-parser` from
[mitex-rs/mitex](https://github.com/mitex-rs/mitex) at commit `23ab8dff`, under the
Apache License 2.0 (`LICENSE`, beside each crate). Each crate's `Cargo.toml` is
written here (upstream's inherit workspace keys). What changed, and why:

- **mitex-lexer: a macro-expansion budget.** `\def\x{\x\x}\x` and its relatives expand
  without end upstream. `MacroEngine` now counts expansions, expanded tokens and the
  bytes of their text (`MAX_MACRO_EXPANSIONS` = 100,000, `MAX_EXPANDED_TOKENS` =
  4,000,000, `MAX_EXPANDED_BYTES` = 16 MiB), charging each expansion's size, computed
  from the definition and its arguments (each argument measured once, the sum stopped
  as soon as it passes a budget), before the expansion is built; past any of
  them it emits one error token ("macro expansion budget exceeded"), discards the
  pending expansion and drains the input, and `Lexer::bumper()` lets the parser ask
  whether the budget ran out. (The macro is cloned out of the table for the expansion,
  so that charging can borrow the engine.)
- **mitex-lexer: a trailing `#` in a macro body** (`\newcommand{\a}{x#}`) indexed past
  the end of the body and panicked; it is now left as text.
- **mitex-parser: nesting limits.** The parser recurses per group, so 100,000 nested
  braces overflowed the stack. `Parser` counts its depth (`MAX_DEPTH` = 200); past it,
  the rest of the input becomes one error node. Attachments wrap the previous item
  without recursing (`x^a^b^…`, `x''''…`), so a flat input can still ask for a deep
  tree, and rowan recurses along one when dropping it and when its node cache rehashes.
  The parser therefore builds through `TreeBuilder` (`src/tree.rs`), which tracks the
  height of every node it holds and builds nothing once a node would pass
  `MAX_TREE_DEPTH` = 1,200: an overdeep tree is never built. `parse_limited` returns
  the tree or `ParseLimit::{MacroBudget, Depth}` when a limit was hit, so the library
  reports a limit instead of a half-parsed equation (`parse` returns an empty tree).
- **mitex-parser: token origins.** Every token enters the tree through one method that
  records its offset in the tree and, when its text is a slice of the input (tokens the
  lexer read, macro arguments, bodies of macros the input defines), its offset in the
  input, found from the slice's address. `parse_limited` returns these `TokenOrigin`s,
  from which the library maps tree offsets to source offsets without searching the text.
- **mitex-parser: a script at the start of an alignment cell or row has no base.**
  `item_list` kept the list's last attachable item across `&` and `\\`, so `a & ^2`
  and `a \\ ^2` attached the script to `a` (after a row break, setting it on the previous
  row); TeX gives it an empty base in the new cell. The last item is now forgotten after
  either separator.
- **mitex-parser: a command in a script keeps its nucleus.** `match_arguments` cleared the
  list's last item for the command's arguments and then read it to restore it, so it
  restored nothing: after `D_\mathbf{AB}` the `^{2}` found no nucleus and was set on an
  empty one after the subscript, where TeX sets both scripts on `D`. The last item is read
  before it is cleared.
- **mitex-lexer: a definition whose name it cannot define** is one error token, after the whole
  definition is read. `\newcommand{\end{matrix}}{y}` panicked (`\begin{…}` and `\end{…}` are one
  command-name token whose text is the environment's name, without the backslash the name was
  unwrapped for), and `\newcommand{R}{y}` or `\newenvironment{\end{m}}{y}{z}` dropped the
  definition in silence and set its body.
- **mitex-parser: a script whose first token takes what stands before it** (`x^\over`,
  `a & ^\limits`) panicked in rowan: the command wrapped the list while the script's node was open
  inside it. The command is now an error node there, so the message names it. In braces
  (`x^{a \over b}`) it is what it was.
- **mitex-spec: no rkyv.** The zero-copy archive format (`stream.rs`) is not used here;
  the specification is read from JSON (`../../mitex-specs/default-spec.json`).
- **mitex-glob:** upstream's reference copy of the glob matcher (`src/origin`) is
  dropped; it is not compiled.

`../../mitex-specs/` is mitex's Typst scope (`packages/mitex/specs`) at the same commit,
with its licence and the library's changes to `latex/standard.typ`. `\pmod`'s definition
writes its `mod` as `op(#[mod])`, the same operator as Typst's predefined `mod` but made
from text with a position in the file, so that the library can attribute its letters to the
command (Typst's predefined operators are detached content). The commands LaTeX sets as
characters Palladion Math draws at private-use code points map to those (its change 9),
among them `\not`, a symbol as in LaTeX (the negation slash) where mitex's is a command
that cancels its argument. `regen_spec.py` there regenerates the JSON the parser
reads. Two command shapes are overridden at load time in `src/spec.rs` (the extensible
arrows' optional argument), not in these files.
