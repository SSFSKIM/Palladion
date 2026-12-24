//! Layout styles as CSS declarations, `display: grid; gap: 1.6em 0.8em`, parsed into
//! taffy's style. Lengths are in em (the base size, 10 pt); `px` and `pt` are refused so
//! that one unit means one thing. Values are parsed by taffy's own CSS parsers.
use std::str::FromStr;

use taffy::prelude::*;
use taffy::style::{
    AlignContent, AlignItems, AlignSelf, Dimension, Display, FlexDirection, FlexWrap, GridAutoFlow,
    GridAutoTracks, GridPlacement, GridTemplateArea, GridTemplateAreas, GridTemplateComponent,
    GridTemplateTracks, JustifyContent, LengthPercentage, LengthPercentageAuto, Position,
};

pub(crate) type TaffyStyle = taffy::Style;

/// Split `a: b; c: d` into declarations, honouring quoted strings.
pub(crate) fn declarations(css: &str) -> Result<Vec<(String, String)>, String> {
    let mut out = Vec::new();
    let mut cur = String::new();
    let mut quote: Option<char> = None;
    let mut push = |cur: &mut String| -> Result<(), String> {
        let decl = cur.trim();
        if !decl.is_empty() {
            let (name, value) = decl.split_once(':').ok_or_else(|| format!("declaration {decl:?} has no ':'"))?;
            out.push((name.trim().to_ascii_lowercase(), value.trim().to_string()));
        }
        cur.clear();
        Ok(())
    };
    for c in css.chars() {
        match (quote, c) {
            (Some(q), c) if c == q => {
                quote = None;
                cur.push(c);
            }
            (Some(_), c) => cur.push(c),
            (None, '"' | '\'') => {
                quote = Some(c);
                cur.push(c);
            }
            (None, ';') => push(&mut cur)?,
            (None, c) => cur.push(c),
        }
    }
    if quote.is_some() {
        return Err("unterminated string".into());
    }
    push(&mut cur)?;
    Ok(out)
}

/// Properties whose values are lengths (or track sizes), where CSS reads a unitless 0 as
/// a length; elsewhere a bare number is an index or a factor and stays one.
const LENGTH_PROPERTIES: &[&str] = &[
    "inset", "top", "right", "bottom", "left", "width", "height", "min-width", "min-height", "max-width",
    "max-height", "margin", "padding", "gap", "row-gap", "column-gap", "flex-basis", "grid-template-rows",
    "grid-template-columns", "grid-auto-rows", "grid-auto-columns",
];

/// Rewrite em lengths as taffy's abstract unit, refusing other absolute units; a percentage
/// stays one. With `lengths`, a unitless 0 is the length 0.
fn em_units(value: &str, lengths: bool) -> Result<String, String> {
    let b = value.as_bytes();
    let mut out = String::with_capacity(value.len());
    let mut i = 0;
    while i < b.len() {
        let c = b[i] as char;
        let digit_at = |j: usize| {
            b.get(j).is_some_and(u8::is_ascii_digit) || (b.get(j) == Some(&b'.') && b.get(j + 1).is_some_and(u8::is_ascii_digit))
        };
        // A sign belongs to the number after it unless it continues an identifier (`span-2`).
        let ident = |j: usize| b[j].is_ascii_alphanumeric() || b[j] == b'_' || b[j] == b'-';
        let in_word = i > 0 && ident(i - 1);
        let signed = (c == '-' || c == '+') && digit_at(i + 1);
        if (digit_at(i) || signed) && !in_word {
            let s = i;
            if signed {
                i += 1;
            }
            while i < b.len() && (b[i].is_ascii_digit() || b[i] == b'.') {
                i += 1;
            }
            let u = i;
            if b.get(i) == Some(&b'%') {
                i += 1;
            } else {
                while i < b.len() && b[i].is_ascii_alphabetic() {
                    i += 1;
                }
            }
            let unit = &value[u..i];
            out.push_str(&value[s..u]);
            let zero = value[s..u].bytes().all(|d| matches!(d, b'0' | b'.' | b'-' | b'+'));
            match unit {
                "em" => out.push_str("px"),
                "" if lengths && zero => out.push_str("px"),
                "" | "fr" | "%" => out.push_str(unit),
                _ => return Err(format!("unit {unit:?} in {value:?}: lengths are in em")),
            }
        } else {
            out.push(c);
            i += 1;
        }
    }
    Ok(out)
}

fn parse<T: FromStr>(name: &str, value: &str) -> Result<T, String>
where
    T::Err: std::fmt::Display,
{
    T::from_str(value).map_err(|e| format!("{name}: {value:?}: {e}"))
}

/// One to four values, CSS's top/right/bottom/left shorthand order.
fn sides<T: FromStr + Copy>(name: &str, value: &str) -> Result<Rect<T>, String>
where
    T::Err: std::fmt::Display,
{
    let v = value.split_whitespace().map(|p| parse::<T>(name, p)).collect::<Result<Vec<_>, _>>()?;
    let (t, r, b, l) = match v.as_slice() {
        [a] => (*a, *a, *a, *a),
        [a, b] => (*a, *b, *a, *b),
        [a, b, c] => (*a, *b, *c, *b),
        [a, b, c, d] => (*a, *b, *c, *d),
        _ => return Err(format!("{name}: {value:?} needs one to four values")),
    };
    Ok(Rect { top: t, right: r, bottom: b, left: l })
}

fn line(name: &str, value: &str) -> Result<Line<GridPlacement>, String> {
    let (s, e) = match value.split_once('/') {
        Some((s, e)) => (s.trim(), Some(e.trim())),
        None => (value.trim(), None),
    };
    let start = parse::<GridPlacement>(name, s)?;
    let end = match e {
        Some(e) => parse::<GridPlacement>(name, e)?,
        None => GridPlacement::Auto,
    };
    Ok(Line { start, end })
}

/// `"title title" "eq note"` into named areas.
fn areas(value: &str) -> Result<GridTemplateAreas<String>, String> {
    let rows: Vec<Vec<String>> = value
        .split(['"', '\''])
        .enumerate()
        .filter(|(i, _)| i % 2 == 1)
        .map(|(_, row)| row.split_whitespace().map(str::to_string).collect())
        .collect();
    let columns = rows.first().map_or(0, Vec::len);
    if rows.is_empty() || rows.iter().any(|r| r.len() != columns || r.is_empty()) {
        return Err(format!("grid-template-areas: {value:?} needs rows of equal, non-zero length"));
    }
    let mut found: Vec<(String, usize, usize, usize, usize)> = Vec::new();
    for (r, row) in rows.iter().enumerate() {
        for (c, name) in row.iter().enumerate() {
            if name == "." {
                continue;
            }
            match found.iter_mut().find(|a| &a.0 == name) {
                Some(a) => {
                    a.1 = a.1.min(r);
                    a.2 = a.2.max(r + 1);
                    a.3 = a.3.min(c);
                    a.4 = a.4.max(c + 1);
                }
                None => found.push((name.clone(), r, r + 1, c, c + 1)),
            }
        }
    }
    for (name, r0, r1, c0, c1) in &found {
        let filled = (*r0..*r1).all(|r| (*c0..*c1).all(|c| &rows[r][c] == name));
        if !filled {
            return Err(format!("grid-template-areas: area {name:?} is not a rectangle"));
        }
    }
    Ok(GridTemplateAreas {
        areas: found
            .into_iter()
            .map(|(name, r0, r1, c0, c1)| GridTemplateArea {
                name,
                row_start: r0 as u16 + 1,
                row_end: r1 as u16 + 1,
                column_start: c0 as u16 + 1,
                column_end: c1 as u16 + 1,
            })
            .collect(),
        row_count: rows.len() as u16,
        column_count: columns as u16,
    })
}

/// Parse a declaration list into a taffy style.
pub(crate) fn style(css: &str) -> Result<TaffyStyle, String> {
    let mut s = TaffyStyle::default();
    for (name, raw) in declarations(css)? {
        let n = name.as_str();
        let v = if n == "grid-template-areas" || n == "grid-area" {
            raw.clone()
        } else {
            em_units(&raw, LENGTH_PROPERTIES.contains(&n))?
        };
        let v = v.as_str();
        match n {
            "display" => s.display = parse::<Display>(n, v)?,
            "position" => s.position = parse::<Position>(n, v)?,
            "inset" => s.inset = sides::<LengthPercentageAuto>(n, v)?,
            "top" => s.inset.top = parse(n, v)?,
            "right" => s.inset.right = parse(n, v)?,
            "bottom" => s.inset.bottom = parse(n, v)?,
            "left" => s.inset.left = parse(n, v)?,
            "width" => s.size.width = parse::<Dimension>(n, v)?,
            "height" => s.size.height = parse::<Dimension>(n, v)?,
            "min-width" => s.min_size.width = parse(n, v)?,
            "min-height" => s.min_size.height = parse(n, v)?,
            "max-width" => s.max_size.width = parse(n, v)?,
            "max-height" => s.max_size.height = parse(n, v)?,
            "aspect-ratio" => s.aspect_ratio = Some(parse::<f32>(n, v)?),
            "margin" => s.margin = sides::<LengthPercentageAuto>(n, v)?,
            "padding" => s.padding = sides::<LengthPercentage>(n, v)?,
            "gap" => {
                let parts: Vec<&str> = v.split_whitespace().collect();
                let (row, column) = match parts.as_slice() {
                    [a] => (*a, *a),
                    [a, b] => (*a, *b),
                    _ => return Err(format!("gap: {raw:?} needs one or two values")),
                };
                s.gap = Size { width: parse(n, column)?, height: parse(n, row)? };
            }
            "row-gap" => s.gap.height = parse(n, v)?,
            "column-gap" => s.gap.width = parse(n, v)?,
            "flex-direction" => s.flex_direction = parse::<FlexDirection>(n, v)?,
            "flex-wrap" => s.flex_wrap = parse::<FlexWrap>(n, v)?,
            "flex-grow" => s.flex_grow = parse::<f32>(n, v)?,
            "flex-shrink" => s.flex_shrink = parse::<f32>(n, v)?,
            "flex-basis" => s.flex_basis = parse::<Dimension>(n, v)?,
            "align-items" => s.align_items = parse::<AlignItems>(n, v)?,
            "align-self" => s.align_self = Some(parse::<AlignSelf>(n, v)?),
            "align-content" => s.align_content = parse::<AlignContent>(n, v)?,
            "justify-content" => s.justify_content = parse::<JustifyContent>(n, v)?,
            "justify-items" => s.justify_items = parse::<AlignItems>(n, v)?,
            "justify-self" => s.justify_self = Some(parse::<AlignSelf>(n, v)?),
            "grid-template-columns" => {
                let t = parse::<GridTemplateTracks<String, GridTemplateComponent<String>>>(n, v)?;
                s.grid_template_columns = t.tracks;
                s.grid_template_column_names = t.line_names;
            }
            "grid-template-rows" => {
                let t = parse::<GridTemplateTracks<String, GridTemplateComponent<String>>>(n, v)?;
                s.grid_template_rows = t.tracks;
                s.grid_template_row_names = t.line_names;
            }
            "grid-template-areas" => s.grid_template_areas = Some(areas(v)?),
            "grid-auto-flow" => s.grid_auto_flow = parse::<GridAutoFlow>(n, v)?,
            "grid-auto-rows" => s.grid_auto_rows = parse::<GridAutoTracks>(n, v)?.0,
            "grid-auto-columns" => s.grid_auto_columns = parse::<GridAutoTracks>(n, v)?.0,
            "grid-row" => s.grid_row = line(n, v)?,
            "grid-column" => s.grid_column = line(n, v)?,
            "grid-area" => {
                let area = v.trim();
                if area.is_empty() || !area.chars().all(|c| c.is_alphanumeric() || c == '-' || c == '_') {
                    return Err(format!("grid-area: {raw:?} is not an area name"));
                }
                let l = Line {
                    start: GridPlacement::NamedLine(area.to_string(), 0),
                    end: GridPlacement::NamedLine(area.to_string(), 0),
                };
                s.grid_row = l.clone();
                s.grid_column = l;
            }
            _ => return Err(format!("unsupported property {name:?}")),
        }
    }
    Ok(s)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn lengths_are_em() {
        let s = style("width: 48em; padding: 0.5em 1em; gap: 0.8em 1.2em").unwrap();
        assert_eq!(s.size.width, Dimension::length(48.0));
        assert_eq!(s.padding.top, LengthPercentage::length(0.5));
        assert_eq!(s.padding.right, LengthPercentage::length(1.0));
        assert_eq!(s.gap.height, LengthPercentage::length(0.8));
        assert_eq!(s.gap.width, LengthPercentage::length(1.2));
        assert!(style("width: 10px").is_err());
        assert!(style("width: 10pt").is_err());
        assert!(style("width: 50%").is_ok());
    }

    #[test]
    fn signed_lengths_are_em_too() {
        let s = style("margin: -0.5em +1em; top: -2em").unwrap();
        assert_eq!(s.margin.top, LengthPercentageAuto::length(-0.5));
        assert_eq!(s.margin.right, LengthPercentageAuto::length(1.0));
        assert_eq!(s.inset.top, LengthPercentageAuto::length(-2.0));
        assert!(style("margin: -10px").is_err());
        assert!(style("margin: -3pt").is_err());
        // a hyphen inside an identifier is not a sign
        assert!(style("grid-row: span 2").is_ok());
    }

    #[test]
    fn grid_areas() {
        let s = style("display: grid; grid-template-areas: \"title title\" \"eq note\" \"eq caption\"; grid-template-columns: auto 1fr").unwrap();
        let a = s.grid_template_areas.unwrap();
        assert_eq!((a.row_count, a.column_count), (3, 2));
        let eq = a.areas.iter().find(|x| x.name == "eq").unwrap();
        assert_eq!((eq.row_start, eq.row_end, eq.column_start, eq.column_end), (2, 4, 1, 2));
        assert_eq!(s.grid_template_columns.len(), 2);
        assert!(style("grid-template-areas: \"a b\" \"b a\"").is_err());
    }

    #[test]
    fn rejects_unknown_and_malformed() {
        assert!(style("colour: red").is_err());
        assert!(style("width").is_err());
        assert!(style("grid-template-areas: \"a").is_err());
        assert!(style("").is_ok());
    }
}
