"""The author's call at a refusal's site, as source text, so a remedy names the author's own
form: the call to an animation written on the site's line, with one argument rewritten."""

from __future__ import annotations

import ast
import linecache


def call_with(site, what: str, index: int, keyword: str, rewrite) -> tuple[str | None, str | None, str | None]:
    """`(written, form, arg)` for the call to `what` the author wrote at `site` (file,
    line): the call as written, the call with its argument at `index` (or keyword
    `keyword`) replaced by `rewrite(argument)` (an `ast` expression), and that argument, as
    source text (`ast.unparse`'s spelling). `written` and `form` are None where the line
    holds not one distinct such call Python can read (a file it does not hold, a call
    through `*args` or `**kwargs`, calls on the line that differ); `arg` is given wherever
    every such call on the line passes the same one."""
    found = _calls(site, what)
    if found is None:
        return None, None, None
    calls, args = set(), set()
    for call in found:
        given, kws = list(call.args), list(call.keywords)
        if any(isinstance(a, ast.Starred) for a in given) or any(k.arg is None for k in kws):
            return None, None, None
        if index < len(given):
            arg, given[index] = given[index], rewrite(given[index])
        else:
            hit = next((k for k in kws if k.arg == keyword), None)
            if hit is None:
                return None, None, None
            arg = hit.value
            kws = [ast.keyword(arg=k.arg, value=rewrite(k.value)) if k is hit else k for k in kws]
        args.add(ast.unparse(arg))
        calls.add((ast.unparse(call), ast.unparse(ast.Call(func=call.func, args=given, keywords=kws))))
    written, form = calls.pop() if len(calls) == 1 else (None, None)
    return written, form, args.pop() if len(args) == 1 else None


def copied(node) -> ast.expr:
    """`node.copy()`, as an `ast` expression."""
    return ast.Call(func=ast.Attribute(value=node, attr="copy", ctx=ast.Load()), args=[], keywords=[])


def copied_text(arg: str) -> str:
    """`arg.copy()` for the source text `arg`, parenthesised where its precedence needs it."""
    return ast.unparse(copied(ast.parse(arg, mode="eval").body))


def call_text(site, what: str) -> str | None:
    """The one call to `what` the author wrote at `site` (file, line), as source text
    (`ast.unparse`'s spelling, as `call_with` gives it); None where the line holds not one
    distinct such call Python can read."""
    texts = {ast.unparse(c) for c in _calls(site, what) or ()}
    return texts.pop() if len(texts) == 1 else None


def receiver(site, what: str) -> str | None:
    """The object whose method `what` the author called at `site`, as `gone` in
    `gone.add_updater(...)`; None where the line holds not one such call on a named object."""
    found = {ast.unparse(c.func.value) for c in _calls(site, what) or () if isinstance(c.func, ast.Attribute)
             and isinstance(c.func.value, (ast.Name, ast.Attribute, ast.Subscript))}
    return found.pop() if len(found) == 1 else None


def animated_text(site) -> str | None:
    """What the author wrote before `.animate` at `site` (file, line), as source text; None
    where the line holds not one distinct such chain Python can read."""
    text = "".join(linecache.getlines(site[0])) if site and site[1] > 0 else ""
    try:
        tree = ast.parse(text)
    except (SyntaxError, ValueError):
        return None
    texts = {ast.unparse(x.value) for x in ast.walk(tree) if isinstance(x, ast.Attribute) and x.attr == "animate"
             and x.lineno <= site[1] <= (x.end_lineno or x.lineno)}
    return texts.pop() if len(texts) == 1 else None


def _calls(site, what: str) -> list | None:
    """The calls to `what` written on `site`'s line (a call over several lines holding it
    included); None where Python holds no source for the file."""
    text = "".join(linecache.getlines(site[0])) if site and site[1] > 0 else ""
    try:
        tree = ast.parse(text)
    except (SyntaxError, ValueError):
        return None
    out = []
    for call in ast.walk(tree):
        if not isinstance(call, ast.Call) or not call.lineno <= site[1] <= (call.end_lineno or call.lineno):
            continue
        f = call.func
        if (f.id if isinstance(f, ast.Name) else getattr(f, "attr", None)) == what:
            out.append(call)
    return out
