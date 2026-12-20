//! The syntax tree a math result carries: mitex's tree with source offsets, each
//! character of a text run as its own node (each is an atom in TeX), and scripts
//! re-attached to their last atom as TeX attaches them (`= c^2` parses with the base
//! `= c`; the tree gives `=` and then `c^2`, C1 FD13, S2 section 5).
use std::collections::HashMap;

use mitex_parser::syntax::{SyntaxElement as El, SyntaxKind as K, SyntaxNode};

use crate::emitter::OffsetMap;

pub(crate) const NONE: u32 = u32::MAX;

#[derive(Debug, Clone, PartialEq, serde::Serialize)]
pub struct SyntaxNodeOut {
    pub parent: u32,
    /// Byte range in the LaTeX source.
    pub start: u32,
    pub end: u32,
    pub kind: &'static str,
}

/// The node table and the lookup from a source-map record (CST range and kind) to it.
pub(crate) struct Tree {
    pub nodes: Vec<SyntaxNodeOut>,
    index: HashMap<(u32, u32, &'static str), u32>,
    /// `Char` nodes by the start and by the end of their CST range.
    char_starts: HashMap<u32, u32>,
    char_ends: HashMap<u32, u32>,
    /// `ItemCmd` nodes by command name (without the backslash).
    commands: HashMap<String, Vec<u32>>,
    /// Per CST range, the node `glyph` gives a glyph of exactly that range (`ranked`).
    by_range: HashMap<(u32, u32), (u8, u32)>,
}

/// Of nodes with one range: a token (the punctuation's own), then a command over its name,
/// then the outermost.
fn ranked(kind: &str, n: u32) -> (u8, u32) {
    (if kind.starts_with("Token") { 0 } else if kind == "ItemCmd" { 1 } else { 2 }, n)
}

impl Tree {
    pub(crate) fn lookup(&self, cst_start: u32, cst_end: u32, kind: &str) -> Option<u32> {
        self.index.get(&(cst_start, cst_end, kind_name_str(kind)?)).copied()
    }

    /// The node an item made by a command's definition belongs to, when the command is
    /// named and not the item's source (C1 FD13; Y6's Provenance): the command's node if
    /// one use of it occurs, else the innermost node holding every use. `None` when that
    /// is the root: the item stays unknown.
    pub(crate) fn command_owner(&self, name: &str) -> Option<u32> {
        let uses = self.commands.get(name)?;
        let mut at = uses[0];
        for &u in &uses[1..] {
            at = self.common_ancestor(at, u);
        }
        (self.nodes[at as usize].parent != NONE).then_some(at)
    }

    fn common_ancestor(&self, a: u32, b: u32) -> u32 {
        let chain = |mut n: u32| {
            let mut v = vec![];
            while n != NONE {
                v.push(n);
                n = self.nodes[n as usize].parent;
            }
            v
        };
        let (ca, cb) = (chain(a), chain(b));
        *ca.iter().find(|n| cb.contains(n)).expect("one root")
    }

    /// The node and source range of a cluster of characters at CST [start, end) (a
    /// ligature): the innermost node holding all their `Char` nodes, and the range from
    /// the first character's start to the last one's end. When a character has no range,
    /// or the characters are not in source order (a macro reordered them), no range holds
    /// exactly the cluster's characters: the range is the node's own, unknown for a
    /// macro's reordering as for any composite node (Y6's Provenance).
    pub(crate) fn cluster(&self, start: u32, end: u32) -> Option<(u32, (u32, u32))> {
        self.char_starts.get(&start)?;
        self.char_ends.get(&end)?;
        let chars: Vec<u32> = (start..end).filter_map(|p| self.char_starts.get(&p).copied()).collect();
        let (&first, &last) = (chars.first()?, chars.last()?);
        let node = chars.iter().fold(first, |at, &c| self.common_ancestor(at, c));
        let ordered = chars.iter().all(|&c| self.nodes[c as usize].start != NONE)
            && chars.windows(2).all(|w| self.nodes[w[0] as usize].end <= self.nodes[w[1] as usize].start);
        // an item on a node whose range is unknown has an unknown range, however its own
        // characters lie (trunk's rule for a macro's reordering)
        let n = &self.nodes[node as usize];
        Some((node, if ordered && n.start != NONE { (self.nodes[first as usize].start, self.nodes[last as usize].end) } else { (n.start, n.end) }))
    }
}

impl Tree {
    /// The node of a glyph set for the characters at CST range [start, end) (a text box's,
    /// `math::place_text_box`), and its source range: the character's node or the cluster
    /// a ligature makes (`cluster`), the token a punctuation character is, or else the
    /// innermost node holding the range.
    pub(crate) fn glyph(&self, start: u32, end: u32) -> Option<(u32, (u32, u32))> {
        if let Some(c) = self.cluster(start, end) {
            return Some(c);
        }
        let n = match self.by_range.get(&(start, end)) {
            Some(&(_, n)) => n,
            None => {
                // the narrowest node holding the range (`ranked` among equal ones)
                let mut best: Option<(u32, (u8, u32))> = None;
                for (&(s, e, kind), &n) in &self.index {
                    if s <= start && end <= e {
                        let key = (e - s, ranked(kind, n));
                        if best.is_none_or(|b| key < b) {
                            best = Some(key);
                        }
                    }
                }
                best?.1.1
            }
        };
        let node = &self.nodes[n as usize];
        Some((n, (node.start, node.end)))
    }
}

/// Kinds that carry no ink and no structure.
fn skipped(k: K) -> bool {
    matches!(
        k,
        K::TokenWhiteSpace | K::TokenLineBreak | K::TokenComment | K::ItemBlockComment
            | K::TokenLBrace | K::TokenRBrace | K::TokenDollar
    )
}

pub(crate) fn kind_name(k: K) -> &'static str {
    macro_rules! names {
        ($($v:ident),* $(,)?) => {
            match k { $(K::$v => stringify!($v),)* }
        };
    }
    names!(
        TokenError, TokenLineBreak, TokenWhiteSpace, TokenComment, TokenLBrace, TokenRBrace,
        TokenLBracket, TokenRBracket, TokenLParen, TokenRParen, TokenComma, TokenTilde,
        TokenSlash, TokenApostrophe, TokenAmpersand, TokenHash, TokenAsterisk, TokenAtSign,
        TokenUnderscore, TokenCaret, TokenDitto, TokenSemicolon, TokenDollar, TokenBeginMath,
        TokenEndMath, TokenWord, TokenCommandSym, ClauseCommandName, ClauseArgument, ClauseLR,
        ItemNewLine, ItemText, ItemCurly, ItemBracket, ItemParen, ItemCmd, ItemEnv, ItemLR,
        ItemBegin, ItemEnd, ItemBlockComment, ItemTypstCode, ItemAttachComponent, ItemFormula,
        ScopeRoot,
    )
}

/// The static name of a kind written as a string (the emitter records kinds by name).
fn kind_name_str(s: &str) -> Option<&'static str> {
    const CHAR: &str = "Char";
    if s == CHAR {
        return Some(CHAR);
    }
    KINDS.iter().find(|k| **k == s).copied()
}

const KINDS: &[&str] = &[
    "TokenError", "TokenLineBreak", "TokenWhiteSpace", "TokenComment", "TokenLBrace",
    "TokenRBrace", "TokenLBracket", "TokenRBracket", "TokenLParen", "TokenRParen", "TokenComma",
    "TokenTilde", "TokenSlash", "TokenApostrophe", "TokenAmpersand", "TokenHash",
    "TokenAsterisk", "TokenAtSign", "TokenUnderscore", "TokenCaret", "TokenDitto",
    "TokenSemicolon", "TokenDollar", "TokenBeginMath", "TokenEndMath", "TokenWord",
    "TokenCommandSym", "ClauseCommandName", "ClauseArgument", "ClauseLR", "ItemNewLine",
    "ItemText", "ItemCurly", "ItemBracket", "ItemParen", "ItemCmd", "ItemEnv", "ItemLR",
    "ItemBegin", "ItemEnd", "ItemBlockComment", "ItemTypstCode", "ItemAttachComponent",
    "ItemFormula", "ScopeRoot",
];

struct Builder<'a> {
    om: &'a OffsetMap,
    /// Text-mode `''` ligatures (CST ranges): each is one apostrophe node spanning both
    /// tokens, as the emitter wrote one character for them.
    ligatures: &'a [(u32, u32)],
    tree: Tree,
    /// Each node's CST range, by node id.
    csts: Vec<(u32, u32)>,
}

impl Builder<'_> {
    fn push(&mut self, parent: u32, cst: (u32, u32), src: (u32, u32), kind: &'static str) -> u32 {
        let id = self.tree.nodes.len() as u32;
        self.tree.nodes.push(SyntaxNodeOut { parent, start: src.0, end: src.1.max(src.0), kind });
        self.tree.index.insert((cst.0, cst.1, kind), id);
        if kind == "Char" {
            self.tree.char_starts.insert(cst.0, id);
            self.tree.char_ends.insert(cst.1, id);
        }
        self.csts.push(cst);
        id
    }

    /// A node's source range: from its first token's start to its last token's end,
    /// when its tokens appear in the source in that order; otherwise (a node built by a
    /// macro from reordered pieces) `(NONE, NONE)`, unknown, since no one range of the
    /// source holds exactly its pieces.
    fn src(&self, cst: (u32, u32)) -> (u32, u32) {
        if !self.om.in_order(cst.0, cst.1) {
            return (NONE, NONE);
        }
        let a = self.om.start(cst.0);
        (a, self.om.end(cst.1).max(a))
    }

    /// The atoms of a text run: one per character of each word, one per other token.
    fn atoms(text: &SyntaxNode) -> Vec<((u32, u32), &'static str)> {
        let mut out = Vec::new();
        for t in text.children_with_tokens() {
            if skipped(t.kind()) {
                continue;
            }
            let r = t.text_range();
            let s: u32 = r.start().into();
            match &t {
                El::Token(tok) if tok.kind() == K::TokenWord => {
                    for (o, ch) in tok.text().char_indices() {
                        out.push(((s + o as u32, s + (o + ch.len_utf8()) as u32), "Char"));
                    }
                }
                _ => out.push(((s, r.end().into()), kind_name(t.kind()))),
            }
        }
        out
    }

    fn element(&mut self, e: &El, parent: u32) {
        if skipped(e.kind()) {
            return;
        }
        let r = e.text_range();
        let cst: (u32, u32) = (r.start().into(), r.end().into());
        match e {
            El::Token(t) if t.kind() == K::TokenWord => {
                // a word's characters are atoms of the enclosing list
                let me = self.push(parent, cst, self.src(cst), "TokenWord");
                let s = cst.0;
                for (o, ch) in t.text().char_indices() {
                    let c = (s + o as u32, s + (o + ch.len_utf8()) as u32);
                    self.push(me, c, self.src(c), "Char");
                }
            }
            El::Token(t) if t.kind() == K::TokenApostrophe && self.ligatures.iter().any(|l| l.0 < cst.0 && l.1 == cst.1) => {
                // the second apostrophe of a ligature: the first one's node holds it
            }
            El::Token(t) => match self.ligatures.iter().find(|l| l.0 == cst.0).copied() {
                // The ligature's node spans both apostrophes, so it hangs from the nearest
                // node that holds both: mitex nests the second one as a prime of an
                // attachment that the first one's parent does not reach.
                Some(lig) => {
                    let mut at = parent;
                    while at != NONE && !(self.csts[at as usize].0 <= lig.0 && lig.1 <= self.csts[at as usize].1) {
                        at = self.tree.nodes[at as usize].parent;
                    }
                    self.push(at, lig, self.src(lig), kind_name(t.kind()));
                }
                None => {
                    self.push(parent, cst, self.src(cst), kind_name(t.kind()));
                }
            },
            El::Node(n) if n.kind() == K::ItemAttachComponent => self.attach(n, parent, cst),
            El::Node(n) => {
                let me = self.push(parent, cst, self.src(cst), kind_name(n.kind()));
                if n.kind() == K::ItemCmd {
                    let name = n.children_with_tokens().find(|c| c.kind() == K::ClauseCommandName).map(|c| match c {
                        El::Token(t) => t.text().to_string(),
                        El::Node(n) => n.text().to_string(),
                    });
                    if let Some(name) = name.as_deref().and_then(|t| t.trim().strip_prefix('\\')) {
                        self.tree.commands.entry(name.to_string()).or_default().push(me);
                    }
                }
                for c in n.children_with_tokens() {
                    self.element(&c, me);
                }
            }
        }
    }

    /// `= c^2`: mitex's base is the whole text run `= c`; TeX attaches the script to `c`
    /// alone. The run's leading atoms become siblings before the attachment, which then
    /// starts at its last atom. A second script (or a prime) wraps the first attachment,
    /// so the run is found under the chain of attachments on one nucleus (`a+x_i^2`,
    /// `a+f''_0`): its leading atoms go before the outermost one, and every attachment of
    /// the chain starts at the nucleus.
    fn attach(&mut self, n: &SyntaxNode, parent: u32, cst: (u32, u32)) {
        // the attachments on one nucleus, outermost first
        let mut chain = vec![n.clone()];
        while let Some(inner) = base_arg(chain.last().unwrap()).and_then(|a| only_child(&a, K::ItemAttachComponent)) {
            chain.push(inner);
        }
        let base_text = base_arg(chain.last().unwrap()).and_then(|a| only_child(&a, K::ItemText));
        let atoms = base_text.as_ref().map(Self::atoms).unwrap_or_default();
        if atoms.len() < 2 {
            let me = self.push(parent, cst, self.src(cst), "ItemAttachComponent");
            for c in n.children_with_tokens() {
                self.element(&c, me);
            }
            return;
        }
        let (last, last_kind) = atoms[atoms.len() - 1];
        for &(c, kind) in &atoms[..atoms.len() - 1] {
            self.push(parent, c, self.src(c), kind);
        }
        let text = base_text.unwrap();
        self.attach_chain(&chain, parent, &text, last, last_kind);
    }

    /// One attachment of a chain whose nucleus is the atom `last` of the run `text`: the
    /// node and its base clause, which holds the next attachment or the nucleus, then its
    /// script.
    fn attach_chain(&mut self, chain: &[SyntaxNode], parent: u32, text: &SyntaxNode, last: (u32, u32), last_kind: &'static str) {
        let n = &chain[0];
        let cst = cst_of(n);
        let whole = self.src(cst);
        let attach_src = if whole.0 == NONE { whole } else { (self.om.start(last.0), whole.1) };
        let me = self.push(parent, cst, attach_src, "ItemAttachComponent");
        let arg = base_arg(n).expect("an attachment in a chain has a base clause");
        let arg_cst = cst_of(&arg);
        let arg_id = self.push(me, arg_cst, (attach_src.0, self.src(arg_cst).1), "ClauseArgument");
        if chain.len() > 1 {
            self.attach_chain(&chain[1..], arg_id, text, last, last_kind);
        } else {
            let text_cst = cst_of(text);
            let text_id = self.push(arg_id, text_cst, (attach_src.0, self.src(text_cst).1), "ItemText");
            self.push(text_id, last, self.src(last), last_kind);
        }
        for c in n.children_with_tokens().skip_while(|c| !matches!(c.kind(), K::TokenCaret | K::TokenUnderscore | K::TokenApostrophe)) {
            self.element(&c, me);
        }
    }
}

fn cst_of(n: &SyntaxNode) -> (u32, u32) {
    let r = n.text_range();
    (r.start().into(), r.end().into())
}

/// An attachment's base clause.
fn base_arg(n: &SyntaxNode) -> Option<SyntaxNode> {
    n.first_child().filter(|a| a.kind() == K::ClauseArgument)
}

/// The node's one child that carries structure, when it is of kind `k`.
fn only_child(n: &SyntaxNode, k: K) -> Option<SyntaxNode> {
    let mut kids = n.children_with_tokens().filter(|c| !skipped(c.kind()));
    match (kids.next(), kids.next()) {
        (Some(El::Node(t)), None) if t.kind() == k => Some(t),
        _ => None,
    }
}

/// Build the node table of a parsed equation (pre-order: parents precede children).
pub(crate) fn build(root: &SyntaxNode, om: &OffsetMap, ligatures: &[(u32, u32)], source_len: u32) -> Tree {
    let mut b = Builder { om, ligatures, tree: Tree { nodes: Vec::new(), index: HashMap::new(), char_starts: HashMap::new(), char_ends: HashMap::new(), commands: HashMap::new(), by_range: HashMap::new() }, csts: Vec::new() };
    b.element(&El::Node(root.clone()), NONE);
    // the root holds the whole source, whatever order macros put its pieces in
    if let Some(r) = b.tree.nodes.first_mut() {
        (r.start, r.end) = (0, source_len);
    }
    let mut by_range: HashMap<(u32, u32), (u8, u32)> = HashMap::new();
    for (&(s, e, kind), &n) in &b.tree.index {
        let r = ranked(kind, n);
        by_range.entry((s, e)).and_modify(|v| *v = (*v).min(r)).or_insert(r);
    }
    b.tree.by_range = by_range;
    b.tree
}
