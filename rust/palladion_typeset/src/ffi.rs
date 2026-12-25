//! The C interface (contract Y6), documented in `include/palladion_typeset.h`: a batch
//! of requests in, one result arena out. Every pointer in the arena points into memory
//! the arena owns; `pld_typeset_free` releases all of it. No call unwinds into C.
use std::ffi::c_char;
use std::mem::MaybeUninit;
use std::panic::{AssertUnwindSafe, catch_unwind};

use crate::{Batch, Content, ErrorKind, LayoutNode, Leaf, Output, Request, TexRequest, TextRequest};

/// `PLD_TS_ABI_VERSION` of the header (a test holds the two equal).
pub const ABI_VERSION: u32 = 8;

pub const PLD_TS_MATH: u32 = 1;
pub const PLD_TS_TEXT: u32 = 2;
pub const PLD_TS_LAYOUT: u32 = 3;
pub const PLD_TS_TEX: u32 = 4;
pub const PLD_TS_TEXT_ITALIC: u32 = 1;
pub const PLD_TS_NODE_SCALE: u32 = 1;
pub const PLD_TS_NODE_BASELINE: u32 = 2;
pub const PLD_TS_ITEM_RULE: u32 = 1;

pub const PLD_TS_OK: i32 = 0;
pub const PLD_TS_ERR_INVALID: i32 = 1;
pub const PLD_TS_ERR_CONVERT: i32 = 2;
pub const PLD_TS_ERR_COMPILE: i32 = 3;
pub const PLD_TS_ERR_LIMIT: i32 = 4;
pub const PLD_TS_ERR_INTERNAL: i32 = 5;
pub const PLD_TS_ERR_GLYPH: i32 = 6;
pub const PLD_TS_ERR_VERSION: i32 = 7;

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
    pub environment: PldTsStr,
    pub markers: *const u32,
    pub marker_count: usize,
}

#[repr(C)]
pub struct PldTsLayoutNode {
    pub parent: u32,
    pub style: PldTsStr,
    pub leaf: *const PldTsRequest,
    pub flags: u32,
    /// Read only under `PLD_TS_NODE_SCALE`: a caller may leave it uninitialised.
    pub scale: MaybeUninit<f32>,
    /// Read only under `PLD_TS_NODE_BASELINE`: a caller may leave it uninitialised.
    pub baseline: MaybeUninit<f32>,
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
    pub ink: [f32; 4],
    pub line: u32,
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

/// The arena: the header C sees first, then every buffer it points into. Each buffer
/// is complete before the first pointer into it is taken, and is never touched again
/// (not even read through a reference) once a pointer into it exists: `pack` builds the
/// buffers in dependency order (strings, items, syntax, outlines, contents, boxes,
/// results) and derives every pointer from the finished buffer's base pointer.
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

/// A range of a buffer, resolved to a pointer once the buffer is final.
#[derive(Clone, Copy, Default)]
struct Span {
    start: usize,
    len: usize,
}

impl Span {
    /// A pointer into a finished buffer, from its base pointer; null for an empty range.
    fn at<T>(self, base: *const T) -> *const T {
        // SAFETY: `start + len` never exceeds the buffer the base pointer came from.
        if self.len == 0 { std::ptr::null() } else { unsafe { base.add(self.start) } }
    }

    fn str(self, base: *const u8) -> PldTsStr {
        if self.len == 0 { EMPTY } else { PldTsStr { ptr: self.at(base).cast(), len: self.len } }
    }
}

fn status(kind: ErrorKind) -> i32 {
    match kind {
        ErrorKind::Invalid => PLD_TS_ERR_INVALID,
        ErrorKind::Convert => PLD_TS_ERR_CONVERT,
        ErrorKind::Compile => PLD_TS_ERR_COMPILE,
        ErrorKind::Limit => PLD_TS_ERR_LIMIT,
        ErrorKind::Internal => PLD_TS_ERR_INTERNAL,
        ErrorKind::Glyph => PLD_TS_ERR_GLYPH,
    }
}

/// A content before pointers: its box and the ranges of its items and syntax nodes.
struct ContentRec<'a> {
    c: &'a Content,
    items: Span,
    syntax: Span,
}

/// A result before pointers.
struct ResultRec {
    status: i32,
    kind: u32,
    message: Span,
    /// Index into the contents, for math and text.
    content: Option<usize>,
    /// Range of the boxes, for layouts.
    boxes: Span,
}

/// Pass 1's index-only form of the arena.
#[derive(Default)]
struct Plan<'a> {
    strings: Vec<u8>,
    items: Vec<PldTsItem>,
    /// Syntax nodes with their kind as a range of `strings`.
    syntax: Vec<(PldTsSyntaxNode, Span)>,
    contents: Vec<ContentRec<'a>>,
    /// Boxes with their leaf's index into `contents`.
    boxes: Vec<(PldTsLayoutBox, Option<usize>)>,
    results: Vec<ResultRec>,
}

impl<'a> Plan<'a> {
    fn string(&mut self, s: &str) -> Span {
        let start = self.strings.len();
        self.strings.extend_from_slice(s.as_bytes());
        Span { start, len: s.len() }
    }

    fn content(&mut self, c: &'a Content) -> usize {
        let items = Span { start: self.items.len(), len: c.items.len() };
        self.items.extend(c.items.iter().map(|it| PldTsItem {
            outline: it.outline,
            flags: if it.rule { PLD_TS_ITEM_RULE } else { 0 },
            transform: it.transform,
            rgba: it.rgba,
            node: it.node,
            source_start: it.source.0,
            source_end: it.source.1,
            ink: it.ink,
            line: it.line,
        }));
        let syntax = Span { start: self.syntax.len(), len: c.syntax.len() };
        for n in &c.syntax {
            let kind = self.string(n.kind);
            self.syntax.push((PldTsSyntaxNode { parent: n.parent, source_start: n.start, source_end: n.end, kind: EMPTY }, kind));
        }
        self.contents.push(ContentRec { c, items, syntax });
        self.contents.len() - 1
    }
}

/// Pack a batch into one arena; `kinds` are the requests' kinds, in order.
fn pack(batch: &Batch, kinds: &[u32]) -> Box<Arena> {
    // Pass 1: every record, with ranges instead of pointers.
    let mut plan = Plan::default();
    for (r, &kind) in batch.results.iter().zip(kinds) {
        let rec = match r {
            Err(e) => {
                let message = plan.string(&e.message);
                ResultRec { status: status(e.kind), kind, message, content: None, boxes: Span::default() }
            }
            Ok(Output::Content(c)) => {
                let ci = plan.content(c);
                ResultRec { status: PLD_TS_OK, kind, message: Span::default(), content: Some(ci), boxes: Span::default() }
            }
            Ok(Output::Layout(bs)) => {
                let start = plan.boxes.len();
                for b in bs {
                    let ci = b.content.as_ref().map(|c| plan.content(c));
                    let fields = PldTsLayoutBox {
                        left: b.left,
                        top: b.top,
                        width: b.width,
                        height: b.height,
                        content_left: b.content_left,
                        baseline: b.baseline,
                        content: std::ptr::null(),
                    };
                    plan.boxes.push((fields, ci));
                }
                let boxes = Span { start, len: bs.len() };
                ResultRec { status: PLD_TS_OK, kind, message: Span::default(), content: None, boxes }
            }
        };
        plan.results.push(rec);
    }
    let mut verbs: Vec<u8> = Vec::new();
    let mut points: Vec<f32> = Vec::new();
    let mut outline_recs: Vec<(PldTsOutline, Span)> = Vec::with_capacity(batch.outlines.len());
    for o in &batch.outlines {
        let font = o.font.as_deref().map(|f| plan.string(f)).unwrap_or_default();
        outline_recs.push((
            PldTsOutline {
                first_verb: verbs.len() as u32,
                verb_count: o.path.verbs.len() as u32,
                first_point: (points.len() / 2) as u32,
                point_count: (o.path.points.len() / 2) as u32,
                bounds: o.path.bounds,
                glyph: o.glyph.map_or(crate::NONE, u32::from),
                font: EMPTY,
            },
            font,
        ));
        verbs.extend_from_slice(&o.path.verbs);
        points.extend_from_slice(&o.path.points);
    }

    // Pass 2: finish each buffer, then take pointers into it, in dependency order.
    let strings = plan.strings;
    let sp = strings.as_ptr();
    let items = plan.items;
    let ip = items.as_ptr();
    let syntax: Vec<PldTsSyntaxNode> =
        plan.syntax.into_iter().map(|(n, k)| PldTsSyntaxNode { kind: k.str(sp), ..n }).collect();
    let yp = syntax.as_ptr();
    let outlines: Vec<PldTsOutline> =
        outline_recs.into_iter().map(|(o, f)| PldTsOutline { font: f.str(sp), ..o }).collect();
    let header_of = |r: &ContentRec| PldTsContent {
        width: r.c.width,
        height: r.c.height,
        depth: r.c.depth,
        ink: r.c.ink,
        items: r.items.at(ip),
        item_count: r.items.len,
        syntax: r.syntax.at(yp),
        syntax_count: r.syntax.len,
    };
    let contents: Vec<PldTsContent> = plan.contents.iter().map(header_of).collect();
    let cp = contents.as_ptr();
    let boxes: Vec<PldTsLayoutBox> = plan
        .boxes
        .into_iter()
        // SAFETY (add): `ci` indexes `contents`.
        .map(|(b, ci)| PldTsLayoutBox { content: ci.map_or(std::ptr::null(), |ci| unsafe { cp.add(ci) }), ..b })
        .collect();
    let bp = boxes.as_ptr();
    let results: Vec<PldTsResult> = plan
        .results
        .iter()
        .map(|r| PldTsResult {
            status: r.status,
            kind: r.kind,
            message: r.message.str(sp),
            content: r.content.map_or_else(null_content, |ci| header_of(&plan.contents[ci])),
            boxes: r.boxes.at(bp),
            box_count: r.boxes.len,
        })
        .collect();
    let base = |n: usize| Span { start: 0, len: n };
    let header = PldTsResults {
        abi_version: ABI_VERSION,
        results: base(results.len()).at(results.as_ptr()),
        result_count: results.len(),
        outlines: base(outlines.len()).at(outlines.as_ptr()),
        outline_count: outlines.len(),
        verbs: base(verbs.len()).at(verbs.as_ptr()),
        verb_count: verbs.len(),
        points: base(points.len()).at(points.as_ptr()),
        point_count: points.len() / 2,
    };
    // Moving a Vec moves its handle, not its heap buffer: every pointer stays valid.
    Box::new(Arena { header, results, contents, boxes, items, syntax, outlines, verbs, points, strings })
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

/// A text request; `standalone` is false for a layout leaf, whose wrap width is its
/// solved width and whose own `wrap_width` is not read (or validated).
unsafe fn text_request<'a>(r: &PldTsRequest, standalone: bool) -> Result<TextRequest<'a>, String> {
    let text = unsafe { borrow(r.source) }.ok_or("source is not UTF-8")?;
    let font = unsafe { borrow(r.font) }.ok_or("font is not UTF-8")?;
    let weight = u16::try_from(r.weight).map_err(|_| format!("weight {}", r.weight))?;
    Ok(TextRequest {
        text,
        family: (!font.is_empty()).then_some(font),
        weight,
        italic: r.flags & PLD_TS_TEXT_ITALIC != 0,
        wrap: if standalone { wrap_width(r.wrap_width)? } else { None },
    })
}

/// 0 is "no wrap"; a negative or non-finite width is an invalid request.
fn wrap_width(w: f32) -> Result<Option<f32>, String> {
    if !w.is_finite() || w < 0.0 {
        return Err(format!("wrap width {w} em"));
    }
    Ok((w > 0.0).then_some(w))
}

/// Read one request; an `Err` becomes that request's PLD_TS_ERR_INVALID result.
unsafe fn request<'a>(r: &PldTsRequest) -> Result<Request<'a>, String> {
    match r.kind {
        PLD_TS_MATH => Ok(Request::Math(unsafe { borrow(r.source) }.ok_or("source is not UTF-8")?)),
        PLD_TS_TEXT => Ok(Request::Text(unsafe { text_request(r, true) }?)),
        PLD_TS_TEX => {
            let source = unsafe { borrow(r.source) }.ok_or("source is not UTF-8")?;
            let environment = unsafe { borrow(r.environment) }.ok_or("environment is not UTF-8")?;
            let markers: &[u32] = if r.marker_count == 0 {
                &[]
            } else if r.markers.is_null() {
                return Err("markers is NULL with a non-zero count".into());
            } else {
                // SAFETY: the caller promises `markers` points to `marker_count` offsets.
                unsafe { std::slice::from_raw_parts(r.markers, r.marker_count) }
            };
            Ok(Request::Tex(TexRequest { source, environment, markers }))
        }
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
                        PLD_TS_TEXT => Leaf::Text(unsafe { text_request(l, false) }.map_err(|e| format!("node {i}: {e}"))?),
                        k => return Err(format!("node {i}: a leaf is MATH or TEXT, not kind {k}")),
                    })
                };
                let parent = if n.parent == crate::NONE { None } else { Some(n.parent as usize) };
                // the values are read only under their flags; `layout` checks them
                let unknown = n.flags & !(PLD_TS_NODE_SCALE | PLD_TS_NODE_BASELINE);
                if unknown != 0 {
                    return Err(format!("node {i}: unknown flags {unknown:#x}"));
                }
                // SAFETY (assume_init): the header obliges a caller who sets a flag to set its
                // value; without the flag the value is never read.
                let scale = if n.flags & PLD_TS_NODE_SCALE != 0 { Some(unsafe { n.scale.assume_init() }) } else { None };
                let baseline =
                    if n.flags & PLD_TS_NODE_BASELINE != 0 { Some(unsafe { n.baseline.assume_init() }) } else { None };
                out.push(LayoutNode { parent, style, leaf, scale, baseline });
            }
            Ok(Request::Layout(out))
        }
        k => Err(format!("unknown request kind {k}")),
    }
}

/// See `include/palladion_typeset.h`.
///
/// # Safety
/// `sha256` points to 32 bytes.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn pld_typeset_has_font(sha256: *const u8) -> i32 {
    // SAFETY: the caller's promise.
    let digest = unsafe { digest(sha256) };
    i32::from(digest.is_some_and(|d| crate::faces::has(&d)))
}

/// See `include/palladion_typeset.h`.
///
/// # Safety
/// `sha256` points to 32 bytes, `bytes` to `len` that stay valid for the call; `why`, unless null, is
/// writable.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn pld_typeset_add_font(sha256: *const u8, bytes: *const u8, len: usize, why: *mut PldTsStr) -> i32 {
    // SAFETY: the caller's promise, here and below.
    let Some(file) = (unsafe { digest(sha256) }) else { return PLD_TS_ERR_INVALID };
    if bytes.is_null() {
        return PLD_TS_ERR_INVALID;
    }
    let bytes = unsafe { std::slice::from_raw_parts(bytes, len) };
    let made = catch_unwind(AssertUnwindSafe(|| crate::faces::add(file, bytes)));
    let (status, said) = match made {
        Ok(Ok(())) => return PLD_TS_OK,
        Ok(Err(e)) => (PLD_TS_ERR_INVALID, e),
        Err(_) => (PLD_TS_ERR_INTERNAL, "a fault inside the library while the font was read".to_string()),
    };
    if !why.is_null() {
        // It stays readable while the process lives; each reason is kept once.
        static SAID: std::sync::Mutex<std::collections::BTreeSet<&'static str>> = std::sync::Mutex::new(std::collections::BTreeSet::new());
        let mut kept = SAID.lock().unwrap_or_else(|p| p.into_inner());
        let said: &'static str = match kept.get(said.as_str()) {
            Some(before) => before,
            None => {
                let said: &'static str = said.leak();
                kept.insert(said);
                said
            }
        };
        unsafe { *why = PldTsStr { ptr: said.as_ptr().cast(), len: said.len() } };
    }
    status
}

unsafe fn digest(sha256: *const u8) -> Option<crate::faces::Digest> {
    // SAFETY: the caller promises 32 bytes, aligned for a byte.
    (!sha256.is_null()).then(|| unsafe { *sha256.cast::<crate::faces::Digest>() })
}

/// See `include/palladion_typeset.h`.
///
/// # Safety
/// `requests` points to `count` requests whose strings and node arrays stay valid for
/// the call; `out` is writable.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn pld_typeset_checked(
    abi: u32,
    request_size: usize,
    requests: *const PldTsRequest,
    count: usize,
    out: *mut *mut PldTsResults,
) -> i32 {
    if !out.is_null() {
        // SAFETY: `out` is non-null and the caller promises it is writable.
        unsafe { *out = std::ptr::null_mut() };
    }
    // before any request is read: a caller built against other types would read them
    // with another stride
    if abi != ABI_VERSION || request_size != std::mem::size_of::<PldTsRequest>() {
        return PLD_TS_ERR_VERSION;
    }
    if out.is_null() {
        return PLD_TS_ERR_INVALID;
    }
    if requests.is_null() && count != 0 {
        return PLD_TS_ERR_INVALID;
    }
    let run = AssertUnwindSafe(|| {
        // held until the batch is dropped, at the end of this closure (lib.rs, Serial)
        let _one_at_a_time = crate::Serial::lock_for(crate::SCHEDULE);
        let reqs: &[PldTsRequest] = if count == 0 {
            &[]
        } else {
            // SAFETY: checked non-null above; the caller promises `count` requests.
            unsafe { std::slice::from_raw_parts(requests, count) }
        };
        let parsed: Vec<Result<Request, String>> = reqs.iter().map(|r| unsafe { request(r) }).collect();
        let valid: Vec<Request> = parsed.iter().filter_map(|r| r.as_ref().ok().cloned()).collect();
        let origin = crate::Origin {
            call: requests as usize,
            index: parsed.iter().enumerate().filter(|(_, r)| r.is_ok()).map(|(i, _)| i as u32).collect(),
        };
        let mut batch = crate::typeset_unserialized(&valid, crate::SCHEDULE, Some(&origin));
        // Put the invalid requests' errors back in their places.
        let mut done = batch.results.into_iter();
        batch.results = parsed
            .iter()
            .map(|p| match p {
                Ok(_) => done.next().expect("one result per valid request"),
                Err(e) => Err(crate::TsError::new(ErrorKind::Invalid, e.clone())),
            })
            .collect();
        let kinds: Vec<u32> = reqs.iter().map(|r| r.kind).collect();
        Box::into_raw(crate::phases::timed(crate::phases::Phase::Pack, || pack(&batch, &kinds)))
    });
    match catch_unwind(run) {
        Ok(arena) => {
            // SAFETY: `out` is non-null and writable (checked above).
            unsafe { *out = arena.cast::<PldTsResults>() };
            PLD_TS_OK
        }
        Err(_) => PLD_TS_ERR_INTERNAL,
    }
}

/// Release a result arena. Null is ignored.
///
/// # Safety
/// `results` came from `pld_typeset_checked` and is not used afterwards.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn pld_typeset_free(results: *mut PldTsResults) {
    if results.is_null() {
        return;
    }
    // SAFETY: the header is the arena's first field (repr(C)), so this is the Box.
    drop(unsafe { Box::from_raw(results.cast::<Arena>()) });
}

/// Which requests of the call given `requests` a thread is setting now (the header).
///
/// # Safety
/// `indices` is writable for `cap` indices; `requests` is only compared, never read.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn pld_typeset_running(requests: *const PldTsRequest, indices: *mut u32, cap: usize) -> usize {
    let running = crate::running(requests as usize);
    if !indices.is_null() {
        for (i, &index) in running.iter().take(cap).enumerate() {
            // SAFETY: i < cap, and the caller promises `cap` writable indices.
            unsafe { *indices.add(i) = index };
        }
    }
    running.len()
}

#[unsafe(no_mangle)]
pub extern "C" fn pld_typeset_abi_version() -> u32 {
    ABI_VERSION
}

#[cfg(test)]
mod tests {
    //! The arena on its own, without Typst, so that Miri can check its pointer
    //! discipline (`cargo +nightly miri test --lib ffi`).
    use std::sync::Arc;

    use super::*;
    use crate::{Item, LayoutBox, Outline, Path, SyntaxNode};

    fn content(n: u32) -> Content {
        Content {
            width: n as f32,
            height: 1.0,
            depth: 0.5,
            ink: [0.0, 0.0, 1.0, 1.0],
            items: (0..n)
                .map(|i| Item { outline: i % 2, rule: i % 2 == 1, transform: [1.0, 0.0, 0.0, 1.0, i as f32, 0.0], rgba: 255, node: 0, source: (0, 1), ink: [0.0; 4], advance: 0.0, line: crate::NONE })
                .collect(),
            syntax: vec![SyntaxNode { parent: crate::NONE, start: 0, end: 1, kind: "ScopeRoot" }],
        }
    }

    fn leaf_box(c: Option<Content>) -> LayoutBox {
        LayoutBox { left: 0.0, top: 0.0, width: 2.0, height: 1.0, content_left: 0.0, baseline: 0.5, content: c }
    }

    #[test]
    fn every_pointer_reads_back() {
        let glyph = Arc::new(Path { verbs: vec![0, 1, 4], points: vec![0.0, 0.0, 1.0, 1.0], bounds: [0.0, 0.0, 1.0, 1.0] });
        let batch = Batch {
            results: vec![
                Ok(Output::Layout(vec![leaf_box(None), leaf_box(Some(content(2))), leaf_box(Some(content(3)))])),
                Ok(Output::Content(content(4))),
                Err(crate::TsError::new(ErrorKind::Convert, "no")),
                Ok(Output::Layout(vec![leaf_box(None), leaf_box(Some(content(1)))])),
            ],
            outlines: vec![
                Outline { glyph: Some(7), font: Some(Arc::from("F")), path: glyph.clone() },
                Outline { glyph: None, font: None, path: glyph },
            ],
        };
        let arena = Box::into_raw(pack(&batch, &[PLD_TS_LAYOUT, PLD_TS_MATH, PLD_TS_MATH, PLD_TS_LAYOUT]));
        let h = unsafe { &*arena.cast::<PldTsResults>() };
        let results = unsafe { std::slice::from_raw_parts(h.results, h.result_count) };
        let mut widths = Vec::new();
        for r in results {
            let mut read = |c: &PldTsContent| {
                let items = unsafe { std::slice::from_raw_parts(c.items, c.item_count) };
                let syntax = unsafe { std::slice::from_raw_parts(c.syntax, c.syntax_count) };
                let kind = unsafe { std::slice::from_raw_parts(syntax[0].kind.ptr.cast::<u8>(), syntax[0].kind.len) };
                assert_eq!(kind, b"ScopeRoot");
                assert_eq!(items.len() as f32, c.width);
                widths.push(c.width);
            };
            match r.kind {
                PLD_TS_LAYOUT => {
                    let boxes = unsafe { std::slice::from_raw_parts(r.boxes, r.box_count) };
                    for b in boxes.iter().filter(|b| !b.content.is_null()) {
                        read(unsafe { &*b.content });
                    }
                }
                _ if r.status == PLD_TS_OK => read(&r.content),
                _ => {
                    let m = unsafe { std::slice::from_raw_parts(r.message.ptr.cast::<u8>(), r.message.len) };
                    assert_eq!(m, b"no");
                }
            }
        }
        assert_eq!(widths, vec![2.0, 3.0, 4.0, 1.0]);
        let outlines = unsafe { std::slice::from_raw_parts(h.outlines, h.outline_count) };
        let font = unsafe { std::slice::from_raw_parts(outlines[0].font.ptr.cast::<u8>(), outlines[0].font.len) };
        assert_eq!(font, b"F");
        assert_eq!(outlines[1].glyph, crate::NONE);
        let verbs = unsafe { std::slice::from_raw_parts(h.verbs, h.verb_count) };
        assert_eq!(verbs, &[0, 1, 4, 0, 1, 4]);
        unsafe { pld_typeset_free(arena.cast()) };
    }

    /// A node's scale and baseline are read only under their flags, so a caller may leave
    /// them uninitialised (under Miri, reading one would be reported).
    #[test]
    fn node_values_are_read_only_under_their_flags() {
        let s = |b: &'static [u8]| PldTsStr { ptr: b.as_ptr().cast(), len: b.len() };
        let req = |kind, nodes: *const PldTsLayoutNode, node_count| PldTsRequest {
            kind,
            flags: 0,
            source: s(b"x"),
            font: EMPTY,
            weight: 0,
            wrap_width: 0.0,
            nodes,
            node_count,
            environment: EMPTY,
            markers: std::ptr::null(),
            marker_count: 0,
        };
        let leaf = req(PLD_TS_TEXT, std::ptr::null(), 0);
        let node = |parent, leaf: *const PldTsRequest| PldTsLayoutNode {
            parent,
            style: s(b""),
            leaf,
            flags: 0,
            scale: MaybeUninit::uninit(),
            baseline: MaybeUninit::uninit(),
        };
        let mut nodes = [node(crate::NONE, std::ptr::null()), node(0, &leaf), node(0, std::ptr::null())];
        let parse = |nodes: &[PldTsLayoutNode]| match unsafe { request(&req(PLD_TS_LAYOUT, nodes.as_ptr(), nodes.len())) } {
            Ok(Request::Layout(ns)) => ns.iter().map(|n| (n.scale, n.baseline)).collect::<Vec<_>>(),
            other => panic!("{other:?}"),
        };
        assert_eq!(parse(&nodes), vec![(None, None); 3]);
        nodes[1].flags = PLD_TS_NODE_SCALE;
        nodes[1].scale = MaybeUninit::new(2.0);
        nodes[2].flags = PLD_TS_NODE_BASELINE;
        nodes[2].baseline = MaybeUninit::new(-0.5);
        assert_eq!(parse(&nodes), vec![(None, None), (Some(2.0), None), (None, Some(-0.5))]);
    }
}
