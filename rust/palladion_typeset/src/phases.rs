//! Time spent per phase of a request, for the latency breakdown (`cargo build --features
//! phases`; `pld-typeset-corpus latency --phases`). Without the feature, `timed` is the
//! bare call and nothing is recorded. Totals are process-wide, in nanoseconds.
#[derive(Debug, Clone, Copy)]
pub enum Phase {
    /// LaTeX to Typst math: parse, emit, and the syntax tree with offsets.
    Convert,
    /// Typst's compile (evaluation and layout).
    Compile,
    /// The frame walk into items, outline lookups and stroking included.
    Walk,
    /// Glyph outline lookups (and extraction on a cache miss), inside Walk.
    Outline,
    /// Strokes expanded to fills, inside Walk.
    Stroke,
    /// Spans to syntax nodes and items into the result, after Walk.
    Provenance,
    /// One request on its pool thread, end to end (`run_one`).
    Request,
    /// The batch: pool dispatch, requests, memo eviction and the outline table.
    Batch,
    /// Memo eviction after the batch, inside Batch.
    Evict,
    /// Packing the result arena for C.
    Pack,
}

pub const NAMES: [&str; 10] =
    ["convert", "compile", "walk", "outline", "stroke", "provenance", "request", "batch", "evict", "pack"];

#[cfg(feature = "phases")]
static TOTALS: [std::sync::atomic::AtomicU64; 10] = [const { std::sync::atomic::AtomicU64::new(0) }; 10];

#[inline(always)]
pub(crate) fn timed<T>(_p: Phase, f: impl FnOnce() -> T) -> T {
    #[cfg(feature = "phases")]
    {
        let t = std::time::Instant::now();
        let r = f();
        TOTALS[_p as usize].fetch_add(t.elapsed().as_nanos() as u64, std::sync::atomic::Ordering::Relaxed);
        r
    }
    #[cfg(not(feature = "phases"))]
    f()
}

/// The totals since the last call, in nanoseconds, in `NAMES` order; `None` without the
/// feature.
pub fn take() -> Option<[u64; 10]> {
    #[cfg(feature = "phases")]
    {
        Some(std::array::from_fn(|i| TOTALS[i].swap(0, std::sync::atomic::Ordering::Relaxed)))
    }
    #[cfg(not(feature = "phases"))]
    None
}
