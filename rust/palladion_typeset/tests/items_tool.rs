//! The typeset tool's `items` mode reports each item's ink box as the library measured it.
use std::io::Write;
use std::process::{Command, Stdio};

mod common;
use common::corpus_tool;

use palladion_typeset::{Output, Request, TextRequest, typeset_batch};
use serde_json::Value;

/// One `items` reply per JSON line written to the tool.
fn tool(lines: &[Value]) -> Vec<Value> {
    let mut child = Command::new(corpus_tool())
        .arg("items")
        .stdin(Stdio::piped())
        .stdout(Stdio::piped())
        .spawn()
        .unwrap();
    let mut stdin = child.stdin.take().unwrap();
    for l in lines {
        writeln!(stdin, "{l}").unwrap();
    }
    drop(stdin);
    let out = child.wait_with_output().unwrap();
    assert!(out.status.success());
    String::from_utf8(out.stdout).unwrap().lines().map(|l| serde_json::from_str(l).unwrap()).collect()
}

#[test]
fn the_items_mode_prints_the_librarys_own_ink_box_for_each_item() {
    let tex = r"\frac{a^2}{\sqrt{b}} + \left( \begin{matrix} a \\ b \\ c \\ d \\ e \end{matrix} \right)";
    let text = "Ink, at a slant: Wy";
    let replies = tool(&[
        serde_json::json!({"id": 0, "tex": tex}),
        serde_json::json!({"id": 1, "text": text, "family": "", "weight": 0, "italic": true}),
    ]);
    let requests = [
        Request::Math(tex),
        Request::Text(TextRequest { text, family: None, weight: 0, italic: true, wrap: None, line_gap: None }),
    ];
    let mut compared = 0;
    for (reply, request) in replies.iter().zip(requests) {
        assert_eq!(reply["status"], "ok", "{reply}");
        let b = typeset_batch(&[request]);
        let Ok(Output::Content(c)) = &b.results[0] else { panic!("not content") };
        let all = reply["all_items"].as_array().unwrap();
        assert_eq!(all.len(), c.items.len());
        for (printed, item) in all.iter().zip(&c.items) {
            if item.ink[0].is_nan() {
                assert!(printed["ink"].is_null(), "{printed}");
            } else {
                // the library's f32 values, exactly (not a box recomputed from the rounded
                // transform); serde_json's default parse is within an f64 ulp, so compare as f32
                let ink: Vec<f32> = printed["ink"].as_array().unwrap().iter().map(|v| v.as_f64().unwrap() as f32).collect();
                assert_eq!(ink, item.ink.to_vec(), "{printed}");
                compared += 1;
            }
        }
        // `items` is the inked subset of `all_items`, in order
        let inked: Vec<&Value> = all.iter().filter(|i| !i["ink"].is_null()).collect();
        assert_eq!(reply["items"].as_array().unwrap().iter().collect::<Vec<_>>(), inked);
    }
    assert!(compared > 10, "{compared}");
}
