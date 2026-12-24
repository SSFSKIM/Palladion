//! Palladion's typesetting library (C1 K3, contract Y6): LaTeX equations, text and
//! layout trees in, glyph outlines with provenance and solved boxes out.
//!
//! The C interface (`include/palladion_typeset.h`, `ffi`) takes a batch of requests and
//! returns one result arena. This module is the same pipeline as a Rust API, which the
//! crate's tests and its corpus runner use.
//!
//! Everything runs inside the library: mitex parses the LaTeX (vendored with a macro
//! budget and a depth limit), the emitter writes Typst math with a source map, Typst
//! lays it out with the bundled fonts, and taffy places layout trees whose leaves are
//! measured by typesetting them. Nothing reads the file system or the network.
use std::collections::{HashMap, VecDeque};
use std::panic::{AssertUnwindSafe, catch_unwind};
use std::sync::{Arc, Condvar, Mutex, MutexGuard, OnceLock};
use std::time::Instant;


mod cm;
mod css;
mod emitter;
mod faces;
pub mod ffi;
mod frame;
mod boxtree;
mod layout;
mod math;
pub mod outline;
mod paragraph;
#[doc(hidden)]
pub mod phases;
mod runs;
mod spec;
mod syntax;
mod dots_table;
mod texclass_table;
mod script_chars_table;
mod texspace;
mod text;
mod textmode;
mod texpar;
mod tfm;
pub mod vector;
mod world;

pub use math::MAX_SOURCE_BYTES;
pub use outline::Path;
pub use syntax::SyntaxNodeOut as SyntaxNode;

/// "No index" in item and node references.
pub const NONE: u32 = u32::MAX;

/// Why a request produced no result. Every failure is one of these; panics are caught
/// and reported as `Internal`.
#[derive(Debug, Clone, Copy, PartialEq, Eq, serde::Serialize)]
pub enum ErrorKind {
    /// The request itself is malformed (unknown font family, bad style, bad tree).
    Invalid,
    /// The LaTeX is not understood (unknown command, malformed construct).
    Convert,
    /// Typst rejected the converted document.
    Compile,
    /// The input exceeds a hardening limit (size, nesting depth, macro budget).
    Limit,
    /// A bug: a panic inside the library, caught at the request boundary.
    Internal,
    /// A character no linked face has a glyph for (a non-Latin script in the text face,
    /// for one), which would otherwise be drawn as an empty box.
    Glyph,
}

#[derive(Debug, Clone, PartialEq, serde::Serialize)]
pub struct TsError {
    pub kind: ErrorKind,
    pub message: String,
}

impl TsError {
    pub(crate) fn new(kind: ErrorKind, message: impl Into<String>) -> Self {
        TsError { kind, message: message.into() }
    }
}

/// A text request. Lengths are in em of the base size (10 pt).
#[derive(Debug, Clone, Copy, Default)]
pub struct TextRequest<'a> {
    pub text: &'a str,
    /// A linked family's name, or declarations that name an author's own faces beside them
    /// (`faces::Setting::parse`); `None` is the default text family (`world::TEXT_FAMILY`).
    pub family: Option<&'a str>,
    /// CSS weight (1-1000); 0 is 400.
    pub weight: u16,
    pub italic: bool,
    /// Wrap width in em; `None` sets the text on one line per paragraph.
    pub wrap: Option<f32>,
}

#[derive(Debug, Clone, Copy)]
pub enum Leaf<'a> {
    Math(&'a str),
    Text(TextRequest<'a>),
}

/// A node of a layout tree. Node 0 is the root; every other node names an earlier
/// node as its parent, and children are ordered as they appear.
#[derive(Debug, Clone, Default)]
pub struct LayoutNode<'a> {
    pub parent: Option<usize>,
    /// CSS declarations (`ffi`'s header lists the supported subset); lengths in em.
    pub style: &'a str,
    /// The content of a leaf; `None` for a container.
    pub leaf: Option<Leaf<'a>>,
    /// A leaf's em in the tree's em (`None`: the tree's): Y6's `PLD_TS_NODE_SCALE`.
    pub scale: Option<f32>,
    /// A sized box's first baseline, in em below its border box's top: Y6's
    /// `PLD_TS_NODE_BASELINE`.
    pub baseline: Option<f32>,
}

/// A `Tex`: the author's string set as a paragraph of LaTeX's text mode, in the
/// environment Manim writes around it (Y6's `PLD_TS_TEX`).
#[derive(Debug, Clone, Copy, Default)]
pub struct TexRequest<'a> {
    pub source: &'a str,
    /// `center`, `""` (Manim's `tex_environment=None`), `flushleft`, `flushright` or
    /// `minipage}{w` (optionally `minipage}[pos]{w`), as Manim writes it.
    pub environment: &'a str,
    /// Sorted byte offsets in `source` where Manim puts a group marker (a `\special`): a
    /// marker ends a control word and no ligature or kern crosses it.
    pub markers: &'a [u32],
}

#[derive(Debug, Clone)]
pub enum Request<'a> {
    /// A LaTeX math body, typeset in display style as Manim's `MathTex` does.
    Math(&'a str),
    Text(TextRequest<'a>),
    Layout(Vec<LayoutNode<'a>>),
    Tex(TexRequest<'a>),
}

/// One drawn item: an outline of the batch's table placed by an affine transform.
#[derive(Debug, Clone, PartialEq, serde::Serialize)]
pub struct Item {
    /// Index into `Batch::outlines`.
    pub outline: u32,
    /// A shape Typst synthesized (a fraction bar, a radical's vinculum) rather than a glyph.
    /// Clear on a glyph assembly (a stretched delimiter, arrow or brace drawn from its
    /// parts), whose outline, like a rule's, has no glyph id.
    pub rule: bool,
    /// a b c d e f: outline (em, y up) -> content (em, y up): x' = a x + c y + e,
    /// y' = b x + d y + f.
    pub transform: [f32; 6],
    /// sRGB-encoded RGBA8, 0xRRGGBBAA.
    pub rgba: u32,
    /// Provenance: index into `Content::syntax`, or `NONE`.
    pub node: u32,
    /// Provenance: byte range in the request's source, or (`NONE`, `NONE`).
    pub source: (u32, u32),
    /// x0, y0, x1, y1 of this item's ink in the content's frame, exact (the extrema of its
    /// placed outline, the values the content's `ink` is the union of); NaN, all four,
    /// when it draws nothing.
    pub ink: [f32; 4],
    /// A glyph's shaped advance in em (kerning included); 0 for a rule or an assembly. Rust-side only,
    /// for the layout measures: not part of the C interface.
    pub advance: f32,
    /// A `Tex` paragraph's line the item is on, counted from 0 at the top; `NONE` in every
    /// other request.
    pub line: u32,
}

/// Typeset content. Lengths in em; the origin is the left end of the first baseline,
/// y up.
#[derive(Debug, Clone, PartialEq, serde::Serialize, Default)]
pub struct Content {
    /// Advance width.
    pub width: f32,
    /// Extent above the first baseline.
    pub height: f32,
    /// Extent below the first baseline.
    pub depth: f32,
    /// x0, y0, x1, y1 of the drawn ink, exact (curve extrema, not control points); zeros
    /// when nothing is drawn.
    pub ink: [f32; 4],
    pub items: Vec<Item>,
    /// The LaTeX syntax tree (math only), pre-order.
    pub syntax: Vec<SyntaxNode>,
}

/// A solved layout node. Lengths in em, relative to the root's top-left corner, y down.
#[derive(Debug, Clone, PartialEq, serde::Serialize)]
pub struct LayoutBox {
    pub left: f32,
    pub top: f32,
    pub width: f32,
    pub height: f32,
    /// Left edge of the content box (inside padding and border): a leaf's content origin
    /// sits at (`content_left`, `top + baseline`).
    pub content_left: f32,
    /// The first baseline below `top`: a leaf's content's, a sized box's stated one, a
    /// container's as its layout computed it (CSS's rule, Y6's `PldTsLayoutBox`); NaN
    /// when there is none.
    pub baseline: f32,
    /// A leaf's content, typeset at the leaf's solved width.
    pub content: Option<Content>,
}

#[derive(Debug, Clone, PartialEq, serde::Serialize)]
pub enum Output {
    Content(Content),
    Layout(Vec<LayoutBox>),
}

/// An outline of the batch's table: a glyph (`glyph` and `font` set) or a shape.
#[derive(Debug, Clone, PartialEq)]
pub struct Outline {
    pub glyph: Option<u16>,
    pub font: Option<Arc<str>>,
    pub path: Arc<Path>,
}

#[derive(Debug, Clone, PartialEq)]
pub struct Batch {
    pub results: Vec<Result<Output, TsError>>,
    /// Every outline the results draw, each glyph once, in order of first use.
    pub outlines: Vec<Outline>,
}

/// An outline a request draws, before the batch's table is assembled.
#[derive(Clone)]
pub(crate) enum OutlineRef {
    Glyph(outline::GlyphKey, Arc<outline::Glyph>),
    Shape(Arc<Path>),
    /// A character of a TeX text font (`tfm`): its font's PostScript name and its code.
    Text(Arc<str>, u8, Arc<Path>),
}

/// One request's content with request-local outline indices.
pub(crate) struct Typeset {
    pub content: Content,
    refs: Vec<OutlineRef>,
    glyphs: HashMap<outline::GlyphKey, u32>,
    shapes: HashMap<outline::ShapeKey, u32>,
    texts: HashMap<(Arc<str>, u8), u32>,
    /// an item with ink has been pushed through `push_item`
    inked: bool,
}

impl Typeset {
    pub(crate) fn new(width: f64, height: f64, depth: f64) -> Self {
        Typeset {
            content: Content { width: width as f32, height: height as f32, depth: depth as f32, ..Default::default() },
            refs: Vec::new(),
            glyphs: HashMap::new(),
            shapes: HashMap::new(),
            texts: HashMap::new(),
            inked: false,
        }
    }

    /// The path an outline index of this content draws.
    fn path_of(&self, outline: u32) -> &Arc<Path> {
        match &self.refs[outline as usize] {
            OutlineRef::Glyph(_, g) => &g.path,
            OutlineRef::Shape(p) | OutlineRef::Text(_, _, p) => p,
        }
    }

    /// Adds an item drawing outline `outline` of this content, placed by `transform`.
    fn push_item(&mut self, outline: u32, rule: bool, transform: [f64; 6], rgba: u32, node: u32, source: (u32, u32), advance: f64, line: u32) {
        let bounds = frame::item_bounds(self.path_of(outline), &transform).map(|b| b.map(|v| v as f32));
        if let Some(b) = bounds {
            let ink = &mut self.content.ink;
            *ink = if !self.inked {
                b
            } else {
                [ink[0].min(b[0]), ink[1].min(b[1]), ink[2].max(b[2]), ink[3].max(b[3])]
            };
            self.inked = true;
        }
        self.content.items.push(Item {
            outline,
            rule,
            transform: transform.map(|v| v as f32),
            rgba,
            node,
            source,
            ink: bounds.unwrap_or([f32::NAN; 4]),
            advance: advance as f32,
            line,
        });
    }

    /// Adds a character of a TeX text font, drawn with its own outline (`tfm::outline`).
    #[allow(clippy::too_many_arguments)]
    pub(crate) fn push_text(&mut self, font: &'static str, ps_name: &Arc<str>, code: u8, path: Arc<Path>, transform: [f64; 6], rgba: u32, node: u32, source: (u32, u32), advance: f64, line: u32) {
        let n = self.refs.len() as u32;
        let key = (ps_name.clone(), code);
        let idx = *self.texts.entry(key).or_insert_with(|| {
            self.refs.push(OutlineRef::Text(ps_name.clone(), code, path));
            n
        });
        let _ = font;
        self.push_item(idx, false, transform, rgba, node, source, advance, line);
    }

    /// Adds `other`'s items, each placed by `other`'s transform, magnified by `scale` and
    /// moved by (`dx`, `dy`) em, with its node and source mapped and its line set.
    pub(crate) fn absorb(&mut self, other: &Typeset, dx: f64, dy: f64, scale: f64, node: impl Fn(u32) -> u32, source: impl Fn((u32, u32)) -> (u32, u32), line: u32) {
        let mut map = Vec::with_capacity(other.refs.len());
        for r in &other.refs {
            let n = self.refs.len() as u32;
            map.push(match r {
                OutlineRef::Glyph(key, g) => *self.glyphs.entry(*key).or_insert_with(|| {
                    self.refs.push(OutlineRef::Glyph(*key, g.clone()));
                    n
                }),
                OutlineRef::Shape(path) => *self.shapes.entry(outline::ShapeKey::of(path)).or_insert_with(|| {
                    self.refs.push(OutlineRef::Shape(path.clone()));
                    n
                }),
                OutlineRef::Text(name, code, path) => *self.texts.entry((name.clone(), *code)).or_insert_with(|| {
                    self.refs.push(OutlineRef::Text(name.clone(), *code, path.clone()));
                    n
                }),
            });
        }
        for it in &other.content.items {
            let t = it.transform.map(|v| f64::from(v) * scale);
            let t = [t[0], t[1], t[2], t[3], t[4] + dx, t[5] + dy];
            let src = if it.source.0 == NONE { it.source } else { source(it.source) };
            let nd = if it.node == NONE { NONE } else { node(it.node) };
            self.push_item(map[it.outline as usize], it.rule, t, it.rgba, nd, src, f64::from(it.advance) * scale, line);
        }
    }

    pub(crate) fn push(&mut self, item: frame::RawItem, node: u32, source: Option<(u32, u32)>) {
        let rule = matches!(item.ink, frame::Ink::Shape(_));
        let (outline, path) = match item.ink {
            frame::Ink::Glyph(key, glyph) => {
                let path = glyph.path.clone();
                let n = self.refs.len() as u32;
                let idx = *self.glyphs.entry(key).or_insert_with(|| {
                    self.refs.push(OutlineRef::Glyph(key, glyph));
                    n
                });
                (idx, path)
            }
            // equal shapes and assemblies (outlines free of position) share an entry
            frame::Ink::Shape(path) | frame::Ink::Assembly(path) => {
                let n = self.refs.len() as u32;
                let idx = *self.shapes.entry(outline::ShapeKey::of(&path)).or_insert_with(|| {
                    self.refs.push(OutlineRef::Shape(path.clone()));
                    n
                });
                (idx, path)
            }
        };
        let bounds = frame::item_bounds(&path, &item.transform).map(|b| b.map(|v| v as f32));
        if let Some(b) = bounds {
            // (`inked`, not the item count: a text run's glyphs, `push_text`, share the union)
            let ink = &mut self.content.ink;
            *ink = if !self.inked {
                b
            } else {
                [ink[0].min(b[0]), ink[1].min(b[1]), ink[2].max(b[2]), ink[3].max(b[3])]
            };
            self.inked = true;
        }
        self.content.items.push(Item {
            outline,
            rule,
            transform: item.transform.map(|v| v as f32),
            rgba: item.rgba,
            node,
            source: source.unwrap_or((NONE, NONE)),
            ink: bounds.unwrap_or([f32::NAN; 4]),
            advance: item.advance as f32,
            line: NONE,
        });
    }
}

/// A request's result before the batch's outline table is assembled.
pub(crate) enum Partial {
    Content(Typeset),
    Layout(Vec<(LayoutBox, Option<Typeset>)>),
}

/// The typesetting threads, which serve the calls of a process by turns: a thread that becomes
/// free takes a request of the call that has waited longest since it was last served. So a call of
/// one text is not held up by the many requests of another.
struct Pool {
    threads: rayon::ThreadPool,
    /// The calls with requests that no thread has taken, the next to be served first.
    waiting: Mutex<VecDeque<Turns>>,
}

/// A call's place among the others.
struct Turns {
    /// Sets one request, by its index. `Pool::map` lends it until each of its requests is set.
    set: &'static (dyn Fn(usize) + Sync),
    next: usize,
    count: usize,
}

impl Pool {
    /// `one` of each request, in their order.
    fn map<T, F>(&'static self, requests: &[Request], one: F) -> Vec<T>
    where
        T: Send + Sync,
        F: Fn((usize, &Request)) -> T + Sync,
    {
        let results: Vec<OnceLock<T>> = requests.iter().map(|_| OnceLock::new()).collect();
        let left = Arc::new((Mutex::new(requests.len()), Condvar::new()));
        let set = |i: usize| {
            let _ = results[i].set(one((i, &requests[i])));
            let left = Arc::clone(&left); // with none left, this function's own may be gone
            let mut n = left.0.lock().unwrap_or_else(|p| p.into_inner());
            *n -= 1;
            if *n == 0 {
                left.1.notify_all();
            }
        };
        let set: &(dyn Fn(usize) + Sync) = &set;
        // SAFETY: this function returns only when `left` is 0, which each request's `set` counts
        // down as the last thing it does with what it borrows, and `take` hands out each index
        // once, so no thread uses `set` after that. A panic in `set` ends the process (rayon's
        // rule for a spawned task), and nothing between here and the wait can unwind.
        let set = unsafe { std::mem::transmute::<&(dyn Fn(usize) + Sync), &'static (dyn Fn(usize) + Sync)>(set) };
        if !requests.is_empty() {
            self.calls().push_back(Turns { set, next: 0, count: requests.len() });
        }
        // One task for each request, but a task sets whichever request's turn it is.
        for _ in requests {
            self.threads.spawn_fifo(|| {
                let (set, i) = self.take();
                set(i);
            });
        }
        let mut n = left.0.lock().unwrap_or_else(|p| p.into_inner());
        while *n > 0 {
            n = left.1.wait(n).unwrap_or_else(|p| p.into_inner());
        }
        drop(n);
        results.into_iter().map(|r| r.into_inner().expect("every request was set")).collect()
    }

    fn calls(&self) -> MutexGuard<'_, VecDeque<Turns>> {
        self.waiting.lock().unwrap_or_else(|p| p.into_inner())
    }

    /// The request whose turn it is. There is one: as many tasks were spawned as requests wait.
    fn take(&self) -> (&'static (dyn Fn(usize) + Sync), usize) {
        let mut calls = self.calls();
        let mut call = calls.pop_front().expect("a request for each task");
        let of = (call.set, call.next);
        call.next += 1;
        if call.next < call.count {
            calls.push_back(call);
        }
        of
    }
}

fn pool() -> &'static Pool {
    static POOL: OnceLock<Pool> = OnceLock::new();
    POOL.get_or_init(|| {
        let threads = std::thread::available_parallelism().map_or(4, |n| n.get()).min(8);
        Pool { threads: threads_of(threads), waiting: Mutex::default() }
    })
}

fn threads_of(count: usize) -> rayon::ThreadPool {
    rayon::ThreadPoolBuilder::new()
        .num_threads(count)
        // Typesetting recurses along the equation; the parser's depth limit bounds
        // the recursion and a large stack keeps it far from the end (C1 FD13).
        .stack_size(STACK_BYTES)
        .thread_name(|i| format!("pld-typeset-{i}"))
        .build()
        .expect("typesetting thread pool")
}

/// Stack of each typesetting thread (reserved, not committed, until touched).
pub const STACK_BYTES: usize = 256 << 20;

/// The requests threads are setting now, with the call each belongs to: what
/// pld_typeset_running reads while a call does not end.
static RUNNING: Mutex<Vec<(Call, u32, Instant)>> = Mutex::new(Vec::new());

/// A call through the C interface: the address of its requests.
type Call = usize;

/// The call a batch serves and, per request of the batch, its index in the call.
pub(crate) struct Origin {
    pub call: Call,
    pub index: Vec<u32>,
}

/// In RUNNING from `new` to its drop.
struct Running(Call, u32);

impl Running {
    fn new(origin: &Origin, i: usize) -> Self {
        let (call, index) = (origin.call, origin.index[i]);
        RUNNING.lock().unwrap_or_else(|p| p.into_inner()).push((call, index, Instant::now()));
        Running(call, index)
    }
}

impl Drop for Running {
    fn drop(&mut self) {
        let mut all = RUNNING.lock().unwrap_or_else(|p| p.into_inner());
        if let Some(at) = all.iter().position(|r| (r.0, r.1) == (self.0, self.1)) {
            all.swap_remove(at);
        }
    }
}

/// The indices of `call`'s requests that a thread is setting, the longest running first.
pub(crate) fn running(call: Call) -> Vec<u32> {
    let all = RUNNING.lock().unwrap_or_else(|p| p.into_inner());
    let mut of: Vec<(Instant, u32)> = all.iter().filter(|r| r.0 == call).map(|r| (r.2, r.1)).collect();
    of.sort();
    of.into_iter().map(|r| r.1).collect()
}

fn run_one(req: &Request) -> Result<Partial, TsError> {
    phases::timed(phases::Phase::Request, || match req {
        Request::Math(tex) => math::typeset(tex).map(Partial::Content),
        Request::Text(t) => text::typeset(t).map(Partial::Content),
        Request::Layout(nodes) => layout::solve(nodes).map(Partial::Layout),
        Request::Tex(t) => texpar::typeset(t).map(Partial::Content),
    })
}

fn panic_message(p: Box<dyn std::any::Any + Send>) -> String {
    p.downcast_ref::<String>()
        .cloned()
        .or_else(|| p.downcast_ref::<&str>().map(|s| s.to_string()))
        .unwrap_or_else(|| "panic".to_string())
}

/// How a batch's requests are mapped. The results depend only on the requests, so the two
/// differ in speed alone (`tests/schedule.rs` compares them over the corpora).
#[doc(hidden)]
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Schedule {
    /// In parallel on the typesetting pool (`pld-typeset-*` threads, `STACK_BYTES` each), by
    /// turns with the other batches there (`Pool`).
    Pooled,
    /// One after another on one thread made for the batch and joined before the call
    /// returns (`sequential`), one batch at a time in the process (`Serial`); no thread is
    /// shared with another batch.
    Sequential,
}

/// The schedule `typeset_batch` uses: the pool, except in a build with the `sequential`
/// feature, which only the thread-sanitize preset turns on. The crate is not built with
/// ThreadSanitizer, so it cannot see the pool hand a request's memory back to the caller
/// (rayon's latches are atomics and futexes in code it does not instrument). Every
/// allocation a pool thread made and the caller later touched or freed would read as a
/// race. It does see a thread's start and join (pthread_create and pthread_join), the only
/// hand-offs the sequential schedule makes.
pub const SCHEDULE: Schedule = if cfg!(feature = "sequential") { Schedule::Sequential } else { Schedule::Pooled };

/// Gives the library an author's font file by its SHA-256, for texts to name its faces by.
pub fn add_font(sha256: [u8; 32], bytes: &[u8]) -> Result<(), String> {
    faces::add(sha256, bytes)
}

/// Typeset a batch. Requests run in parallel (`SCHEDULE`); the results, and the outline
/// table they share, depend only on the requests (not on scheduling).
pub fn typeset_batch(requests: &[Request]) -> Batch {
    typeset_batch_on(requests, SCHEDULE)
}

/// `typeset_batch` with the schedule named, for the test that compares the two.
#[doc(hidden)]
pub fn typeset_batch_on(requests: &[Request], schedule: Schedule) -> Batch {
    let _one_at_a_time = Serial::lock_for(schedule);
    typeset_unserialized(requests, schedule, None)
}

/// `typeset_batch_on` for a caller that holds `Serial` itself (`ffi`).
pub(crate) fn typeset_unserialized(requests: &[Request], schedule: Schedule, origin: Option<&Origin>) -> Batch {
    phases::timed(phases::Phase::Batch, || batch(requests, schedule, origin))
}

/// The sequential schedule's process-wide lock: a batch, and its caller's use of the results
/// it shares with the caches (`ffi` holds it until the batch is dropped), runs while no other
/// does. Two batches at once share the glyph cache (`outline::glyph`) and comemo's memo, so
/// one batch's thread grows or frees what another's made; the crate's own locks are futexes
/// ThreadSanitizer does not see, and that would read as a race. A pthread mutex it does see.
pub(crate) struct Serial(());

struct SerialMutex(std::cell::UnsafeCell<libc::pthread_mutex_t>);
// SAFETY: the mutex is only ever used through pthread_mutex_lock and pthread_mutex_unlock.
unsafe impl Sync for SerialMutex {}
static SERIAL: SerialMutex = SerialMutex(std::cell::UnsafeCell::new(libc::PTHREAD_MUTEX_INITIALIZER));

impl Serial {
    /// The lock under the sequential schedule; nothing under the pooled one.
    pub(crate) fn lock_for(schedule: Schedule) -> Option<Serial> {
        (schedule == Schedule::Sequential).then(|| {
            // SAFETY: a statically initialized mutex, unlocked by this guard's drop on this thread.
            let r = unsafe { libc::pthread_mutex_lock(SERIAL.0.get()) };
            assert_eq!(r, 0, "pthread_mutex_lock");
            Serial(())
        })
    }
}

impl Drop for Serial {
    fn drop(&mut self) {
        // SAFETY: this thread holds the mutex (lock_for).
        unsafe { libc::pthread_mutex_unlock(SERIAL.0.get()) };
    }
}

fn batch(requests: &[Request], schedule: Schedule, origin: Option<&Origin>) -> Batch {
    // rule 18 places scripts by TeX's boxes of the Computer Modern characters drawn, and
    // rule 14 kerns adjacent characters of one font
    typst_layout::TEX_GLYPH_BOX.get_or_init(|| cm::tex_box);
    typst_layout::TEX_LIG_KERN.get_or_init(|| cm::tex_pair);
    // rules 9 to 12 place overlines, underlines, radicals and accents by TeX's characters
    typst_layout::TEX_GLYPH_CHAR.get_or_init(|| cm::tex_char);
    let one = |(i, r): (usize, &Request)| {
        let _running = origin.map(|o| Running::new(o, i));
        catch_unwind(AssertUnwindSafe(|| run_one(r)))
            .unwrap_or_else(|p| Err(TsError::new(ErrorKind::Internal, format!("panic: {}", panic_message(p)))))
    };
    let partials: Vec<Result<Partial, TsError>> = match schedule {
        Schedule::Pooled => pool().map(requests, one),
        Schedule::Sequential => sequential(requests, one),
    };
    // Keep memoized layout from recent batches only, so a long-lived daemon's memory
    // stays bounded.
    phases::timed(phases::Phase::Evict, || comemo::evict(10));
    assemble(partials)
}

/// The sequential schedule. The batch runs on a thread of its own, which has the pool's
/// stack (a caller's thread may have far less, and the recursion is deep) and is joined
/// before this returns. Typst lays out a document's pages with rayon (`Engine::parallelize`),
/// which outside a pool would start rayon's global pool and could hand it work; so the
/// thread first makes itself the only worker of a pool of one, which spawns nothing and
/// runs that nested work in place. Rayon never releases a thread it takes over, so each
/// batch leaks that worker's record (a few kilobytes): acceptable in the one build that
/// uses this schedule.
fn sequential<F>(requests: &[Request], one: F) -> Vec<Result<Partial, TsError>>
where
    F: Fn((usize, &Request)) -> Result<Partial, TsError> + Sync,
{
    std::thread::scope(|s| {
        std::thread::Builder::new()
            .name("pld-typeset-sequential".into())
            .stack_size(STACK_BYTES)
            .spawn_scoped(s, || {
                let here = rayon::ThreadPoolBuilder::new()
                    .num_threads(1)
                    .use_current_thread()
                    .build()
                    .expect("a pool of the current thread");
                here.install(|| requests.iter().enumerate().map(&one).collect())
            })
            .expect("typesetting thread")
            .join()
            .unwrap_or_else(|p| std::panic::resume_unwind(p))
    })
}

/// Build the batch's outline table in request order and remap item indices into it.
fn assemble(partials: Vec<Result<Partial, TsError>>) -> Batch {
    let mut outlines: Vec<Outline> = Vec::new();
    let mut glyphs: HashMap<outline::GlyphKey, u32> = HashMap::new();
    let mut shapes: HashMap<outline::ShapeKey, u32> = HashMap::new();
    let mut texts: HashMap<(Arc<str>, u8), u32> = HashMap::new();
    let mut finish = |ts: Typeset| -> Content {
        let map: Vec<u32> = ts
            .refs
            .into_iter()
            .map(|r| match r {
                OutlineRef::Glyph(key, g) => *glyphs.entry(key).or_insert_with(|| {
                    outlines.push(Outline { glyph: Some(key.glyph), font: Some(g.font_name.clone()), path: g.path.clone() });
                    outlines.len() as u32 - 1
                }),
                OutlineRef::Shape(path) => *shapes.entry(outline::ShapeKey::of(&path)).or_insert_with(|| {
                    outlines.push(Outline { glyph: None, font: None, path });
                    outlines.len() as u32 - 1
                }),
                OutlineRef::Text(name, code, path) => *texts.entry((name.clone(), code)).or_insert_with(|| {
                    outlines.push(Outline { glyph: Some(u16::from(code)), font: Some(name), path });
                    outlines.len() as u32 - 1
                }),
            })
            .collect();
        let mut c = ts.content;
        for it in &mut c.items {
            it.outline = map[it.outline as usize];
        }
        c
    };
    let results = partials
        .into_iter()
        .map(|p| {
            p.map(|p| match p {
                Partial::Content(ts) => Output::Content(finish(ts)),
                Partial::Layout(boxes) => Output::Layout(
                    boxes
                        .into_iter()
                        .map(|(mut b, ts)| {
                            b.content = ts.map(&mut finish);
                            b
                        })
                        .collect(),
                ),
            })
        })
        .collect();
    Batch { results, outlines }
}

/// The Typst markup an equation converts to (for diagnostics).
#[doc(hidden)]
pub fn debug_typst(tex: &str) -> Result<String, TsError> {
    match emitter::convert(tex) {
        Ok(c) => Ok(c.typst),
        Err(emitter::ConvertFailure::Convert(m)) => Err(TsError::new(ErrorKind::Convert, m)),
        Err(emitter::ConvertFailure::Compile(m)) => Err(TsError::new(ErrorKind::Compile, m)),
        Err(emitter::ConvertFailure::Limit(l)) => Err(TsError::new(ErrorKind::Limit, format!("{l:?}"))),
    }
}

/// Diagnostics: the box (width, height, depth, in em) of raw Typst math in the
/// equation document, and the y (em, up) of each glyph's baseline.
#[doc(hidden)]
pub fn debug_typst_box(typst_math: &str) -> Result<([f32; 3], Vec<(f32, f32)>), TsError> {
    math::raw_box(typst_math)
}

#[cfg(test)]
mod tests {
    use std::sync::mpsc::channel;

    use super::*;

    /// One thread, so that the order in which requests are set is the order of the turns. The first
    /// request holds it until the second call waits too.
    #[test]
    fn calls_are_served_by_turns() {
        let pool: &'static Pool = Box::leak(Box::new(Pool { threads: threads_of(1), waiting: Mutex::default() }));
        let order = Mutex::new(Vec::new());
        let set = |call: &'static str| {
            let order = &order;
            move |(i, _): (usize, &Request)| {
                order.lock().unwrap().push((call, i));
                (call, i)
            }
        };
        let many = vec![Request::Math("x"); 64];
        let (started, second) = (channel(), channel::<()>());
        let (begun, wait) = (Mutex::new(started.0), Mutex::new(second.1));
        std::thread::scope(|s| {
            let film = s.spawn(|| {
                let one = set("film");
                pool.map(&many, |r| {
                    if r.0 == 0 {
                        begun.lock().unwrap().send(()).unwrap();
                        wait.lock().unwrap().recv().unwrap();
                    }
                    one(r)
                })
            });
            started.1.recv().unwrap();
            let edit = s.spawn(|| pool.map(&many[..2], set("edit")));
            while pool.calls().len() < 2 {
                std::thread::yield_now();
            }
            second.0.send(()).unwrap();
            assert_eq!(edit.join().unwrap(), [("edit", 0), ("edit", 1)]);
            assert_eq!(film.join().unwrap(), (0..64).map(|i| ("film", i)).collect::<Vec<_>>());
        });
        let order = order.lock().unwrap();
        assert_eq!(order[..5], [("film", 0), ("film", 1), ("edit", 0), ("film", 2), ("edit", 1)]);
        assert_eq!(order.len(), 66);
        assert!(pool.map(&[], |r| r.0).is_empty());
    }
}
