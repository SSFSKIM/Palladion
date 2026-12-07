//! The C interface (contract Y6), documented in `include/palladion_typeset.h`: a batch
//! of requests in, one result arena out. Every pointer in the arena points into memory
//! the arena owns; `pld_typeset_free` releases all of it. No call unwinds into C.
use std::ffi::c_char;
use std::panic::{AssertUnwindSafe, catch_unwind};

use crate::{Batch, Content, ErrorKind, LayoutBox, LayoutNode, Leaf, Output, Request, TextRequest};

pub const ABI_VERSION: u32 = 2;

pub const PLD_TS_MATH: u32 = 1;
pub const PLD_TS_TEXT: u32 = 2;
pub const PLD_TS_LAYOUT: u32 = 3;
pub const PLD_TS_TEXT_ITALIC: u32 = 1;
pub const PLD_TS_ITEM_RULE: u32 = 1;

pub const PLD_TS_OK: i32 = 0;
pub const PLD_TS_ERR_INVALID: i32 = 1;
pub const PLD_TS_ERR_CONVERT: i32 = 2;
pub const PLD_TS_ERR_COMPILE: i32 = 3;
pub const PLD_TS_ERR_LIMIT: i32 = 4;
pub const PLD_TS_ERR_INTERNAL: i32 = 5;

#[repr(C)]
#[derive(Clone, Copy)]
pub struct PldTsStr {
    pub ptr: *const c_char,
    pub len: usize,
}

#[repr(C)]
pub struct PldTsRequest {
    pub kind: u32,
    pub flags: u32,
    pub source: PldTsStr,
    pub font: PldTsStr,
    pub weight: u32,
    pub wrap_width: f32,
    pub nodes: *const PldTsLayoutNode,
    pub node_count: usize,
}

#[repr(C)]
pub struct PldTsLayoutNode {
    pub parent: u32,
    pub style: PldTsStr,
    pub leaf: *const PldTsRequest,
}

#[repr(C)]
pub struct PldTsItem {
    pub outline: u32,
    pub flags: u32,
    pub transform: [f32; 6],
    pub rgba: u32,
    pub node: u32,
    pub source_start: u32,
    pub source_end: u32,
}

#[repr(C)]
pub struct PldTsSyntaxNode {
    pub parent: u32,
    pub source_start: u32,
    pub source_end: u32,
    pub kind: PldTsStr,
}

#[repr(C)]
pub struct PldTsContent {
    pub width: f32,
    pub height: f32,
    pub depth: f32,
    pub ink: [f32; 4],
    pub items: *const PldTsItem,
    pub item_count: usize,
    pub syntax: *const PldTsSyntaxNode,
    pub syntax_count: usize,
}

#[repr(C)]
pub struct PldTsLayoutBox {
    pub left: f32,
    pub top: f32,
    pub width: f32,
    pub height: f32,
    pub content_left: f32,
    pub baseline: f32,
    pub content: *const PldTsContent,
}

#[repr(C)]
pub struct PldTsResult {
    pub status: i32,
    pub kind: u32,
    pub message: PldTsStr,
    pub content: PldTsContent,
    pub boxes: *const PldTsLayoutBox,
    pub box_count: usize,
}

#[repr(C)]
pub struct PldTsOutline {
    pub first_verb: u32,
    pub verb_count: u32,
    pub first_point: u32,
    pub point_count: u32,
    pub bounds: [f32; 4],
    pub glyph: u32,
    pub font: PldTsStr,
}

#[repr(C)]
pub struct PldTsResults {
    pub abi_version: u32,
    pub results: *const PldTsResult,
    pub result_count: usize,
    pub outlines: *const PldTsOutline,
    pub outline_count: usize,
    pub verbs: *const u8,
    pub verb_count: usize,
    pub points: *const f32,
    pub point_count: usize,
}

/// The arena: the header C sees first, then every buffer it points into. Buffers are
/// filled completely before any pointer into them is taken, and never move afterwards.
#[repr(C)]
struct Arena {
    header: PldTsResults,
    results: Vec<PldTsResult>,
    contents: Vec<PldTsContent>,
    boxes: Vec<PldTsLayoutBox>,
    items: Vec<PldTsItem>,
    syntax: Vec<PldTsSyntaxNode>,
    outlines: Vec<PldTsOutline>,
    verbs: Vec<u8>,
    points: Vec<f32>,
    strings: Vec<u8>,
}

const EMPTY: PldTsStr = PldTsStr { ptr: std::ptr::null(), len: 0 };

fn null_content() -> PldTsContent {
    PldTsContent {
        width: 0.0,
        height: 0.0,
        depth: 0.0,
        ink: [0.0; 4],
        items: std::ptr::null(),
        item_count: 0,
        syntax: std::ptr::null(),
        syntax_count: 0,
    }
}

/// Offsets into the arena's buffers, resolved to pointers once every buffer is full.
#[derive(Clone, Copy, Default)]
struct Span {
    start: usize,
    len: usize,
}

struct ContentSpans {
    items: Span,
    syntax: Span,
}

fn status(kind: ErrorKind) -> i32 {
    match kind {
        ErrorKind::Invalid => PLD_TS_ERR_INVALID,
        ErrorKind::Convert => PLD_TS_ERR_CONVERT,
        ErrorKind::Compile => PLD_TS_ERR_COMPILE,
        ErrorKind::Limit => PLD_TS_ERR_LIMIT,
        ErrorKind::Internal => PLD_TS_ERR_INTERNAL,
    }
}

impl Arena {
    fn string(&mut self, s: &str) -> Span {
        let start = self.strings.len();
        self.strings.extend_from_slice(s.as_bytes());
        Span { start, len: s.len() }
    }

    fn content(&mut self, c: &Content, kinds: &mut Vec<Span>) -> ContentSpans {
        let items = Span { start: self.items.len(), len: c.items.len() };
        for it in &c.items {
            self.items.push(PldTsItem {
                outline: it.outline,
                flags: if it.rule { PLD_TS_ITEM_RULE } else { 0 },
                transform: it.transform,
                rgba: it.rgba,
                node: it.node,
                source_start: it.source.0,
                source_end: it.source.1,
            });
        }
        let syntax = Span { start: self.syntax.len(), len: c.syntax.len() };
        for n in &c.syntax {
            let k = self.string(n.kind);
            kinds.push(k);
            self.syntax.push(PldTsSyntaxNode { parent: n.parent, source_start: n.start, source_end: n.end, kind: EMPTY });
        }
        ContentSpans { items, syntax }
    }

    fn content_header(&self, c: &Content, s: &ContentSpans) -> PldTsContent {
        PldTsContent {
            width: c.width,
            height: c.height,
            depth: c.depth,
            ink: c.ink,
            items: ptr(&self.items, s.items),
            item_count: s.items.len,
            syntax: ptr(&self.syntax, s.syntax),
            syntax_count: s.syntax.len,
        }
    }
}

fn ptr<T>(v: &[T], s: Span) -> *const T {
    if s.len == 0 { std::ptr::null() } else { v[s.start..].as_ptr() }
}

fn str_at(strings: &[u8], s: Span) -> PldTsStr {
    if s.len == 0 { EMPTY } else { PldTsStr { ptr: strings[s.start..].as_ptr().cast(), len: s.len } }
}

/// Pack a batch into one arena.
fn pack(batch: &Batch) -> Box<Arena> {
    let mut a = Box::new(Arena {
        header: PldTsResults {
            abi_version: ABI_VERSION,
            results: std::ptr::null(),
            result_count: 0,
            outlines: std::ptr::null(),
            outline_count: 0,
            verbs: std::ptr::null(),
            verb_count: 0,
            points: std::ptr::null(),
            point_count: 0,
        },
        results: Vec::new(),
        contents: Vec::new(),
        boxes: Vec::new(),
        items: Vec::new(),
        syntax: Vec::new(),
        outlines: Vec::new(),
        verbs: Vec::new(),
        points: Vec::new(),
        strings: Vec::new(),
    });
    // Pass 1: fill every buffer, remembering offsets.
    let mut kinds: Vec<Span> = Vec::new();
    enum R {
        Err(i32, Span),
        Content(ContentSpans),
        Layout(Span, Vec<Option<(ContentSpans, usize)>>),
    }
    let mut rs: Vec<R> = Vec::with_capacity(batch.results.len());
    for r in &batch.results {
        rs.push(match r {
            Err(e) => {
                let m = a.string(&e.message);
                R::Err(status(e.kind), m)
            }
            Ok(Output::Content(c)) => R::Content(a.content(c, &mut kinds)),
            Ok(Output::Layout(bs)) => {
                let leaves = bs.iter().map(|b: &LayoutBox| b.content.as_ref().map(|c| a.content(c, &mut kinds))).collect::<Vec<_>>();
                let start = a.boxes.len();
                for b in bs {
                    a.boxes.push(PldTsLayoutBox {
                        left: b.left,
                        top: b.top,
                        width: b.width,
                        height: b.height,
                        content_left: b.content_left,
                        baseline: b.baseline,
                        content: std::ptr::null(),
                    });
                }
                let mut with_index = Vec::with_capacity(leaves.len());
                for l in leaves {
                    with_index.push(l.map(|s| {
                        a.contents.push(null_content());
                        (s, a.contents.len() - 1)
                    }));
                }
                R::Layout(Span { start, len: bs.len() }, with_index)
            }
        });
    }
    let mut fonts: Vec<Span> = Vec::new();
    for o in &batch.outlines {
        fonts.push(match &o.font {
            Some(f) => a.string(f),
            None => Span::default(),
        });
        a.outlines.push(PldTsOutline {
            first_verb: a.verbs.len() as u32,
            verb_count: o.path.verbs.len() as u32,
            first_point: (a.points.len() / 2) as u32,
            point_count: (o.path.points.len() / 2) as u32,
            bounds: o.path.bounds,
            glyph: o.glyph.map_or(crate::NONE, u32::from),
            font: EMPTY,
        });
        a.verbs.extend_from_slice(&o.path.verbs);
        a.points.extend_from_slice(&o.path.points);
    }
    // Pass 2: every buffer is full; take pointers.
    for (i, k) in kinds.iter().enumerate() {
        let s = str_at(&a.strings, *k);
        a.syntax[i].kind = s;
    }
    for (o, f) in a.outlines.iter_mut().zip(&fonts) {
        o.font = if f.len == 0 { EMPTY } else { PldTsStr { ptr: a.strings[f.start..].as_ptr().cast(), len: f.len } };
    }
    let mut results = Vec::with_capacity(rs.len());
    for (r, b) in rs.iter().zip(&batch.results) {
        results.push(match (r, b) {
            (R::Err(code, m), _) => PldTsResult {
                status: *code,
                kind: 0,
                message: str_at(&a.strings, *m),
                content: null_content(),
                boxes: std::ptr::null(),
                box_count: 0,
            },
            (R::Content(s), Ok(Output::Content(c))) => PldTsResult {
                status: PLD_TS_OK,
                kind: 0,
                message: EMPTY,
                content: a.content_header(c, s),
                boxes: std::ptr::null(),
                box_count: 0,
            },
            (R::Layout(span, leaves), Ok(Output::Layout(bs))) => {
                for (j, (l, b)) in leaves.iter().zip(bs).enumerate() {
                    if let (Some((s, ci)), Some(c)) = (l, &b.content) {
                        let header = a.content_header(c, s);
                        a.contents[*ci] = header;
                        let p: *const PldTsContent = &a.contents[*ci];
                        a.boxes[span.start + j].content = p;
                    }
                }
                PldTsResult {
                    status: PLD_TS_OK,
                    kind: PLD_TS_LAYOUT,
                    message: EMPTY,
                    content: null_content(),
                    boxes: ptr(&a.boxes, *span),
                    box_count: span.len,
                }
            }
            _ => unreachable!("pass 1 and pass 2 walk the same results"),
        });
    }
    a.results = results;
    a.header.results = if a.results.is_empty() { std::ptr::null() } else { a.results.as_ptr() };
    a.header.result_count = a.results.len();
    a.header.outlines = if a.outlines.is_empty() { std::ptr::null() } else { a.outlines.as_ptr() };
    a.header.outline_count = a.outlines.len();
    a.header.verbs = if a.verbs.is_empty() { std::ptr::null() } else { a.verbs.as_ptr() };
    a.header.verb_count = a.verbs.len();
    a.header.points = if a.points.is_empty() { std::ptr::null() } else { a.points.as_ptr() };
    a.header.point_count = a.points.len() / 2;
    a
}

/// A borrowed UTF-8 string from C; `None` when the bytes are not UTF-8.
unsafe fn borrow<'a>(s: PldTsStr) -> Option<&'a str> {
    if s.len == 0 {
        return Some("");
    }
    if s.ptr.is_null() {
        return None;
    }
    // SAFETY: the caller promises `ptr` points to `len` readable bytes for the call.
    let bytes = unsafe { std::slice::from_raw_parts(s.ptr.cast::<u8>(), s.len) };
    std::str::from_utf8(bytes).ok()
}

unsafe fn text_request<'a>(r: &PldTsRequest) -> Result<TextRequest<'a>, String> {
    let text = unsafe { borrow(r.source) }.ok_or("source is not UTF-8")?;
    let font = unsafe { borrow(r.font) }.ok_or("font is not UTF-8")?;
    let weight = u16::try_from(r.weight).map_err(|_| format!("weight {}", r.weight))?;
    Ok(TextRequest {
        text,
        family: (!font.is_empty()).then_some(font),
        weight,
        italic: r.flags & PLD_TS_TEXT_ITALIC != 0,
        wrap: (r.wrap_width > 0.0 || r.wrap_width.is_nan()).then_some(r.wrap_width),
    })
}

/// Read one request; an `Err` becomes that request's PLD_TS_ERR_INVALID result.
unsafe fn request<'a>(r: &PldTsRequest) -> Result<Request<'a>, String> {
    match r.kind {
        PLD_TS_MATH => Ok(Request::Math(unsafe { borrow(r.source) }.ok_or("source is not UTF-8")?)),
        PLD_TS_TEXT => Ok(Request::Text(unsafe { text_request(r) }?)),
        PLD_TS_LAYOUT => {
            if r.nodes.is_null() || r.node_count == 0 {
                return Err("a layout needs at least its root node".into());
            }
            // SAFETY: the caller promises `nodes` points to `node_count` nodes.
            let nodes = unsafe { std::slice::from_raw_parts(r.nodes, r.node_count) };
            let mut out = Vec::with_capacity(nodes.len());
            for (i, n) in nodes.iter().enumerate() {
                let style = unsafe { borrow(n.style) }.ok_or_else(|| format!("node {i}: style is not UTF-8"))?;
                let leaf = if n.leaf.is_null() {
                    None
                } else {
                    // SAFETY: as for `nodes`.
                    let l = unsafe { &*n.leaf };
                    Some(match l.kind {
                        PLD_TS_MATH => Leaf::Math(unsafe { borrow(l.source) }.ok_or_else(|| format!("node {i}: source is not UTF-8"))?),
                        PLD_TS_TEXT => Leaf::Text(unsafe { text_request(l) }.map_err(|e| format!("node {i}: {e}"))?),
                        k => return Err(format!("node {i}: a leaf is MATH or TEXT, not kind {k}")),
                    })
                };
                let parent = if n.parent == crate::NONE { None } else { Some(n.parent as usize) };
                out.push(LayoutNode { parent, style, leaf });
            }
            Ok(Request::Layout(out))
        }
        k => Err(format!("unknown request kind {k}")),
    }
}

/// See `include/palladion_typeset.h`.
///
/// # Safety
/// `requests` points to `count` requests whose strings and node arrays stay valid for
/// the call; `out` is writable.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn pld_typeset(requests: *const PldTsRequest, count: usize, out: *mut *mut PldTsResults) -> i32 {
    if out.is_null() || (requests.is_null() && count != 0) {
        return PLD_TS_ERR_INVALID;
    }
    let run = AssertUnwindSafe(|| {
        let reqs: &[PldTsRequest] = if count == 0 {
            &[]
        } else {
            // SAFETY: checked non-null above; the caller promises `count` requests.
            unsafe { std::slice::from_raw_parts(requests, count) }
        };
        let parsed: Vec<Result<Request, String>> = reqs.iter().map(|r| unsafe { request(r) }).collect();
        let valid: Vec<Request> = parsed.iter().filter_map(|r| r.as_ref().ok().cloned()).collect();
        let mut batch = crate::typeset_batch(&valid);
        // Put the invalid requests' errors back in their places.
        let mut done = batch.results.into_iter();
        batch.results = parsed
            .iter()
            .map(|p| match p {
                Ok(_) => done.next().expect("one result per valid request"),
                Err(e) => Err(crate::TsError::new(ErrorKind::Invalid, e.clone())),
            })
            .collect();
        // Tag each result with its request kind.
        let mut arena = pack(&batch);
        for (r, req) in arena.results.iter_mut().zip(reqs) {
            r.kind = req.kind;
        }
        Box::into_raw(arena)
    });
    match catch_unwind(run) {
        Ok(arena) => {
            // SAFETY: `out` is non-null and writable (checked above).
            unsafe { *out = arena.cast::<PldTsResults>() };
            PLD_TS_OK
        }
        Err(_) => {
            unsafe { *out = std::ptr::null_mut() };
            PLD_TS_ERR_INTERNAL
        }
    }
}

/// Release a result arena. Null is ignored.
///
/// # Safety
/// `results` came from `pld_typeset` and is not used afterwards.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn pld_typeset_free(results: *mut PldTsResults) {
    if results.is_null() {
        return;
    }
    // SAFETY: the header is the arena's first field (repr(C)), so this is the Box.
    drop(unsafe { Box::from_raw(results.cast::<Arena>()) });
}

#[unsafe(no_mangle)]
pub extern "C" fn pld_typeset_abi_version() -> u32 {
    ABI_VERSION
}
