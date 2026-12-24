//! Tables of the package schema as FlatBuffers, by the names `cpp/ir/schema` gives them. The schema's text is read
//! for where a field lies and what it holds, so a change there reaches this crate by itself or stops its tests.
use std::collections::HashMap;
use std::sync::LazyLock;

/// What a field holds. An enum's value goes by its name.
#[derive(Clone, PartialEq, Debug)]
pub enum Val {
    Bool(bool),
    U32(u32),
    I32(i32),
    I64(i64),
    U64(u64),
    F64(f64),
    Enum(&'static str),
    Text(String),
    /// A struct that is so many doubles.
    Doubles(Vec<f64>),
    /// A `ResourceRef`.
    Resource(u32),
    /// A `Rational`.
    Rational(i64, i64),
    /// A `Hash256` that the build fills in.
    NoHash,
    Bytes(Vec<u8>),
    F64s(Vec<f64>),
    F32s(Vec<f32>),
    Table(Table),
    Tables(Vec<Table>),
    /// The member of a union that its table's name says.
    Union(Table),
}

#[derive(Clone, PartialEq, Debug)]
pub struct Table {
    pub name: &'static str,
    pub fields: Vec<(&'static str, Val)>,
}

impl Table {
    pub fn new(name: &'static str, fields: impl IntoIterator<Item = (&'static str, Val)>) -> Table {
        Table { name, fields: fields.into_iter().collect() }
    }
}

struct Schema {
    /// Of a table: each field's id and type.
    tables: HashMap<&'static str, HashMap<&'static str, (usize, &'static str)>>,
    /// Of an enum: each name's number, and the size of one. A union is an enum whose first member is 1.
    enums: HashMap<&'static str, (usize, HashMap<&'static str, u64>)>,
    version: u32,
}

/// The structs that [`Val`] holds, as they are laid out here.
const STRUCTS: [&str; 6] = [
    "struct Hash256 { bytes:[ubyte:32]; }",
    "struct Rational { num:long; den:long; }",
    "struct Vec2 { x:double; y:double; }",
    "struct Vec3 { x:double; y:double; z:double; }",
    "struct Affine2d { m:[double:6]; }",
    "struct ResourceRef { index:uint; }",
];

static SCHEMA: LazyLock<Schema> = LazyLock::new(|| {
    const COMMON: &str = include_str!("../../../../cpp/ir/schema/common.fbs");
    STRUCTS.iter().for_each(|s| assert!(COMMON.contains(s), "the schema says otherwise: {s}"));
    let mut s = Schema { tables: HashMap::new(), enums: HashMap::new(), version: 0 };
    s.read(COMMON);
    s.read(include_str!("../../../../cpp/ir/schema/resources.fbs"));
    s.read(include_str!("../../../../cpp/ir/schema/package.fbs"));
    let version = include_str!("../../../../cpp/ir/schema/version.toml");
    let line = version.lines().find_map(|l| l.strip_prefix("version = ")).expect("a version");
    s.version = line.trim().parse().expect("a number");
    s
});

/// The schema's version (`ScenePackage.schema_version`).
pub fn version() -> u32 {
    SCHEMA.version
}

/// The number of an enum's value.
pub fn number(of: &str, name: &str) -> u64 {
    let (_, values) = SCHEMA.enums.get(of).unwrap_or_else(|| panic!("the schema has no enum {of}"));
    *values.get(name).unwrap_or_else(|| panic!("{of} has no {name}"))
}

impl Schema {
    fn read(&mut self, text: &'static str) {
        let mut open: Option<(&str, &str, usize, String)> = None;
        for line in text.lines().map(|l| l.split_once("//").map_or(l, |(code, _)| code)) {
            let mut rest = line;
            if open.is_none() {
                let mut words = line.split_whitespace();
                let (Some(what @ ("table" | "enum" | "union")), Some(name)) = (words.next(), words.next()) else { continue };
                let (head, body) = line.split_once('{').unwrap_or_else(|| panic!("{name} opens on another line"));
                let size = match (what, head.split_once(':').map(|(_, of)| of.trim())) {
                    ("enum", Some("ushort")) => 2,
                    ("enum", Some("ubyte")) | ("table" | "union", None) => 1,
                    _ => panic!("{head}: of no size known here"),
                };
                open = Some((what, name, size, String::new()));
                rest = body;
            }
            let (code, ends) = rest.split_once('}').map_or((rest, false), |(code, _)| (code, true));
            open.as_mut().expect("one is open").3.extend([code, " "]);
            if ends {
                let (what, name, size, body) = open.take().expect("one is open");
                // The names are cut from it.
                let body: &'static str = String::leak(body);
                if what == "table" {
                    self.tables.insert(name, fields(body));
                } else {
                    self.enums.insert(name, (size, values(body, what == "union")));
                }
            }
        }
    }
}

fn fields(body: &'static str) -> HashMap<&'static str, (usize, &'static str)> {
    let one = |field: &'static str| {
        let (name, rest) = field.split_once(':')?;
        let end = rest.find(['=', '(', ' ']).unwrap_or(rest.len());
        let id = rest.split_once("id:")?.1.trim_start();
        let digits = id.find(|c: char| !c.is_ascii_digit()).unwrap_or(id.len());
        Some((name.trim(), (id[..digits].parse().ok()?, rest[..end].trim())))
    };
    body.split(';').filter(|f| !f.trim().is_empty()).map(|f| one(f).unwrap_or_else(|| panic!("a field: {f}"))).collect()
}

fn values(body: &'static str, union: bool) -> HashMap<&'static str, u64> {
    let names = body.split(',').map(str::trim).filter(|n| !n.is_empty());
    let mut next = u64::from(union);
    let one = |v: &'static str| {
        let (name, n) = v.split_once('=').map_or((v, next), |(v, n)| (v.trim(), n.trim().parse().expect("a number")));
        next = n + 1;
        (name, n)
    };
    names.map(one).collect()
}

/// A finished buffer whose root is `table`, with the package's identifier if it has one.
pub fn finish(table: &Table, identifier: Option<&[u8; 4]>) -> Vec<u8> {
    let mut out = Out { bytes: vec![0; 4], shapes: HashMap::new() };
    out.bytes.extend(identifier.into_iter().flatten());
    let at = out.table(table);
    out.point(0, at);
    // A buffer's size is a multiple of its largest alignment.
    out.align(8, 0);
    out.bytes
}

/// Written from the front: a table before what it refers to.
struct Out {
    bytes: Vec<u8>,
    /// Vtables already written.
    shapes: HashMap<Vec<u16>, usize>,
}

impl Out {
    /// Fills up until `more` bytes further is a multiple of `to`.
    fn align(&mut self, to: usize, more: usize) {
        while (self.bytes.len() + more) % to != 0 {
            self.bytes.push(0);
        }
    }

    fn put(&mut self, at: usize, bytes: &[u8]) {
        self.bytes[at..at + bytes.len()].copy_from_slice(bytes);
    }

    fn point(&mut self, from: usize, to: usize) {
        let by = u32::try_from(to - from).expect("a package under 4 GB");
        self.put(from, &by.to_le_bytes());
    }

    fn count(&mut self, n: usize) {
        self.bytes.extend(u32::try_from(n).expect("a vector under 4 GB").to_le_bytes());
    }

    fn table(&mut self, t: &Table) -> usize {
        let known = SCHEMA.tables.get(t.name).unwrap_or_else(|| panic!("the schema has no table {}", t.name));
        // Each field's id, its bytes in the table and their alignment, and what it refers to.
        let mut inline: Vec<(usize, Vec<u8>, usize, Option<&Val>)> = Vec::new();
        for (name, val) in &t.fields {
            let &(id, kind) = known.get(name).unwrap_or_else(|| panic!("{} has no field {name}", t.name));
            let plain = |b: &[u8]| (b.to_vec(), b.len());
            let there = (vec![0; 4], 4);
            let (right, (bytes, align)) = match val {
                Val::Bool(v) => (kind == "bool", plain(&[u8::from(*v)])),
                Val::U32(v) => (kind == "uint", plain(&v.to_le_bytes())),
                Val::I32(v) => (kind == "int", plain(&v.to_le_bytes())),
                Val::I64(v) => (kind == "long", plain(&v.to_le_bytes())),
                Val::U64(v) => (kind == "ulong", plain(&v.to_le_bytes())),
                Val::F64(v) => (kind == "double", plain(&v.to_le_bytes())),
                Val::Enum(v) => {
                    let size = SCHEMA.enums.get(kind).map_or(0, |e| e.0);
                    (size > 0, plain(&number(kind, v).to_le_bytes()[..size]))
                }
                Val::Doubles(v) => {
                    let bytes = v.iter().flat_map(|v| v.to_le_bytes()).collect();
                    (matches!((kind, v.len()), ("Vec2", 2) | ("Vec3", 3) | ("Affine2d", 6)), (bytes, 8))
                }
                Val::Resource(v) => (kind == "ResourceRef", plain(&v.to_le_bytes())),
                Val::Rational(num, den) => (kind == "Rational", ([num.to_le_bytes(), den.to_le_bytes()].concat(), 8)),
                Val::NoHash => (kind == "Hash256", (vec![0; 32], 1)),
                Val::Text(_) => (kind == "string", there),
                Val::Bytes(_) => (kind == "[ubyte]", there),
                Val::F64s(_) => (kind == "[double]", there),
                Val::F32s(_) => (kind == "[float]", there),
                Val::Table(of) => (kind == of.name, there),
                Val::Tables(of) => (of.iter().all(|t| kind.trim_matches(['[', ']']) == t.name), there),
                Val::Union(member) => {
                    // Which member it is, is the field before it.
                    inline.push((id - 1, vec![number(kind, member.name) as u8], 1, None));
                    (true, there)
                }
            };
            assert!(right, "{}.{name} is {kind}, not {val:?}", t.name);
            let to = matches!(val, Val::Text(_) | Val::Bytes(_) | Val::F64s(_) | Val::F32s(_) | Val::Table(_) | Val::Tables(_) | Val::Union(_));
            inline.push((id, bytes, align, to.then_some(val)));
        }
        inline.sort_by_key(|(id, _, align, _)| (std::cmp::Reverse(*align), *id));

        let ids = inline.iter().map(|f| f.0 + 1).max().unwrap_or(0);
        let mut shape = vec![0u16; 2 + ids];
        let mut end = 4;
        for (id, bytes, align, _) in &inline {
            end = usize::next_multiple_of(end, *align);
            assert!(shape[2 + id] == 0, "{}: a field given twice", t.name);
            shape[2 + id] = end as u16;
            end += bytes.len();
        }
        (shape[0], shape[1]) = (2 * shape.len() as u16, end as u16);
        self.align(2, 0);
        let here = self.bytes.len();
        let vtable = *self.shapes.entry(shape.clone()).or_insert(here);
        if vtable == here {
            self.bytes.extend(shape.iter().flat_map(|v| v.to_le_bytes()));
        }
        self.align(8, 0);
        let at = self.bytes.len();
        self.bytes.resize(at + end, 0);
        self.put(at, &i32::try_from(at - vtable).expect("a package under 2 GB").to_le_bytes());
        for (id, bytes, _, _) in &inline {
            self.put(at + usize::from(shape[2 + id]), bytes);
        }
        for (id, _, _, val) in &inline {
            if let Some(val) = val {
                let to = self.value(val);
                self.point(at + usize::from(shape[2 + id]), to);
            }
        }
        at
    }

    fn value(&mut self, val: &Val) -> usize {
        let start = |out: &mut Self, align: usize, n: usize| {
            out.align(align.max(4), 4);
            out.count(n);
            out.bytes.len() - 4
        };
        match val {
            Val::Text(v) => {
                let at = start(self, 1, v.len());
                self.bytes.extend(v.as_bytes());
                self.bytes.push(0);
                at
            }
            Val::Bytes(v) => {
                let at = start(self, 1, v.len());
                self.bytes.extend(v);
                at
            }
            Val::F64s(v) => {
                let at = start(self, 8, v.len());
                self.bytes.extend(v.iter().flat_map(|v| v.to_le_bytes()));
                at
            }
            Val::F32s(v) => {
                let at = start(self, 4, v.len());
                self.bytes.extend(v.iter().flat_map(|v| v.to_le_bytes()));
                at
            }
            Val::Tables(v) => {
                let at = start(self, 4, v.len());
                self.bytes.resize(at + 4 + 4 * v.len(), 0);
                for (i, t) in v.iter().enumerate() {
                    let to = self.table(t);
                    self.point(at + 4 + 4 * i, to);
                }
                at
            }
            Val::Table(t) | Val::Union(t) => self.table(t),
            _ => unreachable!("it lies in its table"),
        }
    }
}

/// A `.pldn` file before its build (`cpp/ir/include/palladion/ir/container.h`): the package's table and its
/// resources, without a hash.
pub fn container(package: &[u8], resources: &[Vec<u8>]) -> Vec<u8> {
    const HEADER: usize = 128;
    const ENTRY: usize = 48;
    const ALIGN: usize = 64;
    let ir = (HEADER + ENTRY * resources.len()).next_multiple_of(ALIGN);
    let mut out = vec![0; ir];
    out.extend(package);
    for (i, r) in resources.iter().enumerate() {
        out.resize(out.len().next_multiple_of(ALIGN), 0);
        let entry = [out.len() as u64, r.len() as u64].map(u64::to_le_bytes).concat();
        out[HEADER + ENTRY * i + 32..][..16].copy_from_slice(&entry);
        out.extend(r);
    }
    out[..4].copy_from_slice(b"PLDN");
    let words = [1, 0, resources.len() as u32].map(u32::to_le_bytes).concat();
    out[4..16].copy_from_slice(&words);
    let longs = [ir, package.len(), HEADER, out.len()].map(|v| (v as u64).to_le_bytes()).concat();
    out[16..48].copy_from_slice(&longs);
    out
}
