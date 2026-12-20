//! The provenance emitter: LaTeX math (mitex's syntax tree) to Typst math markup with a
//! source map from every emitted byte range to the LaTeX syntax element that produced it.
//!
//! Forked from mitex-rs/mitex crates/mitex/src/converter.rs at
//! 23ab8dffda5c94f0b69350a060020102a097dc36 (Apache-2.0, ../vendor/mitex/LICENSE) through
//! P1.S2's spike (`spikes/s2/typeset/src/emitter.rs` at c709ff2). Beyond upstream:
//! - the sink records the source map, and an offset map takes CST offsets back to the
//!   LaTeX source (mitex's lexer is not offset-faithful);
//! - mark-synthesizing commands (fractions, radicals, braces, delimiters, operators,
//!   lone symbols) are emitted as native Typst calls, so the marks they draw carry a span
//!   at the call site (C1 FD13);
//! - TeX's spacing and the closed list of S2 3.5, as decided by `texspace`.
use core::fmt;
use std::fmt::Write;

use mitex_parser::spec::*;

use mitex_parser::syntax::CmdItem;
use mitex_parser::syntax::EnvItem;
use mitex_parser::syntax::FormulaItem;
use mitex_parser::syntax::SyntaxNode;
use rowan::ast::AstNode;
use crate::texspace::Style;

/// One source-map record: Typst output bytes [t0, t1) were produced while converting the
/// LaTeX syntax element at [l0, l1) of kind `kind`.
#[derive(Debug, Clone, serde::Serialize)]
pub struct SpanRec {
    pub t0: u32,
    pub t1: u32,
    pub l0: u32,
    pub l1: u32,
    pub kind: String,
}

#[derive(Default)]
pub struct Out {
    pub buf: String,
    pub map: Vec<SpanRec>,
}

impl fmt::Write for Out {
    fn write_str(&mut self, s: &str) -> fmt::Result {
        self.buf.push_str(s);
        Ok(())
    }
}

#[derive(Debug, Clone, Copy, Default)]
pub enum LaTeXMode {
    #[default]
    Text,
    Math,
}

#[derive(Debug, Clone, Copy, Default)]
enum LaTeXEnv {
    #[default]
    // Text mode
    None,
    Figure,
    Table,
    Itemize,
    Enumerate,
    // Math mode
    Math,
    Matrix,
    Cases,
    SubStack,
    MathCurlyGroup,
}

pub struct Converter {
    mode: LaTeXMode,
    /// TeX's space factor in a run of text: after a sentence's end or a colon (2000 or
    /// more) the next space is wider by the font's extra space
    sf: u32,
    /// the paragraph boxes set so far (`Converted::paragraphs`)
    paragraphs: Vec<SetParagraph>,
    /// the runs of text set from TFM metrics so far (`Converted::text_boxes`)
    text_boxes: Vec<(u32, crate::texpar::TextBox)>,
    /// the LaTeX source and its offset map, which a run of text is read from
    /// (`tfm_text`)
    source: Option<(String, OffsetMap)>,
    /// where the last text box's markup ends: whitespace of the source that the markup
    /// would set right after it (a group's leading space, a line's end) is dropped there
    text_end: Option<usize>,
    env: LaTeXEnv,
    // indent for itemize and enumerate
    indent: usize,
    // label for block equation
    label: Option<String>,
    // skip the space at the beginning of the line
    skip_next_space: bool,
    // TeX spacing decisions (texspace)
    tex: crate::texspace::Decisions,
    // S2: suppress source whitespace right after a text-mode command
    after_text: bool,
    // alignment points seen in the current row of an aligned block (amsmath's column pairs)
    align_amp: usize,
    // where the last row strut ends: whitespace right after it is dropped
    strut_end: Option<usize>,
    // in an amsmath matrix whose rows carry the array strut
    matrix_strut: bool,
    // text mode: the last `'` written as ’, its source end and its place in the output,
    // so that a `'` right after it makes the pair one ” (TeX's ligature)
    last_quote: Option<(u32, usize)>,
    // a TeX parameter assignment (`\hyphenpenalty=10000`) waiting for its value: the
    // parameter's name and whether the value is a dimension
    pending_param: Option<(&'static str, bool)>,
    // the source (CST) ranges of the `''` ligatures written
    ligatures: Vec<(u32, u32)>,
    // inside a math alphabet that leaves lowercase Greek in the math italic (`\mathbf`,
    // `\mathrm`, ...): fontmath.ltx's codes for those letters name no variable family
    italic_greek: bool,
    // inside `\boldsymbol` or `\pmb`: the bold math version, whose math italic is cmmib
    bold_math: bool,
}

/// (Typst turns whitespace next to a box in math into a word space, so a strut is a call
/// that ends where the row's first atom starts, and the whitespace after it is dropped.)
/// TeX's row model for amsmath's `aligned` family and Manim's `align*` bodies: every row
/// carries `\strut` (0.7 and 0.3 of the 12pt baselineskip at 10pt), and `\jot` (3pt)
/// separates rows; with the document's 0.3em leading, rows whose content fits the strut
/// sit 1.5em apart, as in TeX. Taller rows are 0.3em apart where TeX's `\lineskip` puts
/// 0.4em.
const ALIGN_STRUT: &str = "pldnstrut()";
/// amsmath's `cases` is an `array` with `\arraystretch` 1.2: struts 1.2 times the above,
/// and rows abut (Typst's gap is set to zero).
const CASES_STRUT: &str = "pldnarraystrut()";
/// The depths of the struts of an array row (`\@arstrut`, 0.3 of the 12pt baselineskip)
/// and of a `cases` row (\arraystretch 1.2), in em.
const ARRAY_STRUT_DEPTH: f64 = 0.36;
const CASES_STRUT_DEPTH: f64 = 0.432;
/// Between column pairs of `aligned` (`\minalignsep`) and between the columns of `cases`
/// (`@{\quad}`).
const COLUMN_SEP: &str = "&#h(1em) ";
/// cmr10's extra space (its `\fontdimen7`, 1.11111pt) in em: what TeX adds to a space
/// after a sentence's end or a colon under `\nonfrenchspacing`.
const EXTRA_SPACE: f64 = 1.0 / 9.0;

impl Converter {
    fn new(mode: LaTeXMode) -> Self {
        Self {
            mode,
            env: LaTeXEnv::default(),
            indent: 0,
            label: None,
            skip_next_space: true,
            tex: crate::texspace::Decisions::default(),
            after_text: false,
            align_amp: 0,
            strut_end: None,
            matrix_strut: false,
            last_quote: None,
            pending_param: None,
            ligatures: Vec::new(),
            paragraphs: Vec::new(),
            text_boxes: Vec::new(),
            source: None,
            text_end: None,
            sf: 1000,
            italic_greek: false,
            bold_math: false,
        }
    }

    #[must_use]
    fn enter_mode(&mut self, context: LaTeXMode) -> LaTeXMode {
        let prev = self.mode;
        self.mode = context;
        if matches!(context, LaTeXMode::Text) && !matches!(prev, LaTeXMode::Text) {
            // a box of text begins at the normal space factor
            self.sf = 1000;
        }
        prev
    }

    fn exit_mode(&mut self, prev: LaTeXMode) {
        self.mode = prev;
    }

    #[must_use]
    fn enter_env(&mut self, context: LaTeXEnv) -> LaTeXEnv {
        let prev = self.env;
        self.env = context;
        if matches!(self.env, LaTeXEnv::Itemize | LaTeXEnv::Enumerate) {
            self.indent += 2;
        }
        prev
    }

    fn exit_env(&mut self, prev: LaTeXEnv) {
        if matches!(self.env, LaTeXEnv::Itemize | LaTeXEnv::Enumerate) {
            self.indent -= 2;
        }
        self.env = prev;
    }
}

// fn empty_node() -> GreenNode {
//     rowan::GreenNode::new(LatexSyntaxKind::TEXT.into(), [])
// }

use mitex_parser::syntax::SyntaxElement as LatexSyntaxElem;
use mitex_parser::syntax::SyntaxKind as LatexSyntaxKind;
// use mitex_parser::syntax::SyntaxNode as LatexSyntaxNode;

#[derive(Debug)]
enum ConvertError {
    Fmt(fmt::Error),
    Str(String),
    /// Typst refused a document the emitter compiled to measure (a paragraph's pieces).
    Compile(String),
}

impl fmt::Display for ConvertError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Self::Fmt(e) => write!(f, "fmt: {}", e),
            Self::Str(e) => write!(f, "error: {}", e),
            Self::Compile(e) => write!(f, "{}", e),
        }
    }
}

impl From<fmt::Error> for ConvertError {
    fn from(e: fmt::Error) -> Self {
        Self::Fmt(e)
    }
}

impl From<String> for ConvertError {
    fn from(e: String) -> Self {
        Self::Str(e)
    }
}

impl From<&str> for ConvertError {
    fn from(e: &str) -> Self {
        Self::Str(e.to_owned())
    }
}

impl Converter {
    fn convert(
        &mut self,
        f: &mut Out,
        elem: LatexSyntaxElem,
        spec: &CommandSpec,
    ) -> Result<(), ConvertError> {
        let t0 = f.buf.len() as u32;
        let r = elem.text_range();
        let kind = format!("{:?}", elem.kind());
        self.convert_elem(f, elem, spec)?;
        let t1 = f.buf.len() as u32;
        if t1 > t0 {
            f.map.push(SpanRec { t0, t1, l0: r.start().into(), l1: r.end().into(), kind });
        }
        Ok(())
    }

    fn convert_elem(
        &mut self,
        f: &mut Out,
        elem: LatexSyntaxElem,
        spec: &CommandSpec,
    ) -> Result<(), ConvertError> {
        use LatexSyntaxKind::*;

        // read as a command's value (a kern's length, a row's `[skip]`; texspace): written
        // by the command, not as text. A run of text the value ends inside goes on, its
        // words cut where the value ends.
        let range = elem.text_range();
        if self.tex.consumed_at(range.start().into()).is_some_and(|end| u32::from(range.end()) <= end) {
            return Ok(());
        }
        match elem.kind() {
            TokenWhiteSpace => {}
            // TeX skips the end of a line after a control word, and the next line's
            // indentation with it
            TokenLineBreak if matches!(self.mode, LaTeXMode::Text) && self.skip_next_space => return Ok(()),
            _ => {
                self.skip_next_space = false;
            }
        }
        if matches!(elem.kind(), TokenWhiteSpace | TokenLineBreak) && self.strut_end == Some(f.buf.len()) {
            return Ok(());
        }
        if let Some((name, dimen)) = self.pending_param {
            // a parameter's value in a run of text outside a paragraph box, which no
            // paragraph reads: taken from the text and dropped
            match elem.kind() {
                TokenWhiteSpace | TokenLineBreak => return Ok(()),
                TokenWord => {
                    let text = elem.as_token().unwrap().text().to_string();
                    let Some((_, used)) = crate::textmode::parameter_value(&text, dimen) else {
                        if text.chars().all(|c| c == '=') {
                            return Ok(());
                        }
                        Err(format!("\\{name} needs a value"))?
                    };
                    self.pending_param = None;
                    self.skip_next_space = true;
                    if used < text.len() {
                        write_text_word(f, &text[used..], u32::from(elem.text_range().start()) + used as u32)?;
                        self.skip_next_space = false;
                    }
                    return Ok(());
                }
                _ => Err(format!("\\{name} needs a value"))?,
            }
        }
        if !matches!(elem.kind(), TokenWhiteSpace | TokenLineBreak) && !matches!(elem.kind(), ClauseArgument) {
            self.after_text = false;
        }
        let ext_key: u32 = elem.text_range().start().into();
        if matches!(self.mode, LaTeXMode::Math) {
            // before the outermost element that starts at the atom
            if let Some(w) = self.tex.gap.remove(&ext_key) {
                write!(f, "#h({w:.6}em) ")?;
            }
            if let Some(w) = self.tex.space.get(&ext_key).copied() {
                // the space itself, not a command whose first argument starts with it (an
                // infix `\over` holds what precedes it: `{\, 0 \over 0}`)
                let own = match &elem {
                    rowan::NodeOrToken::Node(n) => !n.children().any(|c| c.kind() == ClauseArgument),
                    rowan::NodeOrToken::Token(_) => true,
                };
                if own && matches!(elem.kind(), ItemCmd | TokenCommandSym | TokenTilde) {
                    write!(f, "#h({:.6}em) ", w)?;
                    return Ok(());
                }
            }
        }
        match elem.kind() {
            TokenError => Err(match elem {
                LatexSyntaxElem::Node(node) => format!("error unexpected: {:?}", node.text()),
                LatexSyntaxElem::Token(token) => format!("error unexpected: {:?}", token.text()),
            })?,
            ItemLR | ClauseArgument | ScopeRoot | ItemText | ItemBracket | ItemParen => {
                for child in elem.as_node().unwrap().children_with_tokens() {
                    self.convert(f, child, spec)?;
                }
            }
            ItemFormula => {
                self.convert_formula(f, elem, spec)?;
                self.sf = 1000;
            }
            ItemCurly => {
                self.convert_curly_group(f, elem, spec)?;
            }
            ClauseLR if matches!(self.mode, LaTeXMode::Text) => {
                Err("\\left and \\right are not supported in text mode")?;
            }
            ClauseLR => {
                self.convert_clause_lr(f, elem, spec)?;
            }
            ItemAttachComponent => {
                self.convert_attach_component(f, elem, spec)?;
            }
            ClauseCommandName => Err("command name outside of command".to_owned())?,
            ItemBegin | ItemEnd => Err("clauses outside of environment".to_owned())?,
            TokenWord => {
                if matches!(self.mode, LaTeXMode::Math) {
                    // break up words into individual characters and add a space
                    let text = elem.as_token().unwrap().text().to_string();
                    let base: u32 = elem.text_range().start().into();
                    for (off, prev) in text.char_indices() {
                        if self.tex.consumed_at(base + off as u32).is_some() {
                            continue;
                        }
                        let cls = self.tex.class.get(&(base + off as u32)).copied();
                        let rel = self.tex.script_rel.contains(&(base + off as u32));
                        if rel {
                            f.write_str("scripts(")?;
                        }
                        if let Some(c) = cls {
                            write!(f, "class(\"{}\", ", c)?;
                        }
                        let t0 = f.buf.len() as u32;
                        f.write_char(prev)?;
                        let t1 = f.buf.len() as u32;
                        if cls.is_some() {
                            // as in wrap_class: a lone symbol argument would be cast to a
                            // Symbol without a span; `#none` keeps it content, attributed
                            f.write_str(" #none)")?;
                        }
                        if rel {
                            // (a lone symbol argument would lose its span, as in wrap_class)
                            f.write_str(if cls.is_some() { ")" } else { " #none)" })?;
                        }
                        let l0 = base + off as u32;
                        f.map.push(SpanRec { t0, t1, l0, l1: l0 + prev.len_utf8() as u32, kind: "Char".into() });
                        f.write_char(' ')?;
                    }
                } else {
                    let text = elem.as_token().unwrap().text().to_string();
                    let base: u32 = elem.text_range().start().into();
                    let cut = self.tex.consumed_at(base).map_or(0, |end| (end - base) as usize);
                    let text = text[cut..].to_string();
                    write_text_word(f, &text, base + cut as u32)?;
                    self.sf = text.chars().fold(self.sf, |sf, c| crate::textmode::space_factor(sf, crate::textmode::sfcode(c)));
                }
            }
            // do nothing
            TokenLBrace | TokenRBrace | TokenDollar | TokenBeginMath | TokenEndMath
            | TokenComment | ItemBlockComment => {}
            // space identical
            TokenWhiteSpace => {
                if matches!(self.mode, LaTeXMode::Math) && (self.after_text || self.text_end == Some(f.buf.len())) {
                    return Ok(());
                }
                // indent for itemize and enumerate
                if self.skip_next_space {
                    self.skip_next_space = false;
                    return Ok(());
                }
                if matches!(self.mode, LaTeXMode::Text) && text_edge(&elem) {
                    // TeX's \hbox keeps a space at its start or end as glue; Typst's box
                    // trims a paragraph's edge spaces, but not the face's no-break space
                    f.write_char('~')?;
                } else {
                    write!(f, "{}", elem.as_token().unwrap().text())?;
                }
                if matches!(self.mode, LaTeXMode::Text) && self.sf >= 2000 {
                    // the extra space after a sentence's end or a colon (cmr10's, in em)
                    write!(f, "#h({:.6}em);", EXTRA_SPACE)?;
                }
            }
            TokenLineBreak => {
                // TeX ignores a line's end in math; after a text box the markup would set it
                // as a space
                if matches!(self.mode, LaTeXMode::Math) && self.text_end == Some(f.buf.len()) {
                    return Ok(());
                }
                write!(f, "{}", elem.as_token().unwrap().text())?;
                let after_space = elem.prev_sibling_or_token().is_some_and(|p| p.kind() == TokenWhiteSpace);
                if matches!(self.mode, LaTeXMode::Text) && self.sf >= 2000 && !after_space {
                    // a line's end is a space: after a sentence's end, the wider one
                    write!(f, "#h({:.6}em);", EXTRA_SPACE)?;
                }
                // indent for itemize and enumerate
                for _ in 0..self.indent {
                    f.write_char(' ')?;
                }
                self.skip_next_space = true;
            }
            // escapes
            TokenApostrophe if matches!(self.mode, LaTeXMode::Text) => {
                // TeX's closing quotes: `'` is ’, and `''` one ” whose record spans both
                // tokens. The parser nests a run of apostrophes as primes, so the pair is
                // found in the output: a `'` that starts where the last one ended, with
                // nothing written since.
                let r = elem.text_range();
                let (s, e): (u32, u32) = (r.start().into(), r.end().into());
                const CLOSE: char = '\u{2019}';
                if let Some((end, pos)) = self.last_quote.take() {
                    if end == s && pos + CLOSE.len_utf8() == f.buf.len() {
                        f.buf.replace_range(pos.., "\u{201d}");
                        if let Some(rec) = f.map.iter_mut().rev().find(|m| m.t0 as usize == pos && m.kind == "TokenApostrophe") {
                            rec.l1 = e;
                            self.ligatures.push((rec.l0, e));
                        }
                        return Ok(());
                    }
                }
                self.last_quote = Some((e, f.buf.len()));
                f.write_char(CLOSE)?;
            }
            // a prime in a superscript (convert_primed_scripts); U+2032, not Typst's `'`
            TokenApostrophe => {
                f.write_char('\u{2032}')?;
            }
            TokenComma => {
                f.write_str("\\,")?;
            }
            TokenSlash => {
                f.write_str("\\/")?;
            }
            TokenCaret => {
                f.write_str("\\^")?;
            }
            TokenUnderscore => {
                f.write_str("\\_")?;
            }
            TokenHash => {
                f.write_str("\\#")?;
            }
            TokenAsterisk => {
                // fontmath.ltx: in math, `*` is cmsy's '003, the asterisk operator, in the
                // class texspace gives it (rule 5 makes it ordinary after another operator)
                if matches!(self.mode, LaTeXMode::Math) {
                    let at = f.buf.len();
                    f.write_str("\u{2217} ")?;
                    self.wrap_class(f, at, ext_key);
                } else {
                    f.write_str("\\*")?;
                }
            }
            TokenAtSign => {
                f.write_str("\\@")?;
            }
            TokenDitto => {
                f.write_str("\\\"")?;
            }
            TokenSemicolon => {
                f.write_str("\\;")?;
            }
            TokenLParen => {
                f.write_str("\\(")?;
            }
            TokenRParen => {
                f.write_str("\\)")?;
            }
            TokenLBracket => {
                f.write_str("\\[")?;
            }
            TokenRBracket => {
                f.write_str("\\]")?;
            }
            TokenTilde => {
                if matches!(self.mode, LaTeXMode::Math) {
                    f.write_str("space.nobreak ")?;
                } else {
                    // TeX's tie: an interword space that is not a break; Typst's `~` is the
                    // face's no-break space (a backslash would make it a literal tilde)
                    f.write_char('~')?;
                }
            }
            TokenAmpersand => match self.env {
                LaTeXEnv::Matrix => f.write_str("zws ,")?,
                LaTeXEnv::Cases => f.write_str(COLUMN_SEP)?,
                LaTeXEnv::Math | LaTeXEnv::None if matches!(self.mode, LaTeXMode::Math) => {
                    // the second, fourth, ... point of a row starts a new column pair
                    self.align_amp += 1;
                    f.write_str(if self.align_amp % 2 == 0 { COLUMN_SEP } else { "&" })?;
                    // the second column's `{}` and the space after it (texspace); the
                    // explicit space also keeps Typst from spacing across the point
                    let at: u32 = elem.text_range().start().into();
                    if let Some(w) = self.tex.glue.get(&at) {
                        write!(f, "#h({w:.6}em) ")?;
                    }
                }
                _ => f.write_str("&")?,
            },
            ItemNewLine => {
                // a final `\\` starts no row in TeX: no strut for it (its `[skip]` is not a row)
                let more = std::iter::successors(elem.next_sibling_or_token(), |e| e.next_sibling_or_token()).any(|e| {
                    !e.kind().is_trivia()
                        && !matches!(e.kind(), ItemEnd | ItemNewLine)
                        && self.tex.consumed_at(e.text_range().start().into()).is_none()
                });
                // in a run of text (`\text{a\\b}` in a matrix cell) a line break, whatever
                // environment the run is in
                let env = if matches!(self.mode, LaTeXMode::Text) { LaTeXEnv::None } else { self.env };
                // amsmath's `\\[len]`: in the aligned family (`\math@cr`) a skip below the
                // row, `\noalign{\vskip len}`; in an array (matrices, cases) a positive one
                // deepens the row's strut by it (`\@xargarraycr`: the row's depth is at least
                // the strut's plus len), a negative one is the skip. The vendored layout adds
                // a `pldnrowskip` to the row's depth.
                let skip = self.tex.rowskip.get(&ext_key).copied().unwrap_or(0.0);
                if skip.is_nan() {
                    Err("\\\\[…]: not a length the library reads")?;
                }
                // (after the last row too: the skip is below it, inside the environment's box)
                if skip != 0.0 && matches!(self.mode, LaTeXMode::Math) {
                    match env {
                        LaTeXEnv::Matrix | LaTeXEnv::Cases if skip > 0.0 => {
                            let strut = if matches!(env, LaTeXEnv::Cases) { CASES_STRUT_DEPTH } else { ARRAY_STRUT_DEPTH };
                            write!(f, "#pldndepth({:.6}em) ", strut + skip)?;
                        }
                        LaTeXEnv::MathCurlyGroup => {}
                        _ => write!(f, "#pldnrowskip({skip:.6}em) ")?,
                    }
                }
                match env {
                    LaTeXEnv::Matrix => {
                        f.write_str("zws ;")?;
                        if more && self.matrix_strut {
                            f.write_str(ALIGN_STRUT)?;
                            self.strut_end = Some(f.buf.len());
                        }
                    }
                    LaTeXEnv::Cases => {
                        f.write_str(",")?;
                        if more {
                            f.write_str(CASES_STRUT)?;
                self.strut_end = Some(f.buf.len());
                        }
                    }
                    LaTeXEnv::MathCurlyGroup => {}
                    LaTeXEnv::Math | LaTeXEnv::None if matches!(self.mode, LaTeXMode::Math) => {
                        f.write_str("\\ ")?;
                        self.align_amp = 0;
                        if more {
                            f.write_str(ALIGN_STRUT)?;
                self.strut_end = Some(f.buf.len());
                        }
                    }
                    _ => f.write_str("\\ ")?,
                }
            }
            TokenCommandSym => {
                let pad = self.pad_before(f, ext_key)?;
                let at = f.buf.len();
                self.convert_command_sym(f, elem, spec)?;
                self.wrap_class(f, at, ext_key);
                self.wrap_scripts(f, at, ext_key);
                self.pad_after(f, pad)?;
            }
            ItemCmd => {
                let cmd = CmdItem::cast(elem.as_node().unwrap().clone()).unwrap();
                let name = cmd.name_tok().unwrap();
                let name = name.text();
                // remove prefix \
                let name = &name[1..];

                match name {
                    "item" => {
                        self.convert_command_item(f)?;
                    }
                    "label" => {
                        self.convert_command_label(f, &cmd)?;
                    }
                    "parbox" => {
                        self.convert_parbox(f, &elem, spec)?;
                    }
                    "includegraphics" => {
                        self.convert_command_includegraphics(f, &cmd)?;
                    }
                    // TODO(testset): replace this preamble-only no-op with proper
                    // command/environment disambiguation for \array.
                    "array" => {}
                    "color" | "textcolor" | "colorbox" => {
                        self.convert_command_color(f, &cmd, spec)?;
                    }
                    _ => {
                        let zero_arg = !cmd.syntax().children().any(|c| c.kind() == ClauseArgument);
                        let pad = if zero_arg { self.pad_before(f, ext_key)? } else { None };
                        let at = f.buf.len();
                        self.convert_normal_command(f, elem, spec)?;
                        if zero_arg {
                            self.wrap_class(f, at, ext_key);
                        }
                        // (a relation with arguments too: `\mathrel{…}`, `\bigm|`)
                        self.wrap_scripts(f, at, ext_key);
                        self.pad_after(f, pad)?;
                    }
                }
            }
            ItemEnv => {
                // amsmath's environments set their cells in text style (display for the
                // aligned family) whatever the context (texspace). Typst sets a matrix's cells
                // one style below the matrix's, so outside display style the environment is
                // set in display style. (smallmatrix, \scriptstyle in any context, keeps its
                // own form; texspace records no style for it.)
                let lift = matches!(self.mode, LaTeXMode::Math)
                    && self.tex.style.contains_key(&u32::from(elem.text_range().start()));
                if lift {
                    f.write_str("display(")?;
                }
                self.convert_env(f, elem, spec)?;
                if lift {
                    f.write_str(") ")?;
                }
            }
            ItemTypstCode => {
                write!(f, "{}", elem.as_node().unwrap().text())?;
            }
        };

        Ok(())
    }

    /// Convert formula like `$x$` or `$$x$$`
    fn convert_formula(
        &mut self,
        f: &mut Out,
        elem: LatexSyntaxElem,
        spec: &CommandSpec,
    ) -> Result<(), ConvertError> {
        let formula = FormulaItem::cast(elem.as_node().unwrap().clone()).unwrap();
        if !formula.is_valid() {
            Err("formula is not valid".to_owned())?
        }
        if matches!(self.mode, LaTeXMode::Text) {
            if formula.is_inline() {
                f.write_str("#math.equation(block: false, $")?;
            } else {
                f.write_str("$ ")?;
            }
        }
        let prev = self.enter_mode(LaTeXMode::Math);
        for child in elem.as_node().unwrap().children_with_tokens() {
            self.convert(f, child, spec)?;
        }
        self.exit_mode(prev);
        if matches!(self.mode, LaTeXMode::Text) {
            if formula.is_inline() {
                f.write_str("$);")?;
            } else {
                f.write_str(" $")?;
            }
        }
        Ok(())
    }

    /// Convert curly group like `{abc}`
    fn convert_curly_group(
        &mut self,
        f: &mut Out,
        elem: LatexSyntaxElem,
        spec: &CommandSpec,
    ) -> Result<(), ConvertError> {
        use LatexSyntaxKind::*;
        // deal with case like `\begin{pmatrix}x{\\}x\end{pmatrix}`
        let mut prev = LaTeXEnv::None;
        let mut enter_new_env = false;
        // hack for \substack{abc \\ bcd}
        if matches!(self.mode, LaTeXMode::Math) && !matches!(self.env, LaTeXEnv::SubStack) {
            prev = self.enter_env(LaTeXEnv::MathCurlyGroup);
            enter_new_env = true;
        }
        // a group in text mode that holds a font declaration (`{\small …}`, `{\bf …}`)
        // is a Typst content block, which ends the declaration's set rule where TeX's
        // group ends it
        let scoped = matches!(self.mode, LaTeXMode::Text)
            && elem.as_node().unwrap().children().any(|c| c.kind() == ItemCmd && text_declaration(&c).is_some());
        if scoped {
            f.write_str("#[")?;
        }
        // A bare math group is one ordinary atom to its neighbours, its atoms spaced among
        // themselves (texspace's `boxed_group`): Typst would space them from the group's
        // neighbours by their own classes (`1{,}000`, `4{:}58`, `a{=}b`).
        let boxed = matches!(self.mode, LaTeXMode::Math) && self.tex.boxed_group.contains(&elem.text_range().start().into());
        let at = if boxed { open_box(f) } else { 0 };
        // whether to add zws for empty curly group
        let mut zws = true;
        for child in elem.as_node().unwrap().children_with_tokens() {
            match &child.kind() {
                TokenWhiteSpace | TokenLineBreak | TokenLBrace | TokenRBrace => {}
                _ => {
                    zws = false;
                }
            }
            self.convert(f, child, spec)?;
        }
        // `{}` in a run of text, not a command's empty argument (`\~{}`)
        if matches!(self.mode, LaTeXMode::Text) && empty_group(&elem) {
            f.write_str(GROUP_BOUNDARY)?;
        }
        if boxed {
            close_box(f, at);
        }
        if matches!(self.mode, LaTeXMode::Math) {
            if zws {
                // deal with case like `{}_1^2x_3^4`
                f.write_str("zws ")?;
            }
            if enter_new_env {
                self.exit_env(prev);
            }
        }
        if scoped {
            f.write_str("]")?;
        }
        Ok(())
    }

    /// Convert \left and \right
    fn convert_clause_lr(
        &mut self,
        f: &mut Out,
        elem: LatexSyntaxElem,
        spec: &CommandSpec,
    ) -> Result<(), ConvertError> {
        let name_and_args = elem
            .as_node()
            .unwrap()
            .children_with_tokens()
            .collect::<Vec<_>>();
        let name = name_and_args[0].as_token().unwrap().text();
        // remove prefix \
        let name = &name[1..];
        let args = name_and_args[1..].to_owned();
        if name == "left" {
            // lr at its default size takes TeX's delimiter rule (rule 19; the vendored
            // typst-layout's fenced.rs), as amsmath's fenced environments do below.
            f.write_str("pldnlr(")?;
        }
        for arg in args {
            match arg {
                LatexSyntaxElem::Node(node) => {
                    self.convert(f, LatexSyntaxElem::Node(node), spec)?;
                }
                LatexSyntaxElem::Token(token) => match token.kind() {
                    LatexSyntaxKind::TokenWord if token.text() == "." => {}
                    _ => self.convert(f, rowan::NodeOrToken::Token(token), spec)?,
                },
            }
            // add space
            f.write_char(' ')?;
        }
        if name == "right" {
            f.write_char(')')?;
        }
        Ok(())
    }

    /// Convert attach component like `x_1^2`
    fn convert_attach_component(
        &mut self,
        f: &mut Out,
        elem: LatexSyntaxElem,
        spec: &CommandSpec,
    ) -> Result<(), ConvertError> {
        if matches!(self.mode, LaTeXMode::Math) && self.convert_primed_scripts(f, &elem, spec)? {
            return Ok(());
        }
        if matches!(self.mode, LaTeXMode::Math) {
            // if there is already a base, if not, we need to add zws, like `_1^2`
            let mut based = false;
            // is the first non-empty element
            let mut first = true;
            for child in elem.as_node().unwrap().children_with_tokens() {
                if first {
                    let kind = child.as_token().map(|n| n.kind());
                    // the underscore _ or caret ^ is the split point
                    if matches!(
                        kind,
                        Some(LatexSyntaxKind::TokenUnderscore | LatexSyntaxKind::TokenCaret)
                    ) {
                        if !based {
                            f.write_str("zws")?;
                        }
                        write!(f, "{}(", child.as_token().unwrap().text())?;
                        first = false;
                        continue;
                    } else if !matches!(kind, Some(LatexSyntaxKind::TokenWhiteSpace)) {
                        based = true;
                    }
                    if child.kind() == LatexSyntaxKind::ClauseArgument {
                        self.convert_nucleus(f, child, spec)?;
                        continue;
                    }
                }
                self.convert(f, child, spec)?;
            }
            if !first {
                f.write_char(')')?;
            }
        } else {
            // convert directly in text mode
            for child in elem.as_node().unwrap().children_with_tokens() {
                self.convert(f, child, spec)?;
            }
        }
        Ok(())
    }

    /// A script's nucleus (the base argument of an attach component). A braced group that
    /// is not a lone ordinary atom is one box in TeX (texspace's `boxed_nucleus`): an
    /// ordinary atom whose scripts sit on the box. Typst would attach the script to the
    /// group's last atom, set a relation's as limits (`{=}^2`), or, after a script inside
    /// the group (`{p'}^2`), attach it to that script's argument, drawing its parentheses;
    /// `class` makes the group one ordinary item.
    fn convert_nucleus(&mut self, f: &mut Out, arg: LatexSyntaxElem, spec: &CommandSpec) -> Result<(), ConvertError> {
        // (the group itself: a nested script's base starts at the same offset)
        let boxed = arg.as_node().is_some_and(|n| {
            let mut kids = n.children_with_tokens().filter(|c| !c.kind().is_trivia());
            match (kids.next(), kids.next()) {
                (Some(g), None) => g.kind() == LatexSyntaxKind::ItemCurly && self.tex.boxed_nucleus.contains(&g.text_range().start().into()),
                _ => false,
            }
        });
        let at = if boxed { open_box(f) } else { 0 };
        self.convert(f, arg, spec)?;
        if boxed {
            close_box(f, at);
        }
        Ok(())
    }

    /// TeX's primes (LaTeX's `\prime@s`): `'` is `^{\prime}`, a superscript prime of the
    /// nucleus in the script font, and a run of them takes a following `^{…}` into the same
    /// superscript (`f''^2` is `f^{\prime\prime 2}`); a subscript before or after them
    /// belongs to the same nucleus (`x_0'` and `x'_0` are `x^{\prime}_0`). mitex nests the
    /// components (each prime's base is what came before it), so a chain holding a prime
    /// is emitted as `base^(′…)_(…)`: the base, then one superscript of the primes and
    /// superscripts in source order, then one subscript. Each `′` is the apostrophe's
    /// character, so that it keeps the apostrophe's span. Returns Ok(false) for a chain
    /// with no prime.
    fn convert_primed_scripts(&mut self, f: &mut Out, elem: &LatexSyntaxElem, spec: &CommandSpec) -> Result<bool, ConvertError> {
        use LatexSyntaxKind::*;
        let Some(node) = elem.as_node() else { return Ok(false) };
        // The chain, outermost first: each component's operator and its base argument.
        let mut chain: Vec<SyntaxNode> = Vec::new();
        let mut cur = node.clone();
        let base = loop {
            chain.push(cur.clone());
            let Some(arg) = cur.first_child().filter(|a| a.kind() == ClauseArgument) else { break None };
            let mut kids = arg.children_with_tokens().filter(|c| !c.kind().is_trivia());
            match (kids.next(), kids.next()) {
                (Some(rowan::NodeOrToken::Node(n)), None) if n.kind() == ItemAttachComponent => cur = n,
                _ => break Some(arg),
            }
        };
        chain.reverse();
        let op = |n: &SyntaxNode| {
            n.children_with_tokens()
                .find(|c| matches!(c.kind(), TokenApostrophe | TokenUnderscore | TokenCaret))
        };
        let mut primed = false;
        for c in &chain {
            match op(c).map(|t| t.kind()) {
                Some(TokenApostrophe) => primed = true,
                Some(_) => {}
                None => return Ok(false),
            }
        }
        if !primed {
            return Ok(false);
        }
        match base {
            Some(arg) => self.convert_nucleus(f, rowan::NodeOrToken::Node(arg), spec)?,
            None => f.write_str("zws")?,
        }
        for script in [TokenCaret, TokenUnderscore] {
            let mut open = false;
            for c in &chain {
                let Some(t) = op(c) else { continue };
                let k = t.kind();
                if k != script && !(script == TokenCaret && k == TokenApostrophe) {
                    continue;
                }
                if !open {
                    f.write_str(if script == TokenCaret { "^(" } else { "_(" })?;
                    open = true;
                }
                if k == TokenApostrophe {
                    self.convert(f, t, spec)?;
                    f.write_char(' ')?;
                } else {
                    for k in c.children_with_tokens().skip_while(|k| k.kind() != script).skip(1) {
                        self.convert(f, k, spec)?;
                    }
                }
            }
            if open {
                f.write_char(')')?;
            }
        }
        Ok(true)
    }

    /// Convert command symbol like `\alpha`
    fn convert_command_sym(
        &mut self,
        f: &mut Out,
        elem: LatexSyntaxElem,
        spec: &CommandSpec,
    ) -> Result<(), ConvertError> {
        let name = elem.as_token().unwrap().text();
        // remove prefix \
        let name = &name[1..];
        if matches!(self.mode, LaTeXMode::Text) {
            return match crate::textmode::symbol(name) {
                Some(sym) => self.write_text_symbol(f, sym),
                None => Err(format!("\\{name} is not supported in text mode").into()),
            };
        }
        // get cmd_shape and arg_shape from spec
        let cmd_shape = spec
            .get_cmd(name)
            .ok_or_else(|| format!("unknown command: \\{}", name))?;
        // typst alias name
        let typst_name = cmd_shape.alias.as_deref().unwrap_or(name);
        if self.composite(f, name, elem.text_range().start().into())? {
            return Ok(());
        }
        // S2: Typst's predefined operators are detached content; emit them as `op(...)`
        // calls so their glyphs carry a span in the equation file.
        if matches!(self.mode, LaTeXMode::Math) {
            if let Some((text, limits)) = typst_op(typst_name) {
                let style = self.style(elem.text_range().start().into());
                write_op(f, text, limits, style, None)?;
                return Ok(());
            }
        }
        // S2: a lone symbol identifier passed as a function argument reaches layout as
        // detached content (Typst casts the Symbol value without a span), so symbols are
        // emitted as their character, which keeps a span.
        if matches!(self.mode, LaTeXMode::Math) {
            if let Some(c) = typst_sym_char(typst_name) {
                if let Some(it) = self.italic_greek.then(|| math_italic(c, self.bold_math)).flatten() {
                    write!(f, "{it} ")?;
                    return Ok(());
                }
                if c.chars().count() == 1 && c.is_ascii() && !c.chars().next().unwrap().is_ascii_alphanumeric() {
                    write!(f, "\\{} ", c)?;
                } else {
                    write!(f, "{} ", c)?;
                }
                return Ok(());
            }
        }
        // write to output
        write!(f, "{}", typst_name)?;
        Ok(())
    }

    /// Convert command `\item` for itemize and enumerate
    fn convert_command_item(&mut self, f: &mut Out) -> Result<(), ConvertError> {
        if matches!(self.env, LaTeXEnv::Itemize | LaTeXEnv::Enumerate) {
            f.write_char('\n')?;
            for _ in 0..(self.indent - 2) {
                f.write_char(' ')?;
            }
            if matches!(self.env, LaTeXEnv::Itemize) {
                f.write_str("- ")?;
            } else {
                f.write_str("+ ")?;
            }
        } else {
            Err("item command outside of itemize or enumerate".to_owned())?;
        }
        Ok(())
    }

    /// Convert command `\label`
    fn convert_command_label(
        &mut self,
        f: &mut Out,
        cmd: &CmdItem,
    ) -> Result<(), ConvertError> {
        let arg = cmd.arguments().next().ok_or("\\label needs an argument")?;
        // remove { and } then trim
        let label = arg.text().to_string();
        let label = unbrace(&label).trim();
        match self.env {
            LaTeXEnv::None | LaTeXEnv::Itemize | LaTeXEnv::Enumerate => {
                if matches!(self.mode, LaTeXMode::Text) {
                    f.write_char('<')?;
                    f.write_str(label)?;
                    f.write_char('>')?;
                }
            }
            _ => {
                self.label = Some(label.to_string());
            }
        }
        Ok(())
    }

    /// Convert command `\includegraphics[width=0.5\textwidth]{example-image}`
    fn convert_command_includegraphics(
        &mut self,
        f: &mut Out,
        cmd: &CmdItem,
    ) -> Result<(), ConvertError> {
        let first_kind = |arg: &SyntaxNode| arg.first_child().map(|c| c.kind());
        let opt_arg = cmd.arguments().find(|arg| first_kind(arg) == Some(LatexSyntaxKind::ItemBracket));
        let arg = cmd
            .arguments()
            .find(|arg| first_kind(arg) == Some(LatexSyntaxKind::ItemCurly))
            .ok_or("\\includegraphics needs an argument")?;
        // remove { and } then trim
        let body = arg.text().to_string();
        let body = unbrace(&body).trim();
        f.write_str("#image(")?;
        // optional arguments
        if let Some(opt_arg) = opt_arg {
            let arg_text = opt_arg.text().to_string();
            let arg_text = unbrace(&arg_text).trim();
            // example: \includegraphics[width=0.5\textwidth, height=3cm,
            // angle=45]{example-image} split by comma and convert
            // to key-value pairs
            let args = arg_text.split(',').collect::<Vec<_>>();
            let args = args
                .iter()
                .map(|arg| {
                    let arg = arg.trim();
                    let arg = arg.split('=').collect::<Vec<_>>();
                    let key = arg[0].trim();
                    let value = if arg.len() == 2 { arg[1].trim() } else { "" };
                    (key, value)
                })
                .collect::<Vec<_>>();
            for (key, value) in args.iter() {
                if matches!(key, &"width" | &"height") {
                    f.write_str(key)?;
                    f.write_char(':')?;
                    f.write_char(' ')?;
                    if value.ends_with("\\textwidth") {
                        let value = value.trim_end_matches("\\textwidth");
                        f.write_str(value)?;
                        f.write_str(" * 100%")?;
                    } else if value.ends_with("\\textheight") {
                        let value = value.trim_end_matches("\\textheight");
                        f.write_str(value)?;
                        f.write_str(" * 100%")?;
                    } else {
                        f.write_str(value)?;
                    }
                    f.write_char(',')?;
                    f.write_char(' ')?;
                }
            }
        }
        // image path
        f.write_char('"')?;
        f.write_str(body)?;
        f.write_char('"')?;
        f.write_char(')')?;
        Ok(())
    }

    // \color, \textcolor, \colorbox commands
    fn convert_command_color(
        &mut self,
        f: &mut Out,
        cmd: &CmdItem,
        spec: &CommandSpec,
    ) -> Result<(), ConvertError> {
        let cmd_name = cmd
            .name_tok()
            .map(|t| t.text().to_string())
            .unwrap_or_default();
        let alias = spec
            .get_cmd(cmd_name.strip_prefix('\\').unwrap_or(""))
            .and_then(|s| s.alias.as_deref())
            .unwrap_or("mitexcolor");

        // Parse arguments: (model, color, body)
        let (model, color, body) = if cmd_name == "\\color" {
            let root = cmd.arguments().next().ok_or("\\color needs an argument")?;
            let mut iter = root.children_with_tokens().peekable();

            // Skip trivia
            while iter.peek().is_some_and(|e| e.kind().is_trivia()) {
                iter.next();
            }

            // Parse optional [model]
            // Check for TokenLBracket directly because in greedy mode,
            // optional args like [rgb] are not automatically grouped.
            let model = if iter
                .peek()
                .is_some_and(|e| e.kind() == LatexSyntaxKind::TokenLBracket)
            {
                iter.next(); // Eat '['
                let mut s = String::new();
                // Collect text until ']'
                // Use by_ref() to keep the iterator alive for subsequent use
                for e in iter.by_ref() {
                    if e.kind() == LatexSyntaxKind::TokenRBracket {
                        break;
                    }
                    match e {
                        LatexSyntaxElem::Node(n) => s.push_str(&n.text().to_string()),
                        LatexSyntaxElem::Token(t) => s.push_str(t.text()),
                    }
                }
                Some(s)
            } else {
                None
            };

            // Skip trivia after [model]
            while iter.peek().is_some_and(|e| e.kind().is_trivia()) {
                iter.next();
            }
            (model, iter.next(), iter.collect::<Vec<_>>())
        } else {
            // \textcolor, \colorbox
            let mut args = cmd.arguments();
            let first = args.next();

            // Check if the first argument is an optional [model]
            let is_model = first.as_ref().is_some_and(|n| {
                let t = n.text().to_string();
                t.starts_with('[') && t.ends_with(']') && t.len() >= 2
            });

            if is_model {
                let text = first.unwrap().text().to_string();
                // Remove brackets safely
                let model = text.get(1..text.len() - 1).map(String::from);
                (
                    model,
                    args.next().map(LatexSyntaxElem::Node),
                    args.map(LatexSyntaxElem::Node).collect::<Vec<_>>(),
                )
            } else {
                (
                    None,
                    first.map(LatexSyntaxElem::Node),
                    args.map(LatexSyntaxElem::Node).collect::<Vec<_>>(),
                )
            }
        };

        write!(f, "{}(", alias)?;

        // Arg 1: Model
        match model {
            Some(m) => write!(f, "[{}], ", m)?,
            None => f.write_str("none, ")?,
        }

        // Arg 2: Color
        f.write_char('[')?;
        if let Some(c) = color {
            let prev = self.enter_mode(LaTeXMode::Text);
            self.convert(f, c, spec)?;
            self.exit_mode(prev);
        } else {
            f.write_str("black")?;
        }
        f.write_str("]")?;
        f.write_char(')')?;

        // Arg 3: Body
        f.write_char('[')?;
        for elem in body {
            if matches!(self.mode, LaTeXMode::Math) {
                f.write_char('$')?;
                self.convert(f, elem, spec)?;
                f.write_char('$')?;
            } else {
                self.convert(f, elem, spec)?;
            }
        }
        f.write_char(']')?;
        if matches!(self.mode, LaTeXMode::Text) {
            f.write_char(';')?;
        }

        Ok(())
    }

    /// Symbols LaTeX composes from several characters, emitted as it composes them, every
    /// piece written here so that it keeps the command's span: the ellipses (`texspace`'s
    /// `Dots`), the long arrows and the negations built on a slash. Returns Ok(true) when
    /// handled.
    ///
    /// The pieces are written in the order TeX ships them out (the DVI order dvisvgm
    /// keeps), whatever their places: Manim's glyphs, which authors address by index, are
    /// in that order, and so are the library's items. A piece TeX sets over another (a
    /// slash before the relation it crosses) comes first when TeX sets it first.
    fn composite(&mut self, f: &mut Out, name: &str, key: u32) -> Result<bool, ConvertError> {
        if !matches!(self.mode, LaTeXMode::Math) {
            return Ok(false);
        }
        let h = |f: &mut Out, w: f64| if w != 0.0 { write!(f, "#h({w:.6}em) ") } else { Ok(()) };
        let piece = |f: &mut Out, c: char| {
            let c = if matches!(c, '.' | '/') { format!("\\{c}") } else { c.to_string() };
            write!(f, "pldnclass(\"normal\", {c} #none)")
        };
        if let Some(d) = self.tex.dots.get(&key).copied() {
            f.write_str("pldnclass(\"normal\", ")?;
            for i in 0..3 {
                if i > 0 {
                    write!(f, " ")?;
                    h(f, d.inner)?;
                }
                piece(f, d.dot)?;
            }
            f.write_str(") ")?;
            return Ok(true);
        }
        if name == "bmod" {
            // amsmath's \bmod: "mod" in \operator@font as a binary atom; its kerns and
            // skips are texspace's pads
            f.write_str("pldnclass(\"binary\", ")?;
            write_op(f, "mod", false, self.style(key), None)?;
            f.write_str(") ")?;
            return Ok(true);
        }
        if matches!(name, "neq" | "ne") {
            // fontmath.ltx: \neq and \ne are \not=, the slash (no width) then the equals sign
            f.write_str("pldnclass(\"relation\", ")?;
            piece(f, NEGATION_SLASH)?;
            piece(f, '=')?;
            f.write_str(") ")?;
            return Ok(true);
        }
        if name == "notin" {
            // fontmath.ltx: \notin is \mathrel{\mathpalette\c@ncel\in}, an \ooalign of two rows
            // on one baseline: `\hfil\mkern1mu/\hfil` over `\in`, as wide as the wider row. The
            // first row ships out first, so the slash (cmmi's) comes before the \in.
            let style = self.style(key);
            let (in_wd, slash_wd) = notin_widths(style);
            let mu = style.mu() / 18.0;
            let wd = in_wd.max(mu + slash_wd);
            let at = (wd - mu - slash_wd) / 2.0 + mu;
            f.write_str("pldnclass(\"relation\", ")?;
            h(f, at)?;
            piece(f, '/')?;
            write!(f, " ")?;
            h(f, -(at + slash_wd))?;
            piece(f, '\u{2208}')?;
            write!(f, " ")?;
            h(f, wd - in_wd)?;
            f.write_str(") ")?;
            return Ok(true);
        }
        if let Some(pieces) = long_arrow(name) {
            f.write_str("pldnclass(\"relation\", ")?;
            for (i, c) in pieces.chars().enumerate() {
                if i > 0 {
                    // \joinrel: \mathrel{\mkern-3mu}
                    write!(f, " #h({:.6}em) ", -3.0 / 18.0 * self.style(key).mu())?;
                }
                piece(f, c)?;
            }
            f.write_str(") ")?;
            return Ok(true);
        }
        Ok(false)
    }

    /// The TeX style `texspace` found a command in (display or text when it records none).
    fn style(&self, key: u32) -> Style {
        self.tex.style.get(&key).copied().unwrap_or(Style::T)
    }

    /// An atom's own explicit spaces (amsmath's `\;` around `\iff`, the `\dots` family's
    /// `\!` and `\,`): the space before it, as `texspace` sized it (explicit plus TeX's
    /// automatic spacing); returns the space after.
    fn pad_before(&mut self, f: &mut Out, key: u32) -> Result<Option<f64>, ConvertError> {
        if !matches!(self.mode, LaTeXMode::Math) {
            return Ok(None);
        }
        let Some(&(before, after)) = self.tex.pad.get(&key) else { return Ok(None) };
        if let Some(before) = before {
            write!(f, "#h({before:.6}em) ")?;
        }
        Ok(after)
    }

    fn pad_after(&mut self, f: &mut Out, after: Option<f64>) -> Result<(), ConvertError> {
        if let Some(after) = after {
            write!(f, " #h({after:.6}em) ")?;
        }
        Ok(())
    }

    /// Force a TeX class onto the atom emitted since `at`.
    fn wrap_class(&mut self, f: &mut Out, at: usize, key: u32) {
        if !matches!(self.mode, LaTeXMode::Math) {
            return;
        }
        if let Some(c) = self.tex.class.get(&key).copied() {
            wrap_at(f, at, &format!("class(\"{}\", ", c));
        }
    }

    /// A relation that carries a script keeps its scripts to its right (texspace's
    /// `script_rel`), where Typst gives a relation limits.
    fn wrap_scripts(&mut self, f: &mut Out, at: usize, key: u32) {
        if matches!(self.mode, LaTeXMode::Math) && self.tex.script_rel.contains(&key) {
            wrap_at(f, at, "scripts(");
        }
    }

    /// S2: native emission of commands whose mitex-scope handler is a Typst closure that
    /// synthesizes marks (bars, radicals, braces). Returns Ok(true) when handled.
    fn try_native(
        &mut self,
        f: &mut Out,
        name: &str,
        key: u32,
        args: &[LatexSyntaxElem],
        spec: &CommandSpec,
    ) -> Result<bool, ConvertError> {
        use LatexSyntaxKind::*;
        let cargs: Vec<SyntaxNode> = args
            .iter()
            .filter_map(|a| a.as_node())
            .filter(|n| n.kind() == ClauseArgument)
            .cloned()
            .collect();
        let is_bracket = |n: &SyntaxNode| n.first_child().map(|c| c.kind() == ItemBracket).unwrap_or(false);
        match name {
            "frac" | "dfrac" | "tfrac" | "cfrac" | "over" if cargs.len() == 2 => {
                let (pre, post) = match name {
                    "dfrac" | "cfrac" => ("pldndisplay(pldnfrac(", "))"),
                    "tfrac" => ("pldninline(pldnfrac(", "))"),
                    _ => ("pldnfrac(", ")"),
                };
                f.write_str(pre)?;
                self.convert(f, rowan::NodeOrToken::Node(cargs[0].clone()), spec)?;
                f.write_str(", ")?;
                self.convert(f, rowan::NodeOrToken::Node(cargs[1].clone()), spec)?;
                f.write_str(post)?;
                Ok(true)
            }
            "sqrt" => {
                let opt = cargs.iter().find(|n| is_bracket(n));
                let body = cargs.iter().find(|n| !is_bracket(n));
                let Some(body) = body else { return Ok(false) };
                if let Some(opt) = opt {
                    f.write_str("pldnroot(")?;
                    let br = opt.first_child().unwrap();
                    for c in br.children_with_tokens() {
                        if matches!(c.kind(), TokenLBracket | TokenRBracket) {
                            continue;
                        }
                        self.convert(f, c, spec)?;
                    }
                    f.write_str(", ")?;
                } else {
                    f.write_str("pldnsqrt(")?;
                }
                self.convert(f, rowan::NodeOrToken::Node(body.clone()), spec)?;
                f.write_str(")")?;
                Ok(true)
            }
            "overbrace" | "underbrace" | "overbracket" | "underbracket" if cargs.len() == 1 => {
                write!(f, "pldnlimits(pldn{}(", name)?;
                self.convert(f, rowan::NodeOrToken::Node(cargs[0].clone()), spec)?;
                f.write_str("))")?;
                Ok(true)
            }
            // amsmath's \big family: a delimiter of a fixed size with the class its name
            // sets (\big is braced, so ordinary), emitted natively so that the delimiter
            // keeps its span. Sizes as mitex's scope sets them (1.2, 1.8, 2.4 and 3 em,
            // cmex's four big sizes). amsmath measures them in \hbox{$…$}, text style, so in a
            // script they keep the text size: Typst's `inline` sets the delimiter at it.
            _ if crate::texspace::big_delimiter(name) && cargs.len() == 1 => {
                let size = match name.trim_end_matches(['l', 'r', 'm']) {
                    "big" => "1.2em",
                    "Big" => "1.8em",
                    "bigg" => "2.4em",
                    _ => "3em",
                };
                let class = match name.chars().last() {
                    Some('l') => "opening",
                    Some('r') => "closing",
                    Some('m') => "relation",
                    _ => "normal",
                };
                // The `#none` keeps the delimiter's span: Typst detaches the span of a
                // delimiter that is an lr's whole body.
                let script = self.style(key) != Style::T;
                write!(f, "pldnclass(\"{class}\", {}pldnlr(size: #{size}, ", if script { "inline(" } else { "" })?;
                self.convert(f, rowan::NodeOrToken::Node(cargs[0].clone()), spec)?;
                f.write_str(if script { " #none))) " } else { " #none)) " })?;
                Ok(true)
            }
            // braket's \bra, \ket, \braket (fixed size) and \Bra, \Ket, \Braket (sized),
            // as mitex's scope defines them; the delimiters are written here so that they
            // keep the command's span.
            "bra" | "ket" | "braket" | "Bra" | "Ket" | "Braket" if cargs.len() == 1 => {
                // Identifiers, not characters: Typst's parser takes `⟩` for a closing
                // delimiter of the call.
                // `|` is ordinary in TeX; Typst would take it for a fence.
                const BAR: &str = "pldnclass(\"normal\", | #none)";
                let (l, r) = match name.to_ascii_lowercase().as_str() {
                    "bra" => ("chevron.l", BAR),
                    "ket" => (BAR, "chevron.r"),
                    _ => ("chevron.l", "chevron.r"),
                };
                let sized = name.starts_with(char::is_uppercase);
                f.write_str(if sized { "pldnlr(" } else { "pldnclass(\"normal\", " })?;
                write!(f, "{l} ")?;
                self.convert(f, rowan::NodeOrToken::Node(cargs[0].clone()), spec)?;
                write!(f, " {r})")?;
                Ok(true)
            }
            // amsmath's extensible arrows: the arrow stretched under (and over) its labels.
            _ if x_arrow(name).is_some() && !cargs.is_empty() => {
                let arrow = x_arrow(name).unwrap_or_default();
                let below = cargs.iter().find(|n| is_bracket(n));
                let above = cargs.iter().find(|n| !is_bracket(n));
                write!(f, "pldnlimits(pldnstretch({arrow}))")?;
                if let Some(b) = below {
                    f.write_str("_(")?;
                    let br = b.first_child().unwrap();
                    for c in br.children_with_tokens() {
                        if !matches!(c.kind(), TokenLBracket | TokenRBracket) {
                            self.convert(f, c, spec)?;
                        }
                    }
                    f.write_str(")")?;
                }
                if let Some(a) = above {
                    f.write_str("^(")?;
                    self.convert(f, rowan::NodeOrToken::Node(a.clone()), spec)?;
                    f.write_str(")")?;
                }
                f.write_char(' ')?;
                Ok(true)
            }
            _ => Ok(false),
        }
    }

    /// Convert normal command
    /// Writes what LaTeX's text mode sets for a command without arguments.
    fn write_text_symbol(&mut self, f: &mut Out, sym: crate::textmode::TextSym) -> Result<(), ConvertError> {
        use crate::textmode::TextSym;
        match sym {
            TextSym::Chars(s) => {
                write_text_chars(f, s)?;
                self.sf = s.chars().fold(self.sf, |sf, c| crate::textmode::space_factor(sf, crate::textmode::sfcode(c)));
            }
            // the face's no-break space: TeX's interword space, kept where Typst would
            // trim or collapse a plain one (`\ \ `, at a box's edge)
            TextSym::Interword => f.write_char('~')?,
            TextSym::Space(w) => write!(f, "#h({w:.6}em);")?,
            TextSym::Ellipsis => {
                for _ in 0..3 {
                    write!(f, "\\.#h({:.6}em);", 1.0 / 6.0)?;
                }
                self.sf = 1000;
            }
            TextSym::Nothing => {}
        }
        Ok(())
    }

    /// A command in text mode, set as LaTeX's text mode sets it (`textmode`). Returns
    /// Ok(false) for a command whose conversion is the general one (a text-style command
    /// such as `\textbf`, whose Typst name is a markup call). A command whose
    /// specification names only a math-mode value is refused: written into a run of text,
    /// that name would be set as letters (`quad`, `hash`).
    fn convert_text_command(
        &mut self,
        f: &mut Out,
        name: &str,
        args: &[LatexSyntaxElem],
        spec: &CommandSpec,
    ) -> Result<bool, ConvertError> {
        let arguments: Vec<&LatexSyntaxElem> = args.iter().filter(|a| a.kind() == LatexSyntaxKind::ClauseArgument).collect();
        if let Some(mark) = crate::textmode::accent(name) {
            let [arg] = arguments[..] else { return Err(format!("\\{name} needs the letter it accents").into()) };
            // the base and its combining mark; shaping composes them where the face has
            // the precomposed letter, attributed to the command.
            let before = f.buf.len();
            let records = f.map.len();
            self.convert(f, arg.clone(), spec)?;
            if f.buf.len() == before {
                // `\~{}`: the accent alone, as its spacing form
                let lone = crate::textmode::spacing_accent(name)
                    .ok_or_else(|| format!("\\{name} needs a letter to accent"))?;
                write_text_chars(f, lone)?;
            } else {
                f.write_char(mark)?;
            }
            // the letter's own records go: the command's record, which the caller adds over
            // all of this, is then the innermost over the glyph the letter and mark make
            f.map.truncate(records);
            return Ok(true);
        }
        if let Some(dimen) = crate::textmode::parameter(name) {
            // an assignment: its value is the text that follows (`=10000`)
            self.pending_param = Some((crate::textmode::PARAMETERS.iter().find(|p| **p == name).copied().unwrap_or("parameter"), dimen));
            return Ok(true);
        }
        if name.is_empty() {
            // `\ ` (the lexer keeps the space as its own token): TeX's control space
            f.write_char('~')?;
            self.skip_next_space = true;
            return Ok(true);
        }
        if let Some(decl) = crate::textmode::declaration(name) {
            // to the end of the enclosing group (a scoped content block, or the text
            // command's argument); a greedy form (`\bf`) holds that rest as its argument
            if !decl.is_empty() {
                write!(f, "#set text({decl});")?;
            }
            // TeX skips the spaces after a control word
            self.skip_next_space = true;
            for arg in arguments {
                for child in arg.as_node().unwrap().children_with_tokens() {
                    self.convert(f, child, spec)?;
                }
            }
            return Ok(true);
        }
        // TeX skips the spaces after a control word (`\quad x`, `\ldots x`); the lexer
        // keeps them as tokens
        let word = name.chars().all(|c| c.is_ascii_alphabetic());
        if arguments.is_empty() {
            if let Some(sym) = crate::textmode::symbol(name) {
                self.write_text_symbol(f, sym)?;
                self.skip_next_space = word;
                return Ok(true);
            }
        }
        match name {
            "hspace" => {
                let [arg] = arguments[..] else { return Err("\\hspace needs a length".into()) };
                let text = arg.as_node().unwrap().text().to_string();
                let len = crate::textmode::dimen(unbrace(text.trim()))
                    .ok_or_else(|| format!("\\hspace: {text} is not a length the library reads"))?;
                // em and ex are the current font's; every other unit is absolute
                match len {
                    crate::textmode::Dimen::Em(v) => write!(f, "#h({v:.6}em);")?,
                    crate::textmode::Dimen::Pt(v) => write!(f, "#h({v:.6}pt);")?,
                }
                return Ok(true);
            }
            "textsuperscript" | "textsubscript" => {
                let [arg] = arguments[..] else { return Err(format!("\\{name} needs an argument").into()) };
                let kind = if name == "textsuperscript" { crate::text::Script::Super } else { crate::text::Script::Sub };
                f.write_str(&crate::text::shift_open(kind))?;
                self.convert(f, arg.clone(), spec)?;
                f.write_str("];")?;
                return Ok(true);
            }
            _ => {}
        }
        let Some(shape) = spec.get_cmd(name) else {
            return Err(format!("unknown command: \\{name}").into());
        };
        let alias = shape.alias.as_deref().unwrap_or(name);
        if alias.starts_with('#') {
            return Ok(false);
        }
        if arguments.is_empty() && matches!(shape.args, ArgShape::Right { pattern: ArgPattern::None }) {
            if name == "newline" {
                // a forced line break, as `\\` in a run of text
                f.write_str("\\ ")?;
                self.skip_next_space = true;
                return Ok(true);
            }
            // a math symbol or operator in text: LaTeX sets it in math after "Missing $
            // inserted"; its characters here
            let set = text_alias(alias).or_else(|| typst_op(alias).map(|(text, _)| text.to_string()));
            if let Some(set) = set {
                write_text_chars(f, &set)?;
                self.skip_next_space = word;
                return Ok(true);
            }
        }
        Err(format!("\\{name} is not supported in text mode").into())
    }

    /// A run of text in mathematics set as LaTeX sets it, from the text font's TFM file at
    /// the style's size (`texpar::text_box`): a box of its size in the markup, whose glyphs
    /// the frame's walk places (`Converted::text_boxes`). Returns Ok(false), for the run to
    /// be set in the text face, when the box refuses what the run holds.
    fn tfm_text(&mut self, f: &mut Out, name: &str, elem: &LatexSyntaxElem, args: &[LatexSyntaxElem]) -> Result<bool, ConvertError> {
        let arguments: Vec<&LatexSyntaxElem> = args.iter().filter(|a| a.kind() == LatexSyntaxKind::ClauseArgument).collect();
        let [arg] = arguments[..] else { return Ok(false) };
        // amstext's \text and the text commands built on it take the style's size;
        // \mbox is an \hbox at the text size in any style
        let size = match (name, self.style(elem.text_range().start().into())) {
            ("mbox", _) | (_, Style::D | Style::T) => crate::texpar::TEXT_SIZE,
            (_, Style::S) => crate::texpar::SCRIPT_SIZE,
            (_, Style::SS) => crate::texpar::SCRIPTSCRIPT_SIZE,
        };
        let text = arg.as_node().map(|n| n.text().to_string()).unwrap_or_default();
        // the argument as the author wrote it: the parser's text of it can differ (an
        // environment's tokens, a macro's expansion), and then the glyphs' places in it are
        // not the source's
        let r = arg.text_range();
        let (c0, c1): (u32, u32) = (r.start().into(), r.end().into());
        let faithful = self.source.as_ref().is_some_and(|(src, om)| {
            om.in_order(c0, c1) && src.get(om.start(c0) as usize..om.end(c1) as usize) == Some(text.as_str())
        });
        if !faithful {
            return Ok(false);
        }
        let Ok(mut b) = crate::texpar::text_box(name, &text, size) else { return Ok(false) };
        // inside a phantom the box keeps its size and draws nothing (Typst's `hide` keeps the
        // metadata the glyphs are placed by)
        let hidden = elem.as_node().into_iter().flat_map(|n| n.ancestors()).any(|a| {
            CmdItem::cast(a).and_then(|c| c.name_tok()).is_some_and(|t| matches!(t.text(), "\\phantom" | "\\hphantom" | "\\vphantom"))
        });
        if hidden {
            b.glyphs.clear();
        }
        // TeX ignores spaces in math; Typst would set source whitespace next to the box
        trim_end(f);
        self.after_text = true;
        let idx = self.text_boxes.len();
        write!(
            f,
            "#box(width: {}pt, height: {}pt, baseline: {}pt, context metadata((\"{TEXT_BOX_KEY}\", {idx}, text.fill)))",
            b.w,
            b.h + b.d,
            b.d
        )?;
        let base: u32 = arg.text_range().start().into();
        // TeX's closing double quote, a ligature of two apostrophes: one node in the tree,
        // as a run of text set in the face makes it
        for g in &b.glyphs {
            if text.get(g.source.0 as usize..g.source.1 as usize) == Some("''") {
                self.ligatures.push((base + g.source.0, base + g.source.1));
            }
        }
        self.text_boxes.push((base, b));
        self.text_end = Some(f.buf.len());
        Ok(true)
    }

    fn convert_normal_command(
        &mut self,
        f: &mut Out,
        elem: LatexSyntaxElem,
        spec: &CommandSpec,
    ) -> Result<(), ConvertError> {
        let cmd = CmdItem::cast(elem.as_node().unwrap().clone()).unwrap();
        let name = cmd.name_tok().unwrap();
        let name = name.text();
        // remove prefix \
        let name = &name[1..];
        let args = elem
            .as_node()
            .unwrap()
            .children_with_tokens()
            .filter(|node| node.kind() != LatexSyntaxKind::ClauseCommandName)
            .collect::<Vec<_>>();

        if matches!(name, "kern" | "mkern") && !args.iter().any(|a| a.kind() == LatexSyntaxKind::ClauseArgument) {
            // a kern whose length texspace read: in math its space is written before the
            // command (`space`); in text, a kern of its length (em at the text size)
            let at: u32 = elem.text_range().start().into();
            return match self.tex.kern.get(&at) {
                // em and ex are the current font's; every other unit is absolute (as \hspace)
                Some(&(w, relative)) if matches!(self.mode, LaTeXMode::Text) => {
                    if relative {
                        write!(f, "#h({:.6}em);", w / 10.0)?;
                    } else {
                        write!(f, "#h({w:.6}pt);")?;
                    }
                    self.skip_next_space = false;
                    Ok(())
                }
                _ => Err(format!("\\{name}: no length the library reads follows").into()),
            };
        }
        if matches!(self.mode, LaTeXMode::Text) && self.convert_text_command(f, name, &args, spec)? {
            return Ok(());
        }
        if matches!(self.mode, LaTeXMode::Math)
            && crate::textmode::accent(name).is_some()
            && spec.get_cmd(name).is_some_and(|c| c.alias.is_none())
        {
            return Err(format!("\\{name} is a text accent; LaTeX refuses it in math mode").into());
        }
        if matches!(self.mode, LaTeXMode::Math) && TFM_TEXT.contains(&name) && self.tfm_text(f, name, &elem, &args)? {
            return Ok(());
        }
        if matches!(self.mode, LaTeXMode::Math) && self.try_native(f, name, elem.text_range().start().into(), &args, spec)? {
            return Ok(());
        }
        // \operatorname{letters}: set as the named operators are (amsopn.sty: the letters in
        // \operator@font, spaces ignored); anything else in the argument keeps mitex's form
        if matches!(self.mode, LaTeXMode::Math) && matches!(name, "operatorname" | "operatorname*") {
            if let [arg] = &args.iter().filter(|a| a.kind() == LatexSyntaxKind::ClauseArgument).collect::<Vec<_>>()[..] {
                if let Some(letters) = operator_letters(arg) {
                    let style = self.style(elem.text_range().start().into());
                    let text: String = letters.iter().map(|&(c, _)| c).collect();
                    let src: Vec<u32> = letters.iter().map(|&(_, at)| at).collect();
                    write_op(f, &text, name.ends_with('*'), style, Some(&src))?;
                    return Ok(());
                }
            }
        }
        if !args.iter().any(|a| a.kind() == LatexSyntaxKind::ClauseArgument)
            && self.composite(f, name, elem.text_range().start().into())?
        {
            return Ok(());
        }

        // get cmd_shape and arg_shape from spec
        let cmd_shape = spec
            .get_cmd(name)
            .ok_or_else(|| format!("unknown command: \\{}", name))?;
        let arg_shape = &cmd_shape.args;
        if matches!(self.mode, LaTeXMode::Math) {
            let alias = cmd_shape.alias.as_deref().unwrap_or(name);
            if let (Some((text, limits)), ArgShape::Right { pattern: ArgPattern::None }) = (typst_op(alias), arg_shape) {
                let style = self.style(elem.text_range().start().into());
                write_op(f, text, limits, style, None)?;
                return Ok(());
            }
            // A symbol mitex spells as a shorthand (`<=`, `=>`) is written as its character:
            // a shorthand passed alone as a function's argument reaches layout as a symbol
            // value without a span (`\overset{A}{\le}`, `\not\Rightarrow`).
            if let (Some(c), ArgShape::Right { pattern: ArgPattern::None }) = (shorthand_char(alias), arg_shape) {
                write!(f, "{c} ")?;
                return Ok(());
            }
            if let (Some(c), ArgShape::Right { pattern: ArgPattern::None }) = (typst_sym_char(alias), arg_shape) {
                if let Some(it) = self.italic_greek.then(|| math_italic(c, self.bold_math)).flatten() {
                    write!(f, "{it} ")?;
                    return Ok(());
                }
                if c.chars().count() == 1 && c.is_ascii() && !c.chars().next().unwrap().is_ascii_alphanumeric() {
                    write!(f, "\\{} ", c)?;
                } else {
                    write!(f, "{} ", c)?;
                }
                return Ok(());
            }
        }

        // typst alias name
        let mut typst_name = cmd_shape.alias.as_deref().unwrap_or(name);

        // hack for textbf and textit
        if matches!(self.mode, LaTeXMode::Text) {
            // \textbf and \textit select a series and a shape whatever the text around
            // them (\emph alone toggles); \textup, \textmd and \textnormal reset them
            typst_name = match name {
                "textbf" => "#text(weight: \"bold\")",
                "textit" | "textsl" => "#text(style: \"italic\")",
                "textup" => "#text(style: \"normal\")",
                "textmd" => "#text(weight: \"regular\")",
                "textnormal" => "#text(style: \"normal\", weight: \"regular\")",
                _ => typst_name,
            };
        }

        if matches!(self.mode, LaTeXMode::Math) && typst_name.starts_with('#') {
            // Typst turns source whitespace next to a text frame into a space; TeX ignores
            // spaces in math, so drop it on both sides.
            trim_end(f);
            self.after_text = true;
        }
        // \boxed draws a frame that mitex's definition would make with a span in its
        // specification; written here as the same native call, the frame keeps the
        // command's span (C1 FD13, Y6's Provenance)
        if matches!(self.mode, LaTeXMode::Math) && name == "boxed" && args.len() == 1 {
            let (open, close) = ("pldnbox(stroke: #0.5pt, inset: #6pt, #$", "$)");
            f.write_str(open)?;
            self.convert(f, args[0].clone(), spec)?;
            // `#$ x $` would be a block equation (whitespace inside both dollars), which
            // sets its content otherwise; the argument's spelling must not decide that
            trim_end(f);
            f.write_str(close)?;
            return Ok(());
        }
        // LaTeX's math accents: Typst's accent at TeX's size, written at the call site so
        // the accent keeps the command's span (a definition in mitex's specification would
        // give it the definition's, shared by every use of the command)
        if matches!(self.mode, LaTeXMode::Math) && args.len() == 1 {
            if let Some((_, accent, size)) = TEX_ACCENTS.iter().find(|(n, ..)| *n == name) {
                f.write_str("pldnaccent(")?;
                self.convert(f, args[0].clone(), spec)?;
                trim_end(f);
                write!(f, ", #\"{accent}\", size: #({size}))")?;
                return Ok(());
            }
        }
        // A math alphabet's argument is a group, an ordinary atom whose characters join
        // one another but not their neighbours (TeX's sub-list; a group of one ordinary
        // character is that character), and its lowercase Greek stays in the math italic.
        // (A braced group inside the argument is not a boundary of its own.)
        let alphabet = matches!(self.mode, LaTeXMode::Math) && MATH_ALPHABETS.contains(&name);
        let (prev_greek, prev_bold) = (self.italic_greek, self.bold_math);
        if alphabet {
            f.write_str("class(\"normal\", ")?;
            self.italic_greek = true;
        }
        if matches!(self.mode, LaTeXMode::Math) && matches!(name, "boldsymbol" | "bm" | "pmb") {
            self.bold_math = true;
        }
        // normal command
        write!(f, "{}", typst_name)?;

        // hack for \substack{abc \\ bcd}
        let mut prev = LaTeXEnv::None;
        if typst_name == "substack" {
            prev = self.enter_env(LaTeXEnv::SubStack);
        }

        if let ArgShape::Right {
            pattern: ArgPattern::None,
        } = arg_shape
        {
            f.write_char(' ')?
        } else if let ArgShape::Right {
            pattern: ArgPattern::Greedy,
        } = arg_shape
        {
            f.write_char('(')?;
            // there is only one arg in greedy
            let args = args
                .first()
                .and_then(|a| a.as_node())
                .ok_or_else(|| format!("\\{name} needs its argument"))?
                .children_with_tokens()
                .collect::<Vec<_>>();
            let mut cnt = 0;
            let args_len = args.len();
            for arg in args {
                cnt += 1;
                let kind = arg.kind();
                self.convert(f, arg, spec)?;
                if matches!(kind, LatexSyntaxKind::ItemCurly) && cnt != args_len {
                    f.write_char(',')?;
                }
            }

            f.write_char(')')?;
        } else if matches!(self.mode, LaTeXMode::Math) && !typst_name.starts_with('#') {
            f.write_char('(')?;

            let mut cnt = 0;
            let args_len = args.len();
            for arg in args {
                cnt += 1;
                let kind = arg.kind();
                self.convert(f, arg, spec)?;
                if matches!(kind, LatexSyntaxKind::ClauseArgument) && cnt != args_len {
                    f.write_char(',')?;
                }
            }

            f.write_char(')')?;
        } else {
            // Text mode
            for arg in args {
                let kind = arg.kind();
                if matches!(kind, LatexSyntaxKind::ClauseArgument) {
                    f.write_char('[')?;
                    let prev_mode = self.enter_mode(LaTeXMode::Text);
                    self.convert(f, arg, spec)?;
                    self.exit_mode(prev_mode);
                    f.write_char(']')?;
                }
            }
            f.write_char(';')?;
            // TeX ignores spaces in math: none after the text box either (converting its
            // argument cleared the flag set before it)
            self.after_text = matches!(self.mode, LaTeXMode::Math);
        }

        // hack for \substack{abc \\ bcd}
        if typst_name == "substack" {
            self.exit_env(prev);
        }
        if alphabet {
            f.write_str(")")?;
        }
        (self.italic_greek, self.bold_math) = (prev_greek, prev_bold);

        Ok(())
    }

    /// Convert environments
    fn convert_env(
        &mut self,
        f: &mut Out,
        elem: LatexSyntaxElem,
        spec: &CommandSpec,
    ) -> Result<(), ConvertError> {
        let env = EnvItem::cast(elem.as_node().unwrap().clone()).unwrap();
        let name = env.name_tok().ok_or("an environment needs a name")?.text().to_string();
        let name = name.trim();
        let args = env.arguments();

        let env_shape = spec
            .get_env(name)
            .ok_or_else(|| format!("unknown environment: \\{}", name))?;
        let typst_name = env_shape.alias.as_deref().unwrap_or(name);

        let env_kind = match env_shape.ctx_feature {
            ContextFeature::None => LaTeXEnv::None,
            ContextFeature::IsMath => LaTeXEnv::Math,
            ContextFeature::IsMatrix => LaTeXEnv::Matrix,
            ContextFeature::IsCases => LaTeXEnv::Cases,
            ContextFeature::IsFigure => LaTeXEnv::Figure,
            ContextFeature::IsTable => LaTeXEnv::Table,
            ContextFeature::IsItemize => LaTeXEnv::Itemize,
            ContextFeature::IsEnumerate => LaTeXEnv::Enumerate,
        };

        if matches!(name, "minipage") {
            return self.convert_minipage(f, &elem, spec);
        }
        // hack for itemize and enumerate
        if matches!(env_kind, LaTeXEnv::Itemize | LaTeXEnv::Enumerate) {
            let prev = self.enter_env(env_kind);

            for child in elem.as_node().unwrap().children_with_tokens() {
                if matches!(
                    child.kind(),
                    LatexSyntaxKind::ItemBegin | LatexSyntaxKind::ItemEnd
                ) {
                    continue;
                }

                self.convert(f, child, spec)?;
            }

            self.exit_env(prev);

            return Ok(());
        }

        // is environment for math
        let is_math_env = matches!(
            env_kind,
            // math environments
            LaTeXEnv::Math
                | LaTeXEnv::Matrix
                | LaTeXEnv::Cases
                | LaTeXEnv::SubStack
                | LaTeXEnv::MathCurlyGroup
        );

        // convert math environments into functions like `mat(a, b; c, d)`
        if is_math_env {
            // text mode to math mode with $ ... $
            let with_dollar = matches!(self.mode, LaTeXMode::Text) && is_math_env;
            let prev = self.enter_env(env_kind);
            let prev_mode = self.enter_mode(LaTeXMode::Math);
            if with_dollar {
                f.write_str("$ ")?;
            }

            // amsmath's aligned family: rows in a block whose middle sits on the math axis
            // (TeX's \vcenter; NewCM's axis is 0.25em), in display style. Measured against
            // LaTeX: two rows are 1.6em above the baseline and 1.1em below, as in TeX.
            let aligned = matches!(env_kind, LaTeXEnv::Math) && matches!(typst_name, "aligned" | "alignedat");
            let fence = tex_fence(name);
            let prev_amp = std::mem::replace(&mut self.align_amp, 0);
            // amsmath's matrices are arrays: every row carries \@arstrut (0.7 and 0.3 of
            // the baselineskip, \arraystretch 1) and rows abut
            let strut_rows = matches!(env_kind, LaTeXEnv::Matrix)
                && matches!(name.trim_end_matches('*'), "matrix" | "pmatrix" | "bmatrix" | "Bmatrix" | "vmatrix" | "Vmatrix");
            let prev_strut = std::mem::replace(&mut self.matrix_strut, strut_rows);
            if aligned {
                // (paragraph-line edges at the bounds, so the first and last rows keep
                // their strut's height and depth)
                f.write_str("#std.box(baseline: 50% - 0.25em, std.block(std.text(top-edge: \"bounds\", bottom-edge: \"bounds\", $pldndisplay(")?;
                f.write_str(ALIGN_STRUT)?;
                self.strut_end = Some(f.buf.len());
            } else if let Some((left, _)) = fence {
                // amsmath's delimited matrices and cases are \left…\right around the
                // body, so their delimiters take TeX's sizes from the body as \left's do
                write!(f, "pldnlr({left} ")?;
                f.write_str(if matches!(env_kind, LaTeXEnv::Cases) { "cases(delim: #none, " } else { "mat(delim: #none, " })?;
            } else {
                // environment name
                f.write_str(typst_name)?;

                f.write_char('(')?;
            }
            if !aligned {
                if matches!(env_kind, LaTeXEnv::Matrix) {
                    // amsmath matrices: \arraycolsep (5pt) on each side of a column = 1em at 10pt
                    f.write_str("column-gap: #1em, ")?;
                }
                if strut_rows {
                    f.write_str("row-gap: #0em, ")?;
                    f.write_str(ALIGN_STRUT)?;
                    self.strut_end = Some(f.buf.len());
                }
                if matches!(env_kind, LaTeXEnv::Cases) {
                    f.write_str("gap: #0em, ")?;
                    f.write_str(CASES_STRUT)?;
                self.strut_end = Some(f.buf.len());
                }
                // named args
                for (index, arg) in args.enumerate() {
                    f.write_str(format!("arg{}: ", index).as_str())?;
                    self.convert(f, rowan::NodeOrToken::Node(arg), spec)?;
                    f.write_char(',')?;
                }
            }

            for child in elem.as_node().unwrap().children_with_tokens() {
                // skip \begin and \end commands
                if matches!(
                    child.kind(),
                    LatexSyntaxKind::ItemBegin | LatexSyntaxKind::ItemEnd
                ) {
                    continue;
                }
                self.convert(f, child, spec)?;
            }

            f.write_str(if aligned { ")$))) " } else { ")" })?;
            if let Some((_, right)) = fence {
                write!(f, " {right})")?;
            }
            self.align_amp = prev_amp;
            self.matrix_strut = prev_strut;

            self.exit_env(prev);

            if with_dollar {
                f.write_str(" $")?;
                self.exit_mode(prev_mode);
            }
        } else {
            // convert text environments
            // 1. \begin{quote}xxx\end{quote} -> #quote(block: true)[xxx]
            //    \begin{abstract}xxx\end{abstract} -> #quote(block: true)[xxx]
            // 2. \begin{figure}xxx\end{figure} -> #figure(image(), caption: [])
            //    \begin{table}xxx\end{table} -> #figure(table(), caption: [])
            // 3. \begin{tabular}xxx\end{tabular}
            // environment name
            match env_kind {
                LaTeXEnv::Figure => {
                    self.convert_env_figure(f, elem, spec, env_kind, typst_name)?;
                }
                LaTeXEnv::Table => {
                    self.convert_env_table(f, elem, spec, env_kind, typst_name)?;
                }
                _ => {
                    // normal environment
                    let prev = self.enter_env(env_kind);
                    f.write_char('#')?;
                    f.write_str(typst_name)?;
                    f.write_char('[')?;
                    for child in elem.as_node().unwrap().children_with_tokens() {
                        // skip \begin and \end commands
                        if matches!(
                            child.kind(),
                            LatexSyntaxKind::ItemBegin | LatexSyntaxKind::ItemEnd
                        ) {
                            continue;
                        }
                        self.convert(f, child, spec)?;
                    }
                    f.write_str("];")?;
                    self.exit_env(prev);
                }
            }
        }

        // handle label, only add <label> for text mode
        if matches!(self.mode, LaTeXMode::Text) {
            if let Some(label) = self.label.take() {
                f.write_char('<')?;
                f.write_str(label.as_str())?;
                f.write_char('>')?;
                self.label = None;
            }
        }

        Ok(())
    }

    /// Convert figure environment
    fn convert_env_figure(
        &mut self,
        f: &mut Out,
        elem: LatexSyntaxElem,
        spec: &CommandSpec,
        env_kind: LaTeXEnv,
        typst_name: &str,
    ) -> Result<(), ConvertError> {
        fn is_named_arg(child: &LatexSyntaxElem) -> bool {
            matches!(
                child.kind(),
                LatexSyntaxKind::ItemCmd
                    if matches!(
                        CmdItem::cast(child.as_node().unwrap().clone())
                            .unwrap()
                            .name_tok()
                            .unwrap()
                            .text(),
                        "\\caption" | "\\centering"
                    )
            )
        }
        // collect named args
        let mut caption = None;
        for child in elem.as_node().unwrap().children_with_tokens() {
            if is_named_arg(&child) {
                let cmd = CmdItem::cast(child.as_node().unwrap().clone()).unwrap();
                let name = cmd.name_tok().unwrap();
                let name = name.text();
                // remove prefix \
                let name = &name[1..];
                if name == "caption" {
                    let arg = cmd.arguments().next().ok_or("\\caption needs an argument")?;
                    caption = Some(arg);
                }
            }
        }
        // convert to #figure
        let prev = self.enter_env(env_kind);
        f.write_char('#')?;
        f.write_str(typst_name)?;
        f.write_char('(')?;
        if let Some(caption) = caption {
            f.write_str("caption: [")?;
            self.convert(f, caption.into(), spec)?;
            f.write_str("],")?;
        }
        f.write_str(")[")?;
        for child in elem.as_node().unwrap().children_with_tokens() {
            // skip \begin and \end commands
            if matches!(
                child.kind(),
                LatexSyntaxKind::ItemBegin | LatexSyntaxKind::ItemEnd
            ) || matches!(child.kind(), LatexSyntaxKind::ItemCmd) && is_named_arg(&child)
            {
                continue;
            }
            self.convert(f, child, spec)?;
        }
        f.write_str("];")?;
        self.exit_env(prev);

        Ok(())
    }

    /// Convert tabular environment
    fn convert_env_table(
        &mut self,
        f: &mut Out,
        elem: LatexSyntaxElem,
        spec: &CommandSpec,
        env_kind: LaTeXEnv,
        typst_name: &str,
    ) -> Result<(), ConvertError> {
        let env = EnvItem::cast(elem.as_node().unwrap().clone()).unwrap();
        let arg = env.arguments().next().ok_or("tabular needs a column specification")?;
        let arg = arg.text().to_string();
        // remove { and } then trim
        let arg = unbrace(&arg).trim();
        // split arg to get alignments and vertical lines
        let mut alignments: Vec<char> = vec![];
        let mut vlines: Vec<usize> = vec![];
        let mut index = 0;
        for ch in arg.chars() {
            match ch {
                'l' | 'c' | 'r' => {
                    alignments.push(ch);
                    index += 1;
                }
                '|' => {
                    vlines.push(index);
                }
                _ => {
                    // unknown character
                    Err(format!("unknown alignment: {}", ch))?;
                }
            }
        }
        // convert to #figure
        let prev = self.enter_env(env_kind);
        f.write_char('#')?;
        f.write_str(typst_name)?;
        f.write_char('(')?;
        // stroke: none,
        f.write_str("stroke: none,\n")?;
        // columns: 2,
        f.write_str(format!("columns: {},\n", alignments.len()).as_str())?;
        // align: (left, center, right, ),
        f.write_str("align: (")?;
        for align in alignments {
            match align {
                'l' => f.write_str("left, ")?,
                'c' => f.write_str("center, ")?,
                'r' => f.write_str("right, ")?,
                _ => {}
            }
        }
        f.write_str("),\n")?;
        // table.vline(x: 1),
        for vline in vlines {
            f.write_str(format!("table.vline(stroke: .5pt, x: {}), ", vline).as_str())?;
        }
        f.write_str("\n")?;
        let mut exterior = true;
        for child in elem.as_node().unwrap().children_with_tokens() {
            // skip \begin and \end commands
            if matches!(
                child.kind(),
                LatexSyntaxKind::ItemBegin | LatexSyntaxKind::ItemEnd
            ) {
                continue;
            }
            // preprocess if exterior
            if exterior {
                match child.kind() {
                    LatexSyntaxKind::TokenWhiteSpace | LatexSyntaxKind::TokenLineBreak => {}
                    LatexSyntaxKind::TokenAmpersand => {
                        // write `[],` for empty exterior when encountering &
                        f.write_str("[], ")?;
                    }
                    LatexSyntaxKind::ItemNewLine => {
                        // write `[],\n` for empty exterior when encountering //
                        f.write_str("[],\n")?;
                    }
                    LatexSyntaxKind::ItemCmd => {
                        let cmd_name = CmdItem::cast(child.as_node().unwrap().clone())
                            .unwrap()
                            .name_tok()
                            .unwrap();
                        let cmd_name = &cmd_name.text()[1..];
                        match cmd_name {
                            "hline" => {
                                f.write_str("table.hline(stroke: .5pt),\n")?;
                            }
                            "toprule" => {
                                f.write_str("table.hline(stroke: 1pt),\n")?;
                            }
                            "midrule" => {
                                f.write_str("table.hline(stroke: .5pt),\n")?;
                            }
                            "bottomrule" => {
                                f.write_str("table.hline(stroke: 1pt),\n")?;
                            }
                            _ => {
                                // enter interior for normal commands
                                exterior = false;
                                f.write_char('[')?;
                            }
                        }
                    }
                    _ => {
                        // enter interior for normal text
                        exterior = false;
                        f.write_char('[')?;
                    }
                }
            }
            // process if interior
            if !exterior {
                match child.kind() {
                    LatexSyntaxKind::TokenAmpersand => {
                        // write `[],` when encountering &
                        f.write_str("], ")?;
                        exterior = true;
                    }
                    LatexSyntaxKind::ItemNewLine => {
                        // write `[],\n` when encountering //
                        f.write_str("],\n")?;
                        exterior = true;
                    }
                    _ => {
                        self.convert(f, child, spec)?;
                    }
                }
            }
        }
        f.write_str(");")?;
        self.exit_env(prev);
        Ok(())
    }
}

/// Resolve a Typst `sym` name such as `arrow.r` to its character (codex, Typst's table),
/// only where emitting the character is layout-neutral: one code point, not whitespace,
/// and not a fence (Typst auto-scales matched literal fences, which identifiers avoid).
/// The character a Typst math shorthand of two or more characters stands for.
fn shorthand_char(name: &str) -> Option<char> {
    if name.len() < 2 {
        return None;
    }
    typst::syntax::ast::MathShorthand::LIST.iter().find(|(s, _)| *s == name).map(|&(_, c)| c)
}

fn typst_sym_char(name: &str) -> Option<&'static str> {
    let c = typst_sym_char_raw(name)?;
    let mut it = c.chars();
    let ch = it.next()?;
    if it.next().is_some() || ch.is_whitespace() || "()[]{}⟨⟩⟦⟧⌈⌉⌊⌋|‖⦀⟮⟯⦃⦄⟪⟫⦇⦈".contains(ch) {
        return None;
    }
    Some(c)
}

/// The delimiters amsmath puts around an environment with `\left…\right`, as Typst
/// text: the delimited matrices and `cases` (`rcases` closes with the brace instead).
fn tex_fence(env: &str) -> Option<(&'static str, &'static str)> {
    Some(match env {
        "pmatrix" => ("\\(", "\\)"),
        "bmatrix" => ("\\[", "\\]"),
        "Bmatrix" => ("\\{", "\\}"),
        "vmatrix" => ("|", "|"),
        "Vmatrix" => ("\u{2016}", "\u{2016}"),
        "cases" => ("\\{", ""),
        "rcases" => ("", "\\}"),
        _ => return None,
    })
}

/// An argument's text without its delimiters (`{x}`, `[x]`); malformed input such as a
/// one-character argument yields what is left rather than panicking.
/// A space at the start or end of a text-mode argument (`\text{ yes}`, `\text{yes }`): no
/// element but braces before it, or after it, up to the argument.
fn text_edge(elem: &LatexSyntaxElem) -> bool {
    use LatexSyntaxKind::*;
    let edge = |forward: bool| {
        let mut cur = elem.clone();
        loop {
            let sib = if forward { cur.next_sibling_or_token() } else { cur.prev_sibling_or_token() };
            if sib.is_some_and(|s| !matches!(s.kind(), TokenLBrace | TokenRBrace)) {
                return false;
            }
            match cur.parent() {
                Some(p) if p.kind() == ClauseArgument => return true,
                Some(p) => cur = LatexSyntaxElem::Node(p),
                None => return false,
            }
        }
    };
    edge(false) || edge(true)
}

/// Palladion Math's negation slash (cmsy's '066, `\not`): a relation of no width that TeX
/// sets before the relation it negates (fonts/README-PalladionMath.txt, change 9).
const NEGATION_SLASH: char = '\u{EB14}';

/// The widths of `\notin`'s two rows' characters in em of the style's size: `\in`
/// (cmsy '062) and the slash (cmmi '075), CHARWD of cmsy10/cmmi10, cmsy7/cmmi7 and
/// cmsy5/cmmi5 (`tftopl`, TeX Live 2026), which the face's glyphs take as advances.
fn notin_widths(style: Style) -> (f64, f64) {
    match style {
        Style::D | Style::T => (0.666669, 0.500002),
        Style::S => (0.769845, 0.58532),
        Style::SS => (0.944458, 0.73612),
    }
}

/// LaTeX's long arrows (fontmath.ltx, amsmath.sty): relations joined by `\joinrel`,
/// `\relbar` being a minus and `\Relbar` an equals sign, each set as a relation.
/// amsmath's `\iff`, `\implies` and `\impliedby` pad these with `\;` (texspace).
fn long_arrow(name: &str) -> Option<&'static str> {
    Some(match name {
        "longrightarrow" => "\u{2212}\u{2192}",
        "Longrightarrow" | "implies" => "=\u{21D2}",
        "longleftarrow" => "\u{2190}\u{2212}",
        "Longleftarrow" | "impliedby" => "\u{21D0}=",
        "longleftrightarrow" => "\u{2190}\u{2192}",
        "Longleftrightarrow" | "iff" => "\u{21D0}\u{21D2}",
        _ => return None,
    })
}

/// A word of a run of text as Typst markup, from source offset `base`: TeX's opening quotes
/// and dashes as the characters its ligatures make (a backtick would open Typst raw text),
/// characters Unicode decomposes as a raised or lowered form set as that form; each
/// character written records the source characters it stands for, so that a glyph names
/// its own (`math::text_glyph`).
fn write_text_word(f: &mut Out, text: &str, base: u32) -> fmt::Result {
    let mut chars = text.char_indices().peekable();
    while let Some((off, c)) = chars.next() {
        let l0 = base + off as u32;
        if let Some((kind, decomposed)) = crate::text::script_char(c) {
            // set from its decomposition (C3's choice, K3.f): every base character written
            // is attributed to the source character
            let l1 = l0 + c.len_utf8() as u32;
            for (shift, run) in crate::text::script_pieces(kind, decomposed) {
                if let Some(k) = shift {
                    f.write_str(&crate::text::shift_open(k))?;
                }
                for b in run.chars() {
                    let t0 = f.buf.len() as u32;
                    if !b.is_alphanumeric() {
                        f.write_char('\\')?; // a markup escape
                    }
                    f.write_char(b)?;
                    f.map.push(SpanRec { t0, t1: f.buf.len() as u32, l0, l1, kind: "Char".into() });
                }
                if shift.is_some() {
                    f.write_str("];")?;
                }
            }
            continue;
        }
        // TeX's text ligatures are written as the characters they make; any other ASCII
        // punctuation is escaped, so that Typst's markup reads none of it (a list, heading
        // or enumeration marker, a label, a shorthand such as `...` or `-?`): the author's
        // characters are set as written
        let (out, len) = match c {
            '`' if chars.next_if(|&(_, n)| n == '`').is_some() => ('\u{201c}', 2),
            '`' => ('\u{2018}', 1),
            '-' if chars.next_if(|&(_, n)| n == '-').is_some() => {
                if chars.next_if(|&(_, n)| n == '-').is_some() { ('\u{2014}', 3) } else { ('\u{2013}', 2) }
            }
            c => (c, c.len_utf8() as u32),
        };
        let t0 = f.buf.len() as u32;
        if out.is_ascii_punctuation() {
            f.write_char('\\')?;
        }
        f.write_char(out)?;
        f.map.push(SpanRec { t0, t1: f.buf.len() as u32, l0, l1: l0 + len, kind: "Char".into() });
    }
    Ok(())
}

/// Characters of a run of text as Typst markup: ASCII punctuation escaped, so that
/// markup reads none of it (`#`, `$`, `*`, `_`, a label's `<`).
fn write_text_chars(f: &mut Out, s: &str) -> fmt::Result {
    for c in s.chars() {
        if c.is_ascii_punctuation() {
            f.write_char('\\')?;
        }
        f.write_char(c)?;
    }
    Ok(())
}

/// The characters a symbol's specification alias stands for, for a run of text: a Typst
/// symbol name (`arrow.l.dash`), a math shorthand (`<=>`), literal characters (`≎`, `\{`),
/// or a sequence of these (`::approx`); `None` when any of it is none of these.
fn text_alias(alias: &str) -> Option<String> {
    if let Some(c) = typst_sym_char_raw(alias) {
        return Some(c.to_string());
    }
    if let Some(c) = shorthand_char(alias) {
        return Some(c.to_string());
    }
    let mut out = String::new();
    let mut rest = alias.strip_prefix('\\').filter(|r| r.chars().count() == 1).unwrap_or(alias);
    while let Some(c) = rest.chars().next() {
        if c.is_ascii_alphabetic() {
            let end = rest.find(|c: char| !(c.is_ascii_alphabetic() || c == '.')).unwrap_or(rest.len());
            out.push_str(typst_sym_char_raw(rest[..end].trim_end_matches('.'))?);
            rest = &rest[end..];
        } else {
            out.push(c);
            rest = &rest[c.len_utf8()..];
        }
    }
    Some(out)
}

/// The text-mode font declaration a command node makes (`\small`, `\bf`, `\itshape`).
fn text_declaration(n: &SyntaxNode) -> Option<&'static str> {
    let cmd = CmdItem::cast(n.clone())?;
    let name = cmd.name_tok()?;
    crate::textmode::declaration(name.text().strip_prefix('\\')?)
}

fn unbrace(s: &str) -> &str {
    let s = s.strip_prefix(['{', '[']).unwrap_or(s);
    s.strip_suffix(['}', ']']).unwrap_or(s)
}

/// Wraps what was written from `at` in a call that `prefix` opens, keeping the source map.
fn wrap_at(f: &mut Out, at: usize, prefix: &str) {
    let body = f.buf[at..].trim_end().to_string();
    if body.is_empty() {
        return;
    }
    f.buf.truncate(at);
    f.buf.push_str(prefix);
    f.buf.push_str(&body);
    // Typst casts a lone symbol argument to a Symbol without a span; a trailing
    // `#none` keeps it content, so its glyph stays attributed.
    f.buf.push_str(if lone_symbol(&body) { " #none) " } else { ") " });
    // Records are pushed as their elements end, so those that start at or after
    // `at` are a suffix of the map: shift only that suffix (each wrap costs the
    // atom's own records, not the whole equation's).
    let shift = prefix.len() as u32;
    for r in f.map.iter_mut().rev() {
        if (r.t0 as usize) < at {
            break;
        }
        r.t0 += shift;
        r.t1 += shift;
    }
}

/// Opens an ordinary box (`class("normal", …)`) around what is written next, returning
/// where its body starts. The prefix goes first, not in after the body as `wrap_at` puts
/// it, because the body may trim the output before it (a `\text` run trims the space
/// before itself): the trim then stops at the prefix's comma.
fn open_box(f: &mut Out) -> usize {
    f.buf.push_str("class(\"normal\", ");
    f.buf.len()
}

/// Closes [`open_box`]'s box, keeping a lone symbol content as `wrap_at` does (and a body
/// that wrote nothing an empty box).
fn close_box(f: &mut Out, body: usize) {
    let text = f.buf.get(body..).unwrap_or("").trim();
    f.buf.push_str(if text.is_empty() { "zws) " } else if lone_symbol(text) { " #none) " } else { ") " });
}

/// A body that Typst would read as one symbol: an identifier, a shorthand or an escape.
fn lone_symbol(body: &str) -> bool {
    !body.is_empty() && !body.contains(|c: char| c.is_whitespace() || "()[]\"#,".contains(c)) || (body.starts_with('\\') && body.chars().count() == 2)
}

/// The arrow of amsmath's and mathtools' extensible arrows (mitex's `arrow-handle` list).
pub(crate) fn x_arrow(name: &str) -> Option<&'static str> {
    const ARROWS: &[(&str, &str)] = &[
        ("xleftarrow", "arrow.l"), ("xrightarrow", "arrow.r"), ("xLeftarrow", "arrow.l.double"),
        ("xRightarrow", "arrow.r.double"), ("xleftrightarrow", "arrow.l.r"),
        ("xLeftrightarrow", "arrow.l.r.double"), ("xhookleftarrow", "arrow.l.hook"),
        ("xhookrightarrow", "arrow.r.hook"), ("xtwoheadleftarrow", "arrow.l.twohead"),
        ("xtwoheadrightarrow", "arrow.r.twohead"), ("xleftharpoonup", "harpoon.lt"),
        ("xrightharpoonup", "harpoon.rt"), ("xleftharpoondown", "harpoon.lb"),
        ("xrightharpoondown", "harpoon.rb"), ("xleftrightharpoons", "harpoons.ltrb"),
        ("xrightleftharpoons", "harpoons.rtlb"), ("xtofrom", "arrows.rl"), ("xmapsto", "arrow.r.bar"),
        ("xlongequal", "eq"),
    ];
    let (_, sym) = ARROWS.iter().find(|(n, _)| *n == name)?;
    typst_sym_char_raw(sym)
}

fn typst_sym_char_raw(name: &str) -> Option<&'static str> {
    let mut parts = name.splitn(2, '.');
    let head = parts.next()?;
    let rest = parts.next().unwrap_or("");
    let codex::Def::Module(sym) = codex::ROOT.get("sym")?.def else { return None };
    let codex::Def::Symbol(s) = sym.get(head)?.def else { return None };
    s.get(codex::ModifierSet::from_raw_dotted(rest)).map(|(c, _)| c)
}

/// The math alphabets (fontmath.ltx, amsfonts): commands that set their argument in a
/// font of their own, as a group. amsbsy's `\boldsymbol` and `\pmb` are not among them:
/// they keep a lone symbol's class (`\math@atom`), and their bold math fonts join nothing
/// outside them.
const MATH_ALPHABETS: &[&str] = &[
    "mathrm", "mathbf", "mathit", "mathsf", "mathtt", "mathnormal", "mathbb", "Bbb", "mathcal",
    "mathfrak", "mathscr",
];

/// The math italic character for a lowercase Greek letter (with the variants), `\partial`,
/// `\imath` and `\jmath`, the characters fontmath.ltx's codes put in the math italic font
/// whatever the alphabet: Unicode's mathematical italic code points, which Typst does not
/// restyle; in the bold math version (`bold`), the bold italic ones (cmmib), where Unicode
/// has them.
fn math_italic(c: &str, bold: bool) -> Option<char> {
    let mut chars = c.chars();
    let (Some(ch), None) = (chars.next(), chars.next()) else { return None };
    let code = match ch {
        'α'..='ω' => 0x1D6FC + (ch as u32 - 'α' as u32),
        '∂' => 0x1D715,
        'ϵ' => 0x1D716,
        'ϑ' => 0x1D717,
        'ϰ' => 0x1D718,
        'ϕ' => 0x1D719,
        'ϱ' => 0x1D71A,
        'ϖ' => 0x1D71B,
        'ı' => 0x1D6A4,
        'ȷ' => 0x1D6A5,
        _ => return None,
    };
    // the bold italic Greek block follows the italic one, 0x3A on
    let code = if bold && (0x1D6FC..=0x1D71B).contains(&code) { code + 0x3A } else { code };
    char::from_u32(code)
}

/// A named operator as upright letters, each a glyph of the math font, so in scripts each
/// takes its script variant (cmr7 and cmr5 in TeX) as a text run would not. A space is
/// `\,`, as amsopn.sty spells `\liminf` (`lim\,inf`). Between letters, the kern of the
/// roman font of the style (TeX's rule 14 kerns adjacent characters of one font in math
/// too): [`roman_kern`]. `src`, when the letters were typed (`\operatorname{…}`), gives
/// each letter's source offset, and each glyph is attributed to its own letter (FD13);
/// a named operator's letters keep the command's span.
fn write_op(f: &mut Out, text: &str, limits: bool, style: Style, src: Option<&[u32]>) -> fmt::Result {
    f.write_str("op(upright(")?;
    let mut n = 0;
    for (i, word) in text.split(' ').enumerate() {
        if i > 0 {
            write!(f, "#h({:.6}em) ", 3.0 / 18.0 * style.mu())?;
        }
        let mut prev = None;
        for c in word.chars() {
            if let Some(k) = prev.and_then(|p| roman_kern(style, p, c)) {
                write!(f, "#h({k}em) ")?;
            }
            let t0 = f.buf.len() as u32;
            f.write_char(c)?;
            if let Some(&l0) = src.and_then(|s| s.get(n)) {
                f.map.push(SpanRec { t0, t1: f.buf.len() as u32, l0, l1: l0 + c.len_utf8() as u32, kind: "Char".into() });
            }
            f.write_char(' ')?;
            n += 1;
            prev = Some(c);
        }
    }
    write!(f, "), limits: #{limits}) ")
}

/// The kern between two letters in the roman font of `style`, in em of its size: at text
/// size Palladion Text's (cmr10's), in scripts cmr7's and cmr5's (`tftopl`, written to
/// `fonts/operator-kerns.tsv` by `make_palladion_math.py`).
fn roman_kern(style: Style, l: char, r: char) -> Option<f64> {
    static TABLE: std::sync::OnceLock<std::collections::HashMap<(u8, char, char), f64>> = std::sync::OnceLock::new();
    let table = TABLE.get_or_init(|| {
        let mut t = std::collections::HashMap::new();
        let rows = |text: &'static str| text.lines().filter(|l| !l.starts_with('#')).map(|l| l.split('\t').collect::<Vec<_>>());
        for r in rows(include_str!("../fonts/PalladionText-kerns.tsv")) {
            if let [ "Regular", l, rt, k] = r[..] {
                if let (Some(a), Some(b)) = (single_letter(l), single_letter(rt)) {
                    t.insert((10, a, b), k.parse::<f64>().unwrap() / 1000.0);
                }
            }
        }
        for r in rows(include_str!("../fonts/operator-kerns.tsv")) {
            if let [size, l, rt, k] = r[..] {
                if let (Some(a), Some(b)) = (single_letter(l), single_letter(rt)) {
                    t.insert((size.parse().unwrap(), a, b), k.parse::<f64>().unwrap() / 1000.0);
                }
            }
        }
        t
    });
    let size = match style {
        Style::D | Style::T => 10,
        Style::S => 7,
        Style::SS => 5,
    };
    table.get(&(size, l, r)).copied()
}

/// The letters, each with its source offset, of an argument made only of letters and
/// spaces (a braced group or a single letter), or `None`.
fn operator_letters(arg: &LatexSyntaxElem) -> Option<Vec<(char, u32)>> {
    let node = arg.as_node()?;
    let mut letters = Vec::new();
    for t in node.descendants_with_tokens().filter_map(|x| x.into_token()) {
        match t.kind() {
            LatexSyntaxKind::TokenLBrace | LatexSyntaxKind::TokenRBrace | LatexSyntaxKind::TokenWhiteSpace => {}
            LatexSyntaxKind::TokenWord if t.text().chars().all(|c| c.is_ascii_alphabetic()) => {
                let at: u32 = t.text_range().start().into();
                letters.extend(t.text().char_indices().map(|(i, c)| (c, at + i as u32)));
            }
            _ => return None,
        }
    }
    (!letters.is_empty()).then_some(letters)
}

fn single_letter(s: &str) -> Option<char> {
    let mut it = s.chars();
    match (it.next(), it.next()) {
        (Some(c), None) if c.is_ascii_alphabetic() => Some(c),
        _ => None,
    }
}

/// Typst's predefined math operators (typst-library math/op.rs): name -> (text, limits).
fn typst_op(name: &str) -> Option<(&'static str, bool)> {
    const OPS: &[(&str, &str, bool)] = &[
        ("arccos", "arccos", false), ("arcsin", "arcsin", false), ("arctan", "arctan", false),
        ("arg", "arg", false), ("cos", "cos", false), ("cosh", "cosh", false), ("cot", "cot", false),
        ("coth", "coth", false), ("csc", "csc", false), ("csch", "csch", false), ("ctg", "ctg", false),
        ("deg", "deg", false), ("det", "det", true), ("dim", "dim", false), ("exp", "exp", false),
        ("gcd", "gcd", true), ("lcm", "lcm", true), ("hom", "hom", false), ("id", "id", false),
        ("im", "im", false), ("inf", "inf", true), ("ker", "ker", false), ("lg", "lg", false),
        ("lim", "lim", true), ("liminf", "lim inf", true), ("limsup", "lim sup", true),
        ("ln", "ln", false), ("log", "log", false), ("max", "max", true), ("min", "min", true),
        ("mod", "mod", false), ("Pr", "Pr", true), ("sec", "sec", false), ("sech", "sech", false),
        ("sin", "sin", false), ("sinc", "sinc", false), ("sinh", "sinh", false), ("sup", "sup", true),
        ("tan", "tan", false), ("tanh", "tanh", false), ("tg", "tg", false), ("tr", "tr", false),
    ];
    OPS.iter().find(|o| o.0 == name).map(|o| (o.1, o.2))
}

/// Map from mitex CST offsets to offsets in the original LaTeX, from the parser's record
/// of where each token was read (`TokenOrigin`). mitex's lexer is not offset-faithful:
/// a `\\begin{env}` / `\\end{env}` token carries only `env` as its text (it is widened to the
/// whole `\\begin{env}` here), and macro expansion splices in tokens of the macro's
/// definition and its arguments, which keep their own places in the input. Tokens of
/// built-in macros, which are not in the input, get an empty range where the last placed
/// token ended.
pub struct OffsetMap {
    toks: Vec<(u32, u32, u32, u32)>, // cst_start, cst_end, orig_start, orig_end
    /// `backward[i]`: how many of tokens 1..i start before the previous token ends in
    /// the source (a reordered macro argument, a macro body replayed after its use).
    backward: Vec<u32>,
}

impl OffsetMap {
    pub fn new(input: &str, root: &SyntaxNode, origins: &[mitex_parser::TokenOrigin]) -> Self {
        let env_names: std::collections::HashSet<u32> = root
            .descendants_with_tokens()
            .filter_map(|e| {
                let t = e.as_token()?;
                let pk = t.parent().map(|p| p.kind());
                (matches!(pk, Some(LatexSyntaxKind::ItemBegin | LatexSyntaxKind::ItemEnd))
                    && t.kind() == LatexSyntaxKind::TokenCommandSym)
                    .then(|| t.text_range().start().into())
            })
            .collect();
        let mut toks = Vec::with_capacity(origins.len());
        let mut last = 0u32;
        for o in origins {
            if o.len == 0 {
                continue;
            }
            let (cs, ce) = (o.cst, o.cst + o.len);
            let (os, oe) = match o.input {
                Some(os) if env_names.contains(&cs) => {
                    let (a, b) = (os as usize, (os + o.len) as usize);
                    let st = input[..a].rfind('\\').unwrap_or(a);
                    let en = input[b..].find('}').map_or(b, |q| b + q + 1);
                    (st as u32, en as u32)
                }
                Some(os) => (os, os + o.len),
                None => (last, last),
            };
            last = oe;
            toks.push((cs, ce, os, oe));
        }
        let mut backward = Vec::with_capacity(toks.len() + 1);
        backward.push(0);
        for i in 0..toks.len() {
            let back = i > 0 && toks[i].2 < toks[i - 1].3;
            backward.push(backward[i] + u32::from(back));
        }
        OffsetMap { toks, backward }
    }

    /// Whether the tokens of CST range [c0, c1) appear in the source in the same order,
    /// so that the range from the first one's start to the last one's end is honest.
    pub fn in_order(&self, c0: u32, c1: u32) -> bool {
        let i0 = self.toks.partition_point(|t| t.0 <= c0);
        let i1 = self.toks.partition_point(|t| t.0 < c1);
        // tokens i0..i1 (exclusive) follow the first token of the range
        i1 <= i0 || self.backward[i1] == self.backward[i0]
    }

    /// Token containing `off` (tokens are disjoint and sorted by CST start).
    fn find_start(&self, off: u32) -> Option<&(u32, u32, u32, u32)> {
        let i = self.toks.partition_point(|t| t.0 <= off);
        if i == 0 { return None; }
        let t = &self.toks[i - 1];
        (off < t.1).then_some(t)
    }

    fn find_end(&self, off: u32) -> Option<&(u32, u32, u32, u32)> {
        let i = self.toks.partition_point(|t| t.0 < off);
        if i == 0 { return None; }
        let t = &self.toks[i - 1];
        (off <= t.1).then_some(t)
    }

    pub fn start(&self, off: u32) -> u32 {
        match self.find_start(off) {
            Some(&(cs, ce, os, oe)) if ce - cs == oe - os => os + (off - cs),
            Some(&(_, _, os, _)) => os,
            None => self.toks.last().map(|t| t.3).unwrap_or(off),
        }
    }

    pub fn end(&self, off: u32) -> u32 {
        match self.find_end(off) {
            Some(&(cs, ce, os, oe)) if ce - cs == oe - os => os + (off - cs),
            Some(&(_, _, _, oe)) => oe,
            None => self.start(off),
        }
    }
}

/// LaTeX converted to Typst math markup. `map` is in CST offsets; `offsets` takes them
/// back to the LaTeX source.
pub(crate) struct Converted {
    pub typst: String,
    pub map: Vec<SpanRec>,
    pub tree: SyntaxNode,
    pub offsets: OffsetMap,
    /// Source (CST) ranges of the text-mode `''` ligatures: one node each in the tree.
    pub ligatures: Vec<(u32, u32)>,
    /// The paragraph boxes set (`\parbox`, `minipage`), in the order they were converted
    /// (read by the tests that compare them with LaTeX's).
    #[allow(dead_code)]
    pub paragraphs: Vec<SetParagraph>,
    /// The runs of text in mathematics set from TFM metrics (`texpar::text_box`), each with
    /// the CST offset of its argument: the markup holds a box of each one's size whose
    /// `TEXT_BOX_KEY` metadata names it, and the frame's walk puts its glyphs there.
    pub text_boxes: Vec<(u32, crate::texpar::TextBox)>,
}

/// The key of a text box's metadata in the markup (`Converted::text_boxes`).
pub(crate) const TEXT_BOX_KEY: &str = "pldn-tbox";

/// The text commands whose run in mathematics is set from TFM metrics (`texpar::text_box`),
/// when it holds nothing that box refuses.
const TFM_TEXT: &[&str] = &["text", "mbox", "textrm", "textnormal", "textup", "textmd", "textbf", "textit", "textsl"];

/// A paragraph box as it was set: where each piece of its body went.
#[derive(Debug, Clone, PartialEq)]
pub(crate) struct SetParagraph {
    pub width: f64,
    pub height: f64,
    pub depth: f64,
    /// each piece's baseline origin from the box's top left corner, in pt, and the source
    /// (CST) range it was converted from
    pub pieces: Vec<SetPiece>,
}

#[derive(Debug, Clone, Copy, PartialEq)]
pub(crate) struct SetPiece {
    pub x: f64,
    pub y: f64,
    /// its width
    pub w: f64,
    pub source: (u32, u32),
}

pub(crate) enum ConvertFailure {
    /// The input ran out of a hardening limit (macro budget, nesting depth).
    Limit(mitex_parser::ParseLimit),
    /// The LaTeX is not understood (unknown command, malformed construct).
    Convert(String),
    /// Typst refused what a paragraph box measures (its pieces).
    Compile(String),
}

/// Drop the whitespace that ends the output, keeping the space that ends an escape such
/// as Typst's `\ ` linebreak (an odd run of backslashes: `\\` is an escaped backslash),
/// and clip the records that reached into it.
fn trim_end(f: &mut Out) {
    let mut keep = f.buf.trim_end().len();
    let slashes = f.buf[..keep].bytes().rev().take_while(|&b| b == b'\\').count();
    if slashes % 2 == 1 && keep < f.buf.len() {
        keep += 1;
    }
    f.buf.truncate(keep);
    // record ends never decrease in push order: only a suffix reaches past `keep`
    for r in f.map.iter_mut().rev() {
        if r.t1 as usize <= keep {
            break;
        }
        r.t1 = keep as u32;
        r.t0 = r.t0.min(r.t1);
    }
}

/// LaTeX's math accents: the command, the accent character and its size relative to the
/// base. fontmath.ltx's are characters of cmr and cmmi, which no larger size follows, so
/// they keep their size over a base of any width (Typst would stretch them to it).
/// \widehat and \widetilde are Palladion Math's TeX sizes (fonts/README-PalladionMath.txt,
/// change 9), asked for at the base's width without Typst's 0.5 em short fall, which the
/// face's measurements make TeX's choice.
const TEX_ACCENTS: &[(&str, &str, &str)] = &[
    ("grave", "\\u{300}", "0%"),
    ("acute", "\\u{301}", "0%"),
    ("hat", "\\u{302}", "0%"),
    ("tilde", "\\u{303}", "0%"),
    ("bar", "\\u{304}", "0%"),
    ("breve", "\\u{306}", "0%"),
    ("dot", "\\u{307}", "0%"),
    ("ddot", "\\u{308}", "0%"),
    ("check", "\\u{30C}", "0%"),
    ("vec", "\\u{20D7}", "0%"),
    ("widehat", "\\u{EB12}", "100% + 0.5em"),
    ("widetilde", "\\u{EB13}", "100% + 0.5em"),
];

/// The class Typst would infer for a command's symbol: its shorthand or `sym` character,
/// or the private-use character of a glyph of Palladion Math's own (ordinary to Typst,
/// so that a relation among them is given its class).
fn sym_char(name: &str) -> Option<char> {
    let alias = crate::spec::spec()
        .get_cmd(name)
        .and_then(|c| c.alias.as_deref())
        .unwrap_or(name);
    if let Some((_, c)) = typst::syntax::ast::MathShorthand::LIST.iter().find(|(k, _)| *k == alias) {
        return Some(*c);
    }
    let mut chars = alias.chars();
    if let (Some(c @ '\u{E000}'..='\u{F8FF}'), None) = (chars.next(), chars.next()) {
        return Some(c);
    }
    let s = typst_sym_char_raw(alias)?;
    let mut it = s.chars();
    let c = it.next()?;
    it.next().is_none().then_some(c)
}

/// Convert LaTeX math (a `MathTex` body, display style) to Typst math markup with a
/// source map, under the parser's hardening limits.
pub(crate) fn convert(input: &str) -> Result<Converted, ConvertFailure> {
    convert_in(input, false)
}

/// `convert`, for a formula in text style when `inline` (a Tex paragraph's `$…$`), whose
/// scripts and fraction parts are a style further down than a display's.
pub(crate) fn convert_in(input: &str, inline: bool) -> Result<Converted, ConvertFailure> {
    let spec = crate::spec::spec();
    let (node, origins) = mitex_parser::parse_limited(input, spec.clone()).map_err(ConvertFailure::Limit)?;
    let offsets = OffsetMap::new(input, &node, &origins);
    let mut ctx = Converter::new(LaTeXMode::Math);
    ctx.source = Some((input.to_string(), offsets));
    ctx.tex = crate::texspace::analyze_in(&node, if inline { Style::T } else { Style::D }, &sym_char);
    let mut out = Out::default();
    // Manim sets a MathTex body in `align*`: a body with several rows gets its row model
    fn row_break(n: &SyntaxNode) -> bool {
        n.children_with_tokens().any(|c| match c {
            rowan::NodeOrToken::Node(c) => c.kind() == LatexSyntaxKind::ItemNewLine || (c.kind() == LatexSyntaxKind::ItemText && row_break(&c)),
            rowan::NodeOrToken::Token(t) => t.kind() == LatexSyntaxKind::ItemNewLine,
        })
    }
    if row_break(&node) {
        out.buf.push_str(ALIGN_STRUT);
        ctx.strut_end = Some(out.buf.len());
    }
    ctx.convert(&mut out, LatexSyntaxElem::Node(node.clone()), spec)
        .map_err(|e| match e {
            ConvertError::Compile(m) => ConvertFailure::Compile(m),
            e => ConvertFailure::Convert(e.to_string()),
        })?;
    let (_, offsets) = ctx.source.take().expect("the source, set above");
    Ok(Converted { typst: out.buf, map: out.map, tree: node, offsets, ligatures: ctx.ligatures, paragraphs: ctx.paragraphs, text_boxes: ctx.text_boxes })
}

/// A paragraph box's body as it is collected (`Converter::paragraph_box`): its pieces, each
/// Typst markup with its own source records, and the list of pieces, glue and breaks.
struct Para {
    pieces: Vec<Out>,
    items: Vec<crate::paragraph::Item>,
    /// each finished segment's paragraph parameters (`paragraph::set`)
    seg_params: Vec<crate::paragraph::Params>,
    params: crate::paragraph::Params,
    /// TeX's space factor after the last character
    sf: u32,
    /// the last item is a piece still being written
    open: bool,
    /// the current paragraph has begun (TeX's horizontal mode): a space before it is dropped
    started: bool,
    /// line ends in the current run of white space (two make a paragraph break)
    newlines: u32,
    /// the font changes in force, outermost first: what opens and closes each in a piece,
    /// and its series and shape
    styles: Vec<RunStyle>,
    /// how many of `styles` the open piece has opened
    opened: usize,
    /// the segments (runs between forced breaks) of the current paragraph so far
    segments: usize,
    /// the last item is the interword glue of white space (a second space adds none)
    spaced: bool,
    /// `\noindent` before the paragraph began
    noindent: bool,
    /// `\parskip` as the current paragraph began
    parskip: f64,
}

struct RunStyle {
    open: String,
    close: &'static str,
    /// the font size it selects, in pt
    size: Option<f64>,
    bold: Option<bool>,
    italic: Option<bool>,
}

impl Para {
    fn new() -> Self {
        let params = crate::paragraph::Params::default();
        Para {
            pieces: vec![],
            items: vec![],
            seg_params: vec![],
            params,
            sf: 1000,
            open: false,
            started: false,
            newlines: 0,
            styles: vec![],
            opened: 0,
            segments: 0,
            spaced: false,
            noindent: false,
            parskip: 0.0,
        }
    }

    /// The font size in force, in pt.
    fn size(&self) -> f64 {
        self.styles.iter().rev().find_map(|s| s.size).unwrap_or(10.0)
    }

    /// Begins a paragraph (TeX's horizontal mode) where it has not begun: its indent first.
    fn begin(&mut self) {
        if !self.started {
            self.started = true;
            // TeX appends \parskip as the paragraph begins: its value then holds
            self.parskip = self.params.parskip;
            if self.params.parindent != 0.0 && !self.noindent {
                self.items.push(crate::paragraph::Item::Glue {
                    w: self.params.parindent,
                    stretch: crate::paragraph::Flex::default(),
                    shrink: 0.0,
                    breakable: false,
                });
            }
            self.noindent = false;
        }
    }

    /// Closes the open piece's font changes; the next material starts a new piece.
    fn close(&mut self) {
        if self.open {
            let f = self.pieces.last_mut().unwrap();
            for st in self.styles[..self.opened].iter().rev() {
                f.buf.push_str(st.close);
            }
            self.opened = 0;
            self.open = false;
        }
    }

    /// The piece material goes into, opened with the font changes in force.
    fn piece(&mut self) -> &mut Out {
        if !self.open {
            self.begin();
            self.pieces.push(Out::default());
            self.items.push(crate::paragraph::Item::Piece(self.pieces.len() - 1));
            self.open = true;
            self.spaced = false;
        }
        let f = self.pieces.last_mut().unwrap();
        while self.opened < self.styles.len() {
            f.buf.push_str(&self.styles[self.opened].open);
            self.opened += 1;
        }
        f
    }

    fn push_style(&mut self, st: RunStyle) {
        self.styles.push(st);
    }

    fn pop_styles(&mut self, to: usize) {
        while self.styles.len() > to {
            if self.open && self.opened == self.styles.len() {
                let close = self.styles.last().unwrap().close;
                self.pieces.last_mut().unwrap().buf.push_str(close);
                self.opened -= 1;
            }
            self.styles.pop();
        }
    }

    /// The interword glue after the last character (TeX §1041–§1044), breakable or a tie.
    fn space(&mut self, sf: u32, breakable: bool) {
        if !self.started {
            return;
        }
        self.close();
        let bold = self.styles.iter().rev().find_map(|s| s.bold).unwrap_or(false);
        let italic = self.styles.iter().rev().find_map(|s| s.italic).unwrap_or(false);
        let (w, st, sh, extra) = crate::textmode::interword(bold, italic);
        // cmr10's spaces scaled to the size in force
        let k = self.size() / 10.0;
        let (w, st, sh, extra) = (w * k, st * k, sh * k, extra * k);
        let f = f64::from(sf) / 1000.0;
        let w = if sf >= 2000 { w + extra } else { w };
        let stretch = crate::paragraph::Flex::finite(st * f);
        self.items.push(crate::paragraph::Item::Glue { w, stretch, shrink: sh / f, breakable });
        self.spaced = breakable;
    }

    fn glue(&mut self, w: f64, stretch: crate::paragraph::Flex) {
        self.close();
        self.begin();
        self.items.push(crate::paragraph::Item::Glue { w, stretch, shrink: 0.0, breakable: true });
        self.spaced = false;
    }

    /// A forced break: the end of a paragraph (`par`), whose lines take the alignment in
    /// force at its end, or a line break inside one, which TeX has outside a paragraph
    /// only as an error (LaTeX's "There's no line here to end"; dropped here).
    fn brk(&mut self, skip: f64, justify: bool, par: bool) {
        self.close();
        if self.started {
            self.items.push(crate::paragraph::Item::Break { skip, justify, par });
            self.segments += 1;
            if par {
                self.end_paragraph();
            }
        } else if let Some(crate::paragraph::Item::Break { skip: s, .. }) = self.items.last_mut() {
            *s += skip;
        }
        self.started = !par && self.started;
        self.sf = 1000;
    }

    /// Ends the paragraph: each of its segments takes the alignment in force.
    fn end_paragraph(&mut self) {
        let params = crate::paragraph::Params { parskip: self.parskip, ..self.params };
        self.seg_params.extend(std::iter::repeat_n(params, self.segments));
        self.segments = 0;
    }

    /// `\\`: under `\raggedright`, `\centering` and `\raggedleft` LaTeX's `\@centercr`, which
    /// ends the paragraph; otherwise `\@normalcr`, a line break inside it.
    fn newline(&mut self, skip: f64) {
        let par = !matches!(self.params.align, crate::paragraph::Align::Justified);
        self.brk(skip, false, par);
    }

    /// The end of the box's body (LaTeX's `\@@par`).
    fn finish(&mut self) {
        self.close();
        self.segments += 1;
        self.end_paragraph();
    }
}

impl Converter {
    /// `\parbox[pos][height][inner-pos]{width}{text}`, as LaTeX sets it (`paragraph`).
    fn convert_parbox(&mut self, f: &mut Out, elem: &LatexSyntaxElem, spec: &CommandSpec) -> Result<(), ConvertError> {
        let args: Vec<SyntaxNode> = elem.as_node().unwrap().children().filter(|c| c.kind() == LatexSyntaxKind::ClauseArgument).collect();
        let (opts, rest): (Vec<_>, Vec<_>) = args.into_iter().partition(|a| a.first_child().is_some_and(|c| c.kind() == LatexSyntaxKind::ItemBracket));
        let [width, body] = &rest[..] else { return Err("\\parbox needs a width and a text".into()) };
        let body: Vec<LatexSyntaxElem> = body.first_child().map(|c| c.children_with_tokens().collect()).unwrap_or_default();
        self.paragraph_box(f, "\\parbox", &opts, width, body, spec)
    }

    /// `\begin{minipage}[pos][height][inner-pos]{width} … \end{minipage}`: a `\parbox`.
    fn convert_minipage(&mut self, f: &mut Out, elem: &LatexSyntaxElem, spec: &CommandSpec) -> Result<(), ConvertError> {
        let env = EnvItem::cast(elem.as_node().unwrap().clone()).unwrap();
        let (opts, rest): (Vec<_>, Vec<_>) =
            env.arguments().partition(|a| a.first_child().is_some_and(|c| c.kind() == LatexSyntaxKind::ItemBracket));
        let [width] = &rest[..] else { return Err("minipage needs a width".into()) };
        let body: Vec<LatexSyntaxElem> = elem
            .as_node()
            .unwrap()
            .children_with_tokens()
            .filter(|c| !matches!(c.kind(), LatexSyntaxKind::ItemBegin | LatexSyntaxKind::ItemEnd))
            .collect();
        self.paragraph_box(f, "minipage", &opts, width, body, spec)
    }

    /// A box `width` wide whose body is set in paragraphs, as TeX's `\vbox` in LaTeX's
    /// `\parbox` (`paragraph`): the body is converted into pieces, which are measured,
    /// broken into lines and placed. Written as a Typst box of the paragraph's size whose
    /// pieces are placed in it, each as `pldnpiece` sets it, so a piece's glyphs keep the
    /// records it was converted with.
    fn paragraph_box(
        &mut self,
        f: &mut Out,
        what: &str,
        opts: &[SyntaxNode],
        width: &SyntaxNode,
        body: Vec<LatexSyntaxElem>,
        spec: &CommandSpec,
    ) -> Result<(), ConvertError> {
        use crate::paragraph::Pos;
        let pos = match opts.first().map(|o| unbrace(o.text().to_string().trim()).trim().to_string()).as_deref() {
            None | Some("c") => Pos::Center,
            Some("t") => Pos::Top,
            Some("b") => Pos::Bottom,
            Some(p) => return Err(format!("{what}: position [{p}] is not one of t, c, b").into()),
        };
        if opts.len() > 1 {
            return Err(format!("{what}: a height and an inner position are not supported").into());
        }
        let wtext = width.text().to_string();
        let hsize = crate::textmode::dimen_pt(unbrace(wtext.trim()))
            .ok_or_else(|| format!("{what}: {} is not a width the library reads", wtext.trim()))?;
        let mode = self.enter_mode(LaTeXMode::Text);
        let (skip, quote, after) = (self.skip_next_space, self.last_quote.take(), self.after_text);
        self.skip_next_space = true;
        let mut par = Para::new();
        let r = self.collect(&mut par, body, spec);
        par.finish();
        self.exit_mode(mode);
        (self.skip_next_space, self.last_quote, self.after_text) = (skip, quote, after);
        r?;
        if let Some((name, _)) = self.pending_param.take() {
            return Err(format!("\\{name} needs a value").into());
        }
        let markup: Vec<String> = par.pieces.iter().map(|p| p.buf.clone()).collect();
        let m = if markup.is_empty() {
            vec![]
        } else {
            crate::paragraph::measure(&markup).map_err(|e| ConvertError::Compile(e.message))?
        };
        let set = crate::paragraph::set(&par.items, &m, hsize, &par.seg_params, pos);
        if matches!(mode, LaTeXMode::Math) {
            trim_end(f);
        }
        write!(f, "#box(width: {:.6}pt, height: {:.6}pt, baseline: {:.6}pt)[", set.width, set.height + set.depth, set.depth)?;
        let mut pieces: Vec<Option<Out>> = par.pieces.into_iter().map(Some).collect();
        let mut placed = Vec::with_capacity(set.at.len());
        for (k, x, y) in set.at {
            let p = pieces[k].as_ref().expect("each piece is placed once");
            let l0 = p.map.iter().map(|r| r.l0).min().unwrap_or(0);
            let l1 = p.map.iter().map(|r| r.l1).max().unwrap_or(0);
            placed.push(SetPiece { x, y, w: m[k].w, source: (l0, l1) });
            write!(f, "#place(top + left, dx: {x:.6}pt, dy: {:.6}pt, pldnpiece[", y - m[k].h)?;
            let p = pieces[k].take().expect("each piece is placed once");
            let base = f.buf.len() as u32;
            f.buf.push_str(&p.buf);
            f.map.extend(p.map.into_iter().map(|r| SpanRec { t0: r.t0 + base, t1: r.t1 + base, ..r }));
            f.write_str("])")?;
        }
        f.write_str("];")?;
        if matches!(mode, LaTeXMode::Math) {
            self.after_text = true;
        }
        self.paragraphs.push(SetParagraph { width: set.width, height: set.height, depth: set.depth, pieces: placed });
        Ok(())
    }

    /// Converts a paragraph box's body into `par`, element by element (`paragraph_box`).
    fn collect(&mut self, par: &mut Para, elems: Vec<LatexSyntaxElem>, spec: &CommandSpec) -> Result<(), ConvertError> {
        use LatexSyntaxKind::*;
        let mut i = 0;
        while i < elems.len() {
            let elem = elems[i].clone();
            i += 1;
            let kind = elem.kind();
            // a kern's length (texspace's `consumed`), read by the kern
            let range = elem.text_range();
            if self.tex.consumed_at(range.start().into()).is_some_and(|end| u32::from(range.end()) <= end) {
                continue;
            }
            if !matches!(kind, TokenWhiteSpace | TokenLineBreak) {
                par.newlines = 0;
            }
            // a parameter's value (`\hyphenpenalty=10000`)
            if let (Some((name, dimen)), false) = (self.pending_param, matches!(kind, ItemText | ClauseArgument)) {
                match kind {
                    TokenWhiteSpace | TokenLineBreak => continue,
                    TokenWord => {
                        let text = elem.as_token().unwrap().text().to_string();
                        if text.chars().all(|c| c == '=') {
                            continue;
                        }
                        let (mut v, used) = crate::textmode::parameter_value(&text, dimen).ok_or_else(|| format!("\\{name} needs a value"))?;
                        if dimen && (text[..used].ends_with("em") || text[..used].ends_with("ex")) {
                            // em and ex of the font in force
                            v *= par.size() / 10.0;
                        }
                        self.pending_param = None;
                        set_parameter(&mut par.params, name, v)?;
                        self.skip_next_space = true;
                        if used < text.len() {
                            self.skip_next_space = false;
                            self.word(par, &text[used..], u32::from(elem.text_range().start()) + used as u32)?;
                        }
                        continue;
                    }
                    _ => Err(format!("\\{name} needs a value"))?,
                }
            }
            match kind {
                TokenWhiteSpace | TokenLineBreak => {
                    if self.skip_next_space {
                        continue;
                    }
                    let text = match &elem {
                        LatexSyntaxElem::Token(t) => t.text().to_string(),
                        LatexSyntaxElem::Node(n) => n.text().to_string(),
                    };
                    let had = par.newlines;
                    par.newlines += text.matches('\n').count() as u32;
                    if par.newlines >= 2 {
                        // a blank line: \par (the space before it goes with it)
                        if had < 2 {
                            if let Some(crate::paragraph::Item::Glue { .. }) = par.items.last() {
                                par.items.pop();
                            }
                            par.brk(0.0, false, true);
                        }
                    } else if !par.spaced || par.open {
                        par.space(par.sf, true);
                    }
                }
                // runs of text, and what the parser groups in them (parentheses, brackets, a
                // word with its apostrophe): their spaces are the paragraph's
                ItemText | ItemParen | ItemBracket | ItemAttachComponent | ClauseArgument => {
                    let children = elem.as_node().unwrap().children_with_tokens().collect();
                    self.collect(par, children, spec)?;
                }
                ItemCurly if empty_group(&elem) => {
                    // `{}`: TeX's group boundary ends a ligature and a kern, as in `f{}i`
                    if par.open {
                        par.piece().write_str(GROUP_BOUNDARY)?;
                    }
                }
                ItemCurly => {
                    // a group: font changes and paragraph parameters set inside it end with it
                    let (styles, params) = (par.styles.len(), par.params);
                    let children = elem.as_node().unwrap().children_with_tokens().collect();
                    self.collect(par, children, spec)?;
                    par.pop_styles(styles);
                    par.params = params;
                }
                TokenComment => {
                    // `%` ends the line: its end and the next line's leading spaces are gone
                    if elems.get(i).is_some_and(|e| e.kind() == TokenLineBreak && e.as_token().is_some_and(|t| t.text().matches('\n').count() == 1)) {
                        i += 1;
                        while elems.get(i).is_some_and(|e| e.kind() == TokenWhiteSpace) {
                            i += 1;
                        }
                        // the next line begins: a line end now is a blank line's, a \par
                        par.newlines = 1;
                    }
                }
                TokenLBrace | TokenRBrace | ItemBlockComment => {}
                TokenWord => {
                    let text = elem.as_token().unwrap().text().to_string();
                    let base: u32 = elem.text_range().start().into();
                    let cut = self.tex.consumed_at(base).map_or(0, |end| (end - base) as usize);
                    self.skip_next_space = false;
                    self.word(par, &text[cut..], base + cut as u32)?;
                }
                TokenTilde => {
                    self.skip_next_space = false;
                    par.begin();
                    par.space(1000, false);
                }
                ItemNewLine => {
                    // `\\[skip]`: a forced break, then the optional skip; `\\*` forbids a page
                    // break, which a box has none of
                    let mut skip = 0.0;
                    let mut j = i;
                    while j < elems.len() && elems[j].kind().is_trivia() {
                        j += 1;
                    }
                    if let Some(next) = elems.get(j) {
                        let t = match next {
                            LatexSyntaxElem::Token(t) => t.text().to_string(),
                            LatexSyntaxElem::Node(n) => n.text().to_string(),
                        };
                        let mut next = next.clone();
                        let mut t = t;
                        if t == "*" {
                            // `\\*`, then its optional skip as after `\\`
                            i = j + 1;
                            j = i;
                            while j < elems.len() && elems[j].kind().is_trivia() {
                                j += 1;
                            }
                            match elems.get(j) {
                                Some(n) => {
                                    next = n.clone();
                                    t = match n {
                                        LatexSyntaxElem::Token(t) => t.text().to_string(),
                                        LatexSyntaxElem::Node(n) => n.text().to_string(),
                                    };
                                }
                                None => t = String::new(),
                            }
                        }
                        if !t.is_empty() && matches!(next.kind(), ItemBracket | TokenLBracket) {
                            // `[skip]`: a node, or its tokens when the parser leaves them
                            let (arg, end) = if next.kind() == ItemBracket {
                                (t.clone(), j)
                            } else {
                                let close = (j + 1..elems.len())
                                    .find(|&k| elems[k].kind() == TokenRBracket)
                                    .ok_or("\\\\[: the skip has no closing bracket")?;
                                let text: String = elems[j..=close]
                                    .iter()
                                    .map(|e| match e {
                                        LatexSyntaxElem::Token(t) => t.text().to_string(),
                                        LatexSyntaxElem::Node(n) => n.text().to_string(),
                                    })
                                    .collect();
                                (text, close)
                            };
                            skip = match crate::textmode::dimen(unbrace(arg.trim())) {
                                Some(crate::textmode::Dimen::Pt(v)) => v,
                                // an em of the font in force
                                Some(crate::textmode::Dimen::Em(v)) => v * par.size(),
                                None => Err(format!("\\\\{}: not a length the library reads", arg.trim()))?,
                            };
                            i = end + 1;
                        }
                    }
                    par.newline(skip);
                    self.skip_next_space = true;
                }
                ItemCmd => {
                    self.skip_next_space = false;
                    self.command(par, &elem, spec)?;
                }
                ItemFormula => {
                    self.skip_next_space = false;
                    self.atom(par, elem, spec)?;
                    par.sf = 1000;
                }
                _ => {
                    self.skip_next_space = false;
                    let c = match &elem {
                        LatexSyntaxElem::Token(t) => t.text().chars().last(),
                        LatexSyntaxElem::Node(_) => None,
                    };
                    self.atom(par, elem, spec)?;
                    par.sf = c.map_or(1000, |c| crate::textmode::space_factor(par.sf, crate::textmode::sfcode(c)));
                }
            }
        }
        Ok(())
    }

    /// Material converted as the run of text it is in, into the open piece.
    fn atom(&mut self, par: &mut Para, elem: LatexSyntaxElem, spec: &CommandSpec) -> Result<(), ConvertError> {
        if !par.open {
            self.last_quote = None;
        }
        let piece = par.piece();
        self.convert(piece, elem, spec)
    }

    /// A word of text, split after each explicit hyphen or dash: TeX may break there, at
    /// `\exhyphenpenalty`.
    fn word(&mut self, par: &mut Para, text: &str, base: u32) -> Result<(), ConvertError> {
        let b = text.as_bytes();
        let mut start = 0;
        let mut k = 0;
        while k < b.len() {
            if b[k] == b'-' {
                while k < b.len() && b[k] == b'-' {
                    k += 1;
                }
                if k < b.len() {
                    self.write_word(par, &text[start..k], base + start as u32)?;
                    par.close();
                    par.items.push(crate::paragraph::Item::ExHyphen);
                    par.spaced = false;
                    start = k;
                }
                continue;
            }
            k += 1;
        }
        self.write_word(par, &text[start..], base + start as u32)
    }

    fn write_word(&mut self, par: &mut Para, text: &str, base: u32) -> Result<(), ConvertError> {
        if text.is_empty() {
            return Ok(());
        }
        if !par.open {
            self.last_quote = None;
        }
        write_text_word(par.piece(), text, base)?;
        for c in text.chars() {
            par.sf = crate::textmode::space_factor(par.sf, crate::textmode::sfcode(c));
        }
        Ok(())
    }

    /// A command in a paragraph box: a break, a skip, a declaration of the paragraph's
    /// alignment or of a font change to the end of its group, a style command whose text
    /// may break inside it, or material.
    fn command(&mut self, par: &mut Para, elem: &LatexSyntaxElem, spec: &CommandSpec) -> Result<(), ConvertError> {
        use crate::paragraph::{Align, Flex};
        let cmd = CmdItem::cast(elem.as_node().unwrap().clone()).unwrap();
        let name = cmd.name_tok().unwrap().text()[1..].to_string();
        let args: Vec<SyntaxNode> = cmd.syntax().children().filter(|c| c.kind() == LatexSyntaxKind::ClauseArgument).collect();
        let word = name.chars().all(|c| c.is_ascii_alphabetic());
        let mut skip_space = word;
        match name.as_str() {
            "par" => par.brk(0.0, false, true),
            "newline" => par.brk(0.0, false, false),
            "linebreak" => par.brk(0.0, true, false),
            "raggedright" => par.params.align = Align::RaggedRight,
            "centering" => par.params.align = Align::Centering,
            "raggedleft" => par.params.align = Align::RaggedLeft,
            "sloppy" => (par.params.tolerance, par.params.emergency_stretch) = (9999, 30.0),
            "fussy" => (par.params.tolerance, par.params.emergency_stretch) = (200, 0.0),
            // each begins the paragraph (TeX's horizontal mode), \noindent with no indent
            "noindent" => {
                par.noindent = !par.started;
                par.begin();
            }
            "indent" | "leavevmode" => par.begin(),
            "relax" => {}
            "" => {
                // `\ `: an interword space at the normal space factor
                par.space(1000, true);
                skip_space = true;
            }
            "quad" | "qquad" | "enskip" if args.is_empty() => {
                let em = match name.as_str() {
                    "quad" => 1.0,
                    "qquad" => 2.0,
                    _ => 0.5,
                };
                // an em of the font in force
                par.glue(em * par.size(), Flex::default());
            }
            "hfil" | "hfill" if args.is_empty() => {
                let fil = if name == "hfil" { Flex { fil: 1.0, ..Flex::default() } } else { Flex { fill: 1.0, ..Flex::default() } };
                par.glue(0.0, fil);
            }
            "hspace" => {
                let [arg] = &args[..] else { return Err("\\hspace needs a length".into()) };
                let text = arg.text().to_string();
                let w = match crate::textmode::dimen(unbrace(text.trim())) {
                    Some(crate::textmode::Dimen::Pt(v)) => v,
                    Some(crate::textmode::Dimen::Em(v)) => v * par.size(),
                    None => return Err(format!("\\hspace: {text} is not a length the library reads").into()),
                };
                par.glue(w, Flex::default());
                skip_space = false;
            }
            n if crate::textmode::parameter(n).is_some() => {
                let known = crate::textmode::PARAMETERS.iter().find(|p| **p == n).copied().unwrap();
                self.pending_param = Some((known, crate::textmode::parameter(n).unwrap()));
                skip_space = false;
            }
            n if crate::textmode::declaration(n).is_some() => {
                let decl = crate::textmode::declaration(n).unwrap();
                let (bold, italic) = style_of(decl);
                let size = size_of(n);
                if let Some((_, skip)) = size {
                    // LaTeX's size commands set \baselineskip with the size (size10.clo)
                    par.params.baselineskip = skip;
                }
                par.push_style(RunStyle { open: format!("#[#set text({decl});"), close: "]", size: size.map(|s| s.0), bold, italic });
                // a greedy form (`\bf`) holds the rest of its group as its argument
                for arg in &args {
                    self.skip_next_space = true;
                    self.collect(par, arg.children_with_tokens().collect(), spec)?;
                }
            }
            n if TEXT_STYLES.iter().any(|(s, _)| *s == n) && args.len() == 1 => {
                // a style command around text that may break: each piece of its text in it
                let (_, call) = TEXT_STYLES.iter().find(|(s, _)| *s == n).unwrap();
                let (bold, italic) = style_of(call);
                let open = if call.starts_with('#') { format!("{call}[") } else { format!("#text({call})[") };
                let depth = par.styles.len();
                par.push_style(RunStyle { open, close: "]", size: None, bold, italic });
                let children = args[0].children_with_tokens().collect();
                self.collect(par, children, spec)?;
                par.pop_styles(depth);
                skip_space = false;
            }
            _ => {
                let c = crate::textmode::symbol(&name).and_then(|s| match s {
                    crate::textmode::TextSym::Chars(c) => c.chars().last(),
                    _ => None,
                });
                self.atom(par, elem.clone(), spec)?;
                par.sf = c.map_or(1000, |c| crate::textmode::space_factor(par.sf, crate::textmode::sfcode(c)));
                skip_space = word && args.is_empty();
            }
        }
        self.skip_next_space = skip_space;
        Ok(())
    }
}

/// The text style commands whose text a paragraph may break inside, and their Typst
/// style (`#emph` toggles the shape, as `\emph` does).
const TEXT_STYLES: &[(&str, &str)] = &[
    ("textbf", "weight: \"bold\""),
    ("textit", "style: \"italic\""),
    ("textsl", "style: \"italic\""),
    ("textup", "style: \"normal\""),
    ("textmd", "weight: \"regular\""),
    ("textnormal", "style: \"normal\", weight: \"regular\""),
    ("textrm", ""),
    ("emph", "#emph"),
];

/// The series and shape a style's arguments select (`None`: unchanged).
fn style_of(args: &str) -> (Option<bool>, Option<bool>) {
    let bold = if args.contains("\"bold\"") { Some(true) } else if args.contains("\"regular\"") { Some(false) } else { None };
    let italic = if args.contains("\"italic\"") { Some(true) } else if args.contains("\"normal\"") { Some(false) } else { None };
    (bold, italic)
}

/// LaTeX's size command `name` at the 10pt class (size10.clo): its font size and
/// `\baselineskip`, in pt.
fn size_of(name: &str) -> Option<(f64, f64)> {
    Some(match name {
        "tiny" => (5.0, 6.0),
        "scriptsize" => (7.0, 8.0),
        "footnotesize" => (8.0, 9.5),
        "small" => (9.0, 11.0),
        "normalsize" => (10.0, 12.0),
        "large" => (12.0, 14.0),
        "Large" => (14.4, 18.0),
        "LARGE" => (17.28, 22.0),
        "huge" => (20.74, 25.0),
        "Huge" => (24.88, 30.0),
        _ => return None,
    })
}

/// The Typst markup of TeX's group boundary in a run of text (`f{}i`): an empty box, which
/// ends Typst's shaping run, so no ligature or kern joins the letters on either side.
const GROUP_BOUNDARY: &str = "#box[];";

/// A brace group with nothing in it (`{}`), not a command's argument.
fn empty_group(elem: &LatexSyntaxElem) -> bool {
    use LatexSyntaxKind::*;
    elem.as_node().is_some_and(|n| {
        n.parent().is_none_or(|p| p.kind() != ClauseArgument)
            && n.children_with_tokens().all(|c| matches!(c.kind(), TokenLBrace | TokenRBrace))
    })
}

/// Sets a parameter the paragraph builder reads; those that act only where it never does
/// (hyphenation, page breaking, warnings, breaks inside mathematics) are read and have no
/// effect. `\looseness` other than 0 is refused.
fn set_parameter(p: &mut crate::paragraph::Params, name: &str, v: f64) -> Result<(), ConvertError> {
    match name {
        "exhyphenpenalty" => p.ex_hyphen_penalty = v as i32,
        "parskip" => p.parskip = v,
        "parindent" => p.parindent = v,
        "looseness" if v != 0.0 => return Err("\\looseness other than 0 is not supported in a paragraph box".into()),
        "tolerance" => p.tolerance = v as i32,
        "pretolerance" => p.pretolerance = v as i32,
        "linepenalty" => p.line_penalty = v as i32,
        "adjdemerits" => p.adj_demerits = v as i32,
        "emergencystretch" => p.emergency_stretch = v,
        "baselineskip" => p.baselineskip = v,
        "lineskip" => p.lineskip = v,
        "lineskiplimit" => p.lineskiplimit = v,
        _ => {}
    }
    Ok(())
}
