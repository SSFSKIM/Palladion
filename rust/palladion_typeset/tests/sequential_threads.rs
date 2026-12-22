//! The sequential schedule (the thread-sanitize preset's) leaves no thread behind: no pool of
//! the crate's, and no rayon global pool, which Typst's parallel page layout would otherwise
//! start. A test binary of its own, so that no other test's pool is counted.
#![cfg(target_os = "linux")]

use palladion_typeset::{Request, Schedule, TexRequest, typeset_batch_on};

/// This process's threads (Linux: /proc/self/status).
fn threads() -> usize {
    let status = std::fs::read_to_string("/proc/self/status").expect("/proc/self/status");
    let line = status.lines().find(|l| l.starts_with("Threads:")).expect("a Threads line");
    line["Threads:".len()..].trim().parse().expect("a count")
}

#[test]
fn the_sequential_schedule_starts_no_pool_and_the_pooled_one_does() {
    let requests = [
        Request::Math(r"\frac{-b \pm \sqrt{b^2 - 4ac}}{2a}"),
        Request::Math(r"\sum_{k=1}^{n} k^2"),
        Request::Tex(TexRequest { source: r"A paragraph with $x^2$ in it.", environment: "center", markers: &[] }),
    ];
    let before = threads();
    for _ in 0..3 {
        let b = typeset_batch_on(&requests, Schedule::Sequential);
        assert!(b.results.iter().all(|r| r.is_ok()), "{:?}", b.results);
    }
    // a joined thread can still be counted for a moment while the kernel tears it down
    let deadline = std::time::Instant::now() + std::time::Duration::from_secs(5);
    while threads() != before && std::time::Instant::now() < deadline {
        std::thread::sleep(std::time::Duration::from_millis(10));
    }
    assert_eq!(threads(), before, "the sequential schedule left threads behind");
    // and the count sees a pool when there is one
    typeset_batch_on(&requests, Schedule::Pooled);
    assert!(threads() > before, "the pooled schedule's threads are not counted");
}
