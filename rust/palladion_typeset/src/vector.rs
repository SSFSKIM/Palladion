//! The C interface of `palladion_vector` (`include/palladion_vector.h`), here because a program links one Rust static
//! library, and because text in an SVG is set in this library's faces too. No call unwinds into C.
use std::ffi::c_char;
use std::panic::{AssertUnwindSafe, catch_unwind};
use std::sync::{Arc, LazyLock};

use kurbo::{BezPath, PathEl, Point};
use palladion_vector::shape::{self, FillRule, Join, Op, Region, ShapeError};
use palladion_vector::svg::parts::{Size, parts};
use palladion_vector::svg::pixels::decode_into;
use palladion_vector::svg::{FACES as SVG_FACES, Fonts};
use palladion_vector::trace::{self, Colors, Where};

use crate::ffi::PldTsStr;
use crate::world::FACES;

pub const PLD_VEC_OK: i32 = 0;
pub const PLD_VEC_ERR_INVALID: i32 = 1;
pub const PLD_VEC_ERR_UNREADABLE: i32 = 2;
pub const PLD_VEC_ERR_FAILED: i32 = 3;
pub const PLD_VEC_ERR_INTERNAL: i32 = 4;

pub const PLD_VEC_UNION: u32 = 1;
pub const PLD_VEC_INTERSECTION: u32 = 2;
pub const PLD_VEC_DIFFERENCE: u32 = 3;
pub const PLD_VEC_EXCLUSION: u32 = 4;
pub const PLD_VEC_OUTSET: u32 = 5;
pub const PLD_VEC_ROUND: u32 = 6;

pub const PLD_VEC_LINES_BY_LOOK: u32 = 0;
pub const PLD_VEC_LINES_YES: u32 = 1;
pub const PLD_VEC_LINES_NO: u32 = 2;

pub const PLD_VEC_JOIN_ROUND: u32 = 0;
pub const PLD_VEC_JOIN_BEVEL: u32 = 1;
pub const PLD_VEC_JOIN_MITER: u32 = 2;

#[repr(C)]
pub struct PldVecPath {
    pub verbs: *const u8,
    pub verb_count: usize,
    pub points: *const f64,
    pub point_count: usize,
    pub even_odd: u32,
}

#[repr(C)]
pub struct PldVecShape {
    pub op: u32,
    pub join: u32,
    pub paths: *const PldVecPath,
    pub path_count: usize,
    pub distance: f64,
    pub miter_limit: f64,
    pub radii: *const f64,
    pub radius_count: usize,
}

#[repr(C)]
pub struct PldVecTracePart {
    pub name: *const u8,
    pub name_len: usize,
    pub by_color: u32,
    pub color: [u8; 4],
    pub area: [f64; 4],
}

#[repr(C)]
pub struct PldVecTrace {
    pub picture: *const u8,
    pub picture_len: usize,
    pub labels: *const u8,
    pub labels_len: usize,
    pub lines: u32,
    pub most_colors: u32,
    pub colors: *const u8,
    pub color_count: usize,
    pub ground: *const u8,
    pub crop: *const u32,
    pub tolerance: f64,
    pub parts: *const PldVecTracePart,
    pub part_count: usize,
}

#[repr(C)]
pub struct PldVecBytes {
    pub ptr: *const u8,
    pub len: usize,
}

#[repr(C)]
pub struct PldVecAnswer {
    pub status: i32,
    pub message: PldTsStr,
    pub parts: *const PldVecBytes,
    pub part_count: usize,
}

/// The answer C sees first, then what it points into, which nothing touches again.
#[repr(C)]
struct Held {
    answer: PldVecAnswer,
    message: String,
    parts: Vec<PldVecBytes>,
    bytes: Vec<Vec<u8>>,
}

type Failure = (i32, String);

fn held(made: Result<Vec<Vec<u8>>, Failure>) -> *mut PldVecAnswer {
    let (status, message, bytes) = match made {
        Ok(bytes) => (PLD_VEC_OK, String::new(), bytes),
        // One line, which is how `pld-measure` says it; a panic's has two.
        Err((status, message)) => (status, message.split_whitespace().collect::<Vec<_>>().join(" "), Vec::new()),
    };
    let parts: Vec<PldVecBytes> = bytes.iter().map(|b| PldVecBytes { ptr: b.as_ptr(), len: b.len() }).collect();
    let answer = PldVecAnswer {
        status,
        message: PldTsStr { ptr: message.as_ptr().cast::<c_char>(), len: message.len() },
        parts: parts.as_ptr(),
        part_count: parts.len(),
    };
    Box::into_raw(Box::new(Held { answer, message, parts, bytes })).cast()
}

/// Runs a call; a panic inside it is its answer.
unsafe fn answered(out: *mut *mut PldVecAnswer, call: impl FnOnce() -> Result<Vec<Vec<u8>>, Failure>) -> i32 {
    if out.is_null() {
        return PLD_VEC_ERR_INVALID;
    }
    let made = catch_unwind(AssertUnwindSafe(call)).unwrap_or_else(|fault| {
        let said = fault.downcast_ref::<String>().map(String::as_str).or_else(|| fault.downcast_ref::<&str>().copied());
        Err((PLD_VEC_ERR_INTERNAL, format!("a fault inside the library: {}", said.unwrap_or("it said nothing"))))
    });
    let status = made.as_ref().err().map_or(PLD_VEC_OK, |e| e.0);
    // SAFETY: `out` is non-null and the caller promises it is writable.
    unsafe { *out = held(made) };
    status
}

/// `len` things at `ptr`, none where `len` is 0.
///
/// # Safety
/// The caller promises that `ptr` points to `len` of them for the call.
unsafe fn slice<'a, T>(ptr: *const T, len: usize) -> Result<&'a [T], Failure> {
    match (len, ptr.is_null()) {
        (0, _) => Ok(&[]),
        (_, true) => Err((PLD_VEC_ERR_INVALID, "a null pointer with a count".into())),
        // SAFETY: as the function's.
        _ => Ok(unsafe { std::slice::from_raw_parts(ptr, len) }),
    }
}

/// The faces of both libraries, by their files' names, which is the order a character is looked for in.
static FONTS: LazyLock<Fonts> = LazyLock::new(|| {
    let mut files: Vec<(&str, &'static [u8])> = FACES.iter().map(|f| (f.postscript, f.bytes)).chain(SVG_FACES).collect();
    files.sort_unstable_by_key(|f| f.0);
    Fonts::built_in(files.into_iter().map(|f| f.1))
});

fn le(values: &[f64]) -> Vec<u8> {
    values.iter().flat_map(|v| v.to_le_bytes()).collect()
}

/// # Safety
/// `file` points to `len` bytes that stay valid for the call; `out` is writable.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn pld_vector_import_svg(
    file: *const u8,
    len: usize,
    width: f64,
    height: f64,
    out: *mut *mut PldVecAnswer,
) -> i32 {
    let call = || {
        // SAFETY: the caller's promise.
        let file = unsafe { slice(file, len) }?;
        let size = match (width, height) {
            (0.0, 0.0) => Size::Any,
            (w, 0.0) if w > 0.0 && w.is_finite() => Size::Width(w),
            (0.0, h) if h > 0.0 && h.is_finite() => Size::Height(h),
            _ => return Err((PLD_VEC_ERR_INVALID, format!("a width of {width} and a height of {height}: give one of them, above 0"))),
        };
        let made = parts(file, &FONTS, size).map_err(|e| (PLD_VEC_ERR_UNREADABLE, e.0))?;
        let files = made.files.into_iter().map(Arc::unwrap_or_clone);
        Ok([made.json.into_bytes(), made.verbs, le(&made.points)].into_iter().chain(made.images).chain(files).collect())
    };
    // SAFETY: the caller's promise about `out`.
    unsafe { answered(out, call) }
}

/// # Safety
/// `file` points to `len` bytes and `to` to `room` writable ones, for the call.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn pld_vector_read_picture(
    file: *const u8, len: usize, left: u32, top: u32, width: u32, height: u32, to: *mut u8, room: usize,
) -> i32 {
    if file.is_null() || to.is_null() {
        return PLD_VEC_ERR_INVALID;
    }
    // SAFETY: the caller's promise.
    let (file, to) = unsafe { (std::slice::from_raw_parts(file, len), std::slice::from_raw_parts_mut(to, room)) };
    match catch_unwind(AssertUnwindSafe(|| decode_into(file, [left, top, width, height], to))) {
        Ok(true) => PLD_VEC_OK,
        Ok(false) => PLD_VEC_ERR_UNREADABLE,
        Err(_) => PLD_VEC_ERR_INTERNAL,
    }
}

/// A path from `PathData`'s verbs and points.
fn path(verbs: &[u8], points: &[f64]) -> Result<BezPath, Failure> {
    let bad = |what: String| (PLD_VEC_ERR_INVALID, what);
    let (points, _) = points.as_chunks::<2>();
    let mut points = points.iter().map(|p| Point::new(p[0], p[1]));
    let mut path = BezPath::new();
    for (i, verb) in verbs.iter().enumerate() {
        let mut next = || points.next().ok_or_else(|| bad(format!("verb {i} has too few points")));
        path.push(match verb {
            0 => PathEl::MoveTo(next()?),
            1 => PathEl::LineTo(next()?),
            2 => PathEl::QuadTo(next()?, next()?),
            3 => PathEl::CurveTo(next()?, next()?, next()?),
            4 => PathEl::ClosePath,
            v => return Err(bad(format!("verb {i} is {v}"))),
        });
        if i == 0 && *verb != 0 {
            return Err(bad(ShapeError::NoMove.to_string()));
        }
    }
    match points.next() {
        Some(_) => Err(bad("more points than its verbs take".into())),
        None => Ok(path),
    }
}

fn unmade(e: ShapeError) -> Failure {
    match e {
        // The code goes before the message where it is reported.
        ShapeError::Internal(_) => {
            let said = e.to_string();
            (PLD_VEC_ERR_FAILED, said.strip_prefix("SHAPE_OP_FAILED: ").map_or(said.clone(), String::from))
        }
        _ => (PLD_VEC_ERR_INVALID, e.to_string()),
    }
}

/// # Safety
/// What `request` points to stays valid for the call; `out` is writable.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn pld_vector_shape(request: *const PldVecShape, out: *mut *mut PldVecAnswer) -> i32 {
    let call = || {
        let invalid = |what: String| (PLD_VEC_ERR_INVALID, what);
        if request.is_null() {
            return Err(invalid("no request".into()));
        }
        // SAFETY: the caller's promise, here and below.
        let r = unsafe { &*request };
        let mut regions = Vec::with_capacity(r.path_count);
        for (i, p) in unsafe { slice(r.paths, r.path_count) }?.iter().enumerate() {
            let points = p.point_count.checked_mul(2).ok_or_else(|| invalid("too many points".into()))?;
            let made = path(unsafe { slice(p.verbs, p.verb_count) }?, unsafe { slice(p.points, points) }?);
            let made = made.map_err(|(status, what)| (status, format!("path {i}: {what}")))?;
            let rule = if p.even_odd != 0 { FillRule::EvenOdd } else { FillRule::NonZero };
            regions.push(Region::new(made, rule));
        }
        let one = || match &regions[..] {
            [one] => Ok(one),
            all => Err(invalid(format!("it takes one path, not {}", all.len()))),
        };
        let (mut radii, mut corners) = (Vec::new(), Vec::new());
        let combined = |op| shape::combine(op, &regions).map_err(unmade);
        let made = match r.op {
            PLD_VEC_UNION => combined(Op::Union)?,
            PLD_VEC_INTERSECTION => combined(Op::Intersect)?,
            PLD_VEC_DIFFERENCE => combined(Op::Subtract)?,
            PLD_VEC_EXCLUSION => combined(Op::Xor)?,
            PLD_VEC_OUTSET => {
                let join = match r.join {
                    PLD_VEC_JOIN_ROUND => Join::Round,
                    PLD_VEC_JOIN_BEVEL => Join::Bevel,
                    PLD_VEC_JOIN_MITER => Join::Miter(r.miter_limit),
                    j => return Err(invalid(format!("no join {j}"))),
                };
                shape::offset(one()?, r.distance, join).map_err(unmade)?
            }
            PLD_VEC_ROUND => {
                let solid = shape::combine(Op::Union, std::slice::from_ref(one()?)).map_err(unmade)?;
                let at = shape::corners(&solid);
                let asked = match unsafe { slice(r.radii, r.radius_count) }? {
                    [all] => vec![*all; at.len()],
                    each if each.len() == at.len() => each.to_vec(),
                    each => return Err(invalid(format!("{} radii for a shape of {} corners", each.len(), at.len()))),
                };
                let (made, got) = shape::fillet(&solid, &asked).map_err(unmade)?;
                corners = at.iter().flat_map(|c| [c.at.x, c.at.y]).collect();
                radii = got;
                made
            }
            op => return Err(invalid(format!("no operation {op}"))),
        };
        let (mut verbs, mut points) = (Vec::new(), Vec::new());
        for el in made.path().elements() {
            let (verb, to): (u8, &[Point]) = match el {
                PathEl::MoveTo(p) => (0, &[*p]),
                PathEl::LineTo(p) => (1, &[*p]),
                PathEl::QuadTo(a, p) => (2, &[*a, *p]),
                PathEl::CurveTo(a, b, p) => (3, &[*a, *b, *p]),
                PathEl::ClosePath => (4, &[]),
            };
            verbs.push(verb);
            points.extend(to.iter().flat_map(|p| [p.x, p.y]));
        }
        Ok(vec![verbs, le(&points), le(&radii), le(&corners)])
    };
    // SAFETY: the caller's promise about `out`.
    unsafe { answered(out, call) }
}

/// # Safety
/// What `request` points to stays valid for the call; `out` is writable.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn pld_vector_trace(request: *const PldVecTrace, out: *mut *mut PldVecAnswer) -> i32 {
    let call = || {
        let invalid = |what: &str| (PLD_VEC_ERR_INVALID, what.to_string());
        if request.is_null() {
            return Err(invalid("no request"));
        }
        // SAFETY: the caller's promise, here and below.
        let r = unsafe { &*request };
        let (picture, labels) = unsafe { (slice(r.picture, r.picture_len)?, slice(r.labels, r.labels_len)?) };
        let colors = unsafe { slice(r.colors, r.color_count.checked_mul(3).ok_or_else(|| invalid("too many colours"))?) }?;
        let ground = unsafe { slice(r.ground, if r.ground.is_null() { 0 } else { 3 }) }?;
        let crop = unsafe { slice(r.crop, if r.crop.is_null() { 0 } else { 4 }) }?;
        let mut parts = Vec::with_capacity(r.part_count);
        for p in unsafe { slice(r.parts, r.part_count) }? {
            let name = str::from_utf8(unsafe { slice(p.name, p.name_len) }?).map_err(|_| invalid("a part's name is no text"))?;
            let at = if p.by_color != 0 { Where::Color([p.color[0], p.color[1], p.color[2]]) } else { Where::Box(p.area) };
            parts.push((name.to_string(), at));
        }
        if !(r.tolerance > 0.0 && r.tolerance.is_finite()) {
            return Err(invalid(&format!("a tolerance of {}: it is some pixels, above 0", r.tolerance)));
        }
        let options = trace::Options {
            colors: match (colors.as_chunks::<3>().0, r.most_colors) {
                ([], 0) => Colors::Auto,
                ([], n) => Colors::Most(n as usize),
                (these, _) => Colors::These(these.to_vec()),
            },
            lines: match r.lines {
                PLD_VEC_LINES_BY_LOOK => None,
                PLD_VEC_LINES_YES => Some(true),
                PLD_VEC_LINES_NO => Some(false),
                n => return Err(invalid(&format!("no way {n} to take lines"))),
            },
            tolerance: r.tolerance,
            ground: ground.try_into().ok(),
            crop: crop.try_into().ok(),
            parts,
            labels: (!labels.is_empty()).then_some(labels),
        };
        let svg = trace::trace(picture, &options).map_err(|e| (PLD_VEC_ERR_UNREADABLE, e))?;
        Ok(vec![svg.into_bytes()])
    };
    // SAFETY: the caller's promise about `out`.
    unsafe { answered(out, call) }
}

/// # Safety
/// `answer` came from a call here and is not used afterwards. Null is ignored.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn pld_vector_free(answer: *mut PldVecAnswer) {
    if !answer.is_null() {
        // SAFETY: the answer is the first field of a `Held` (repr(C)), so this is its Box.
        drop(unsafe { Box::from_raw(answer.cast::<Held>()) });
    }
}
