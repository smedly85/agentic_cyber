"""Rust adapter (src/incontainer/rs_lang.py): inventory plumbing, locate, splice and checks.

`rs-items` is replaced by a small item scanner that emits rows shaped like
rs_items.rs output (path, verbose, lo/hi/body_lo, fn_sig, generics, ...), so no
Rust toolchain is needed.
"""

from __future__ import annotations

import json
import re
import shutil
import subprocess
from pathlib import Path

import pytest

from src.incontainer import rs_lang

FIXTURES = Path(__file__).resolve().parents[1] / "fixtures"
ALLOW_ALL = {"allow_new_helpers": True, "allow_new_includes": True, "allow_new_globals_types": True}

# ---------------------------------------------------------------- fake rs-items

FN_RE = re.compile(
    r"^(?P<indent>[ \t]*)(?P<vis>pub(?:\([^)]*\))?\s+)?(?P<async>async\s+)?(?P<unsafe>unsafe\s+)?fn\s+(?P<name>\w+)"
    r"(?:<(?P<generics>[^>]*)>)?\s*\(",
    re.M,
)
IMPL_RE = re.compile(r"^impl(?:<[^>]*>)?\s+(?P<a>[\w:]+)(?:\s+for\s+(?P<b>[\w:]+))?\s*\{", re.M)
ITEM_RE = re.compile(r"^(?:pub(?:\([^)]*\))?\s+)?(?P<kind>struct|enum|const|static|use|trait|type|mod)\s+(?P<name>[\w:{}*, ]+?)\b", re.M)


def _close(text: str, i: int, o: str = "{", c: str = "}") -> int:
    depth = 0
    for j in range(i, len(text)):
        if text[j] == o:
            depth += 1
        elif text[j] == c:
            depth -= 1
            if depth == 0:
                return j
    raise ValueError("unbalanced")


def _scan(project: Path, rel: str) -> dict:
    text = (project / rel).read_text()
    if text.count("{") != text.count("}") or "compile_error!" in text:
        raise rs_lang.RustLangError("error[E0000]: fake compile error")
    impls = []
    items = []
    for m in IMPL_RE.finditer(text):
        end = _close(text, m.end() - 1)
        prefix = f"<{m['b']} as {m['a']}>" if m["b"] else m["a"]
        impls.append((m.start(), end, prefix, "trait_impl" if m["b"] else "inherent_impl"))
        items.append({"path": prefix, "verbose": f"::{{impl#{len(impls) - 1}}}", "kind": "impl", "file": rel, "lo": m.start(), "hi": end + 1})
    for m in ITEM_RE.finditer(text):
        items.append({"path": m["name"].strip(), "verbose": "::" + m["name"].strip(), "kind": m["kind"], "file": rel, "lo": m.start(), "hi": text.find("\n", m.start())})
    fns = []
    for m in FN_RE.finditer(text):
        lo = m.start() + len(m["indent"])
        lp = m.end() - 1
        rp = _close(text, lp, "(", ")")
        body_lo = text.index("{", rp)
        hi = _close(text, body_lo) + 1
        params = [p.strip() for p in text[lp + 1 : rp].split(",") if p.strip()]
        ret = text[rp + 1 : body_lo].strip()
        ret = ret[2:].strip() if ret.startswith("->") else ""
        generics, preds = [], []
        for g in (m["generics"] or "").split(","):
            if g.strip():
                name, _, bound = g.partition(":")
                generics.append(name.strip())
                if bound.strip():
                    preds.append(f"{name.strip()}: {bound.strip()}")
        parent = next((imp for imp in impls if imp[0] < lo < imp[1]), None)
        path = f"{parent[2]}::{m['name']}" if parent else m["name"]
        types = [p.split(":", 1)[1].strip() if ":" in p else p for p in params]
        sig = f"{'unsafe ' if m['unsafe'] else ''}fn({', '.join(types)})" + (f" -> {ret}" if ret else "")
        fns.append(
            {
                "path": path,
                "verbose": "::" + path,
                "kind": "assoc_fn" if parent else "fn",
                "parent_kind": parent[3] if parent else "module",
                "parent_span": [parent[0], parent[1]] if parent else None,
                "file": rel,
                "lo": lo,
                "hi": hi,
                "body_lo": body_lo,
                "has_body": True,
                "from_expansion": False,
                "fn_sig": sig,
                "predicates": preds,
                "generics": generics,
                "param_patterns": [p.split(":", 1)[0].strip() if ":" in p else p for p in params],
                "visibility": "Public" if m["vis"] else "Restricted(DefId(0:0 ~ toy[9f1c]))",
                "asyncness": "Async" if m["async"] else "NotAsync",
            }
        )
    return {"functions": fns, "items": items}


def fake_inventory(project: Path, crate_root: str, crate_name: str) -> dict:
    doc = {"crate": crate_name, "functions": [], "items": []}
    for path in sorted((project / "src").rglob("*.rs")) if (project / "src").is_dir() else [project / crate_root]:
        part = _scan(project, path.relative_to(project).as_posix())
        doc["functions"] += part["functions"]
        doc["items"] += part["items"]
    return doc


@pytest.fixture
def fake_rs(monkeypatch):
    monkeypatch.setattr(rs_lang, "inventory", fake_inventory)


def _toy(tmp_path: Path) -> Path:
    proj = tmp_path / "rust_toy"
    shutil.copytree(FIXTURES / "rust_toy", proj)
    return proj


def _locate(proj: Path, path: str) -> dict:
    return rs_lang.locate(proj, "src/main.rs", "rust_toy", "::" + path)


def _splice(proj: Path, target: dict, edited: str, allow=ALLOW_ALL):
    return rs_lang.splice(proj, "src/main.rs", "rust_toy", target, edited, allow)


# ---------------------------------------------------------------- inventory plumbing


def _fake_run(docs: list[dict], code: int = 0, stderr: str = "", calls: list | None = None):
    def run(argv, **kw):
        if calls is not None:
            calls.append((argv, kw))
        out = kw.get("env", {}).get("AGENT_RS_ITEMS_OUT")
        if out and docs:
            Path(out).write_text("".join(json.dumps(d) + "\n" for d in docs))
        return subprocess.CompletedProcess(argv, code, "", stderr)

    return run


def _row(file: str, **kw) -> dict:
    return {"path": "f", "verbose": "::f", "file": file, "lo": 0, "hi": 1, **kw}


def test_inventory_direct_rs_items(monkeypatch, tmp_path):
    (tmp_path / "prog.rs").write_text("fn main() {}\n")
    calls: list = []
    doc = {"crate": "prog", "functions": [_row(str(tmp_path / "prog.rs"))], "items": [_row("prog.rs")]}
    monkeypatch.setattr(rs_lang, "_sysroot", lambda: "/sysroot")
    monkeypatch.setattr(rs_lang.subprocess, "run", _fake_run([doc], calls=calls))
    out = rs_lang.inventory(tmp_path, "prog.rs", "prog")
    assert out["functions"][0]["file"] == "prog.rs" and out["items"][0]["file"] == "prog.rs"
    argv, kw = calls[0]
    assert argv[0] == "rs-items" and "--edition=2021" in argv and "--crate-name=prog" in argv
    assert argv[argv.index("--sysroot") + 1] == "/sysroot"
    assert kw["env"]["RUSTC_BOOTSTRAP"] == "1" and "RUSTC_WORKSPACE_WRAPPER" not in kw["env"]


def test_inventory_uses_manifest_edition_without_deps(monkeypatch, tmp_path):
    proj = _toy(tmp_path)
    (proj / "Cargo.toml").write_text('[package]\nname = "rust_toy"\nedition = "2018"\n')
    calls: list = []
    monkeypatch.setattr(rs_lang, "_sysroot", lambda: "/s")
    monkeypatch.setattr(rs_lang.subprocess, "run", _fake_run([{"crate": "rust_toy", "functions": [], "items": []}], calls=calls))
    rs_lang.inventory(proj, "src/main.rs", "rust_toy")
    assert calls[0][0][2] == "--edition=2018"


def test_inventory_cargo_with_dependencies_picks_crate(monkeypatch, tmp_path):
    proj = _toy(tmp_path)
    (proj / "Cargo.toml").write_text('[package]\nname = "rust-toy"\n\n[dependencies]\nlibc = "0.2"\n')
    calls: list = []
    docs = [
        {"crate": "libc", "functions": [_row("/registry/libc/src/lib.rs")], "items": []},
        {"crate": "rust_toy", "functions": [_row("src/main.rs", path="mine")], "items": []},
        {"crate": "other", "functions": [], "items": []},
    ]
    monkeypatch.setattr(rs_lang.subprocess, "run", _fake_run(docs, calls=calls))
    out = rs_lang.inventory(proj, "src/main.rs", "rust_toy")
    assert out["crate"] == "rust_toy" and out["functions"][0]["path"] == "mine"
    argv, kw = calls[0]
    assert argv[:2] == ["cargo", "check"] and "--offline" in argv
    assert kw["env"]["RUSTC_WORKSPACE_WRAPPER"] == "rs-items"


def test_inventory_falls_back_to_last_doc_and_keeps_external_paths(monkeypatch, tmp_path):
    (tmp_path / "a.rs").write_text("")
    monkeypatch.setattr(rs_lang, "_sysroot", lambda: "/s")
    docs = [{"crate": "x", "functions": [], "items": []}, {"crate": "y", "functions": [_row("/elsewhere/lib.rs")], "items": []}]
    monkeypatch.setattr(rs_lang.subprocess, "run", _fake_run(docs))
    out = rs_lang.inventory(tmp_path, "a.rs", "a")
    assert out["crate"] == "y" and out["functions"][0]["file"] == "/elsewhere/lib.rs"


def test_inventory_no_output_reports_errors(monkeypatch, tmp_path):
    (tmp_path / "a.rs").write_text("")
    monkeypatch.setattr(rs_lang, "_sysroot", lambda: "/s")
    stderr = "warning: unused\n  noise\nerror[E0425]: cannot find value `x`\n --> a.rs:1:1\nwarning: later\n"
    monkeypatch.setattr(rs_lang.subprocess, "run", _fake_run([], code=1, stderr=stderr))
    with pytest.raises(rs_lang.RustLangError) as exc:
        rs_lang.inventory(tmp_path, "a.rs", "a")
    assert str(exc.value) == "error[E0425]: cannot find value `x`\n --> a.rs:1:1"


def test_errors_falls_back_to_tail_and_no_output_message(monkeypatch, tmp_path):
    assert rs_lang._errors("just noise") == "just noise"
    (tmp_path / "a.rs").write_text("")
    monkeypatch.setattr(rs_lang, "_sysroot", lambda: "/s")
    monkeypatch.setattr(rs_lang.subprocess, "run", _fake_run([], code=101))
    with pytest.raises(rs_lang.RustLangError, match="no output \\(exit 101\\)"):
        rs_lang.inventory(tmp_path, "a.rs", "a")


def test_sysroot_uses_pinned_toolchain(monkeypatch):
    seen = []

    def run(argv, **kw):
        seen.append(argv)
        return subprocess.CompletedProcess(argv, 0, "/opt/rust\n", "")

    monkeypatch.setattr(rs_lang.subprocess, "run", run)
    monkeypatch.setenv("AGENT_RUST_VERSION", "1.80.0")
    assert rs_lang._sysroot() == "/opt/rust" and seen[0][:2] == ["rustc", "+1.80.0"]


def test_cargo_has_deps_and_edition(tmp_path):
    assert rs_lang._cargo_has_deps(tmp_path) is False and rs_lang._edition(tmp_path) is None
    (tmp_path / "Cargo.toml").write_text('[package]\nname = "x"\n[dependencies]\n')
    assert rs_lang._cargo_has_deps(tmp_path) is False and rs_lang._edition(tmp_path) is None


# ---------------------------------------------------------------- describe / locate / list


def test_describe_includes_doc_comments_and_attributes(tmp_path):
    proj = tmp_path / "p"
    (proj / "src").mkdir(parents=True)
    text = "struct S;\n\n/// Adds one.\n#[inline]\npub fn inc(x: i32) -> i32 {\n    x + 1\n}\n"
    (proj / "src" / "main.rs").write_text(text)
    row = _scan(proj, "src/main.rs")["functions"][0]
    d = rs_lang.describe(proj, row)
    assert d["original_text"] == "/// Adds one.\n#[inline]\npub fn inc(x: i32) -> i32 {\n    x + 1\n}"
    assert d["line"] == 5 and d["key"] == "::inc" and d["language"] == "rust"
    sig = d["signature"]
    assert sig["attributes"] == ["/// Adds one.", "#[inline]"]
    assert sig["header"] == "/// Adds one. #[inline] pub fn inc(x: i32) -> i32"
    assert sig["visibility"] == "Public"


def test_signature_strips_defid_hash():
    data = b"fn f() {}"
    row = {"path": "f", "fn_sig": "fn()", "predicates": ["b", "a"], "generics": [], "param_patterns": [],
           "visibility": "Restricted(DefId(0:0 ~ toy[9f1c]))", "asyncness": "NotAsync", "lo": 0, "body_lo": 7}
    sig = rs_lang._signature(row, data, 0)
    assert sig["visibility"] == "Restricted(DefId(0:0 ~ toy))" and sig["predicates"] == ["a", "b"]
    assert rs_lang._signature(dict(row, body_lo=None), data, 0)["header"] == ""


def test_list_and_locate(fake_rs, tmp_path, monkeypatch):
    proj = _toy(tmp_path)
    names = {f["name"] for f in rs_lang.list_functions(proj, "src/main.rs", "rust_toy")}
    assert {"parse_number", "<Square as Transform>::transform", "Accumulator::add", "main"} <= names
    t = _locate(proj, "<Square as Transform>::transform")
    assert t["parent_kind"] == "trait_impl" and t["original_text"].startswith("    fn transform(&self, value: i64)")
    with pytest.raises(rs_lang.RustLangError, match="found 0"):
        _locate(proj, "nope")

    def with_external(project, root, name):
        doc = fake_inventory(project, root, name)
        doc["functions"].append(dict(doc["functions"][0], file="/rustlib/core.rs", path="ext"))
        doc["functions"].append(dict(doc["functions"][0], has_body=False, path="decl"))
        return doc

    monkeypatch.setattr(rs_lang, "inventory", with_external)
    names = [f["name"] for f in rs_lang.list_functions(proj, "src/main.rs", "rust_toy")]
    assert "ext" not in names and "decl" not in names


def test_relative_paths(tmp_path):
    assert rs_lang._relative(tmp_path, "src/main.rs") == "src/main.rs"
    assert rs_lang._relative(tmp_path, str(tmp_path / "src" / "x.rs")) == "src/x.rs"
    assert rs_lang._relative(tmp_path, "/abs/other.rs") == "/abs/other.rs"


def test_extend_over_attributes_variants():
    src = b"fn a() {}\n    #[cfg(test)]\n    // plain comment\n    fn b() {}\n"
    lo = src.index(b"fn b")
    # a plain `//` comment stops the walk; the indentation is included
    assert src[rs_lang._extend_over_attributes(src, lo) :].startswith(b"    fn b")
    src = b"/** block doc */\n#[must_use]\nfn c() {}"
    assert rs_lang._extend_over_attributes(src, src.index(b"fn c")) == 0
    src = b"let x = 1; fn d() {}"
    lo = src.index(b"fn d")
    assert rs_lang._extend_over_attributes(src, lo) == lo  # code before on the same line


# ---------------------------------------------------------------- splice


def test_splice_replaces_only_target_span(fake_rs, tmp_path):
    proj = _toy(tmp_path)
    before = (proj / "src/main.rs").read_text()
    target = _locate(proj, "parse_number")
    edited = "fn parse_number(text: &str) -> Option<i64> {\n    text.parse().ok()\n}\n"
    out = _splice(proj, target, edited)
    assert out.ok and out.stage == "spliced", out.message
    assert out.additions == {"helpers": [], "includes": [], "globals_types": []}
    after = (proj / "src/main.rs").read_text()
    assert after == before[: target["start"]] + edited.rstrip("\n") + before[target["end"] :]


def test_splice_method_inside_impl(fake_rs, tmp_path):
    proj = _toy(tmp_path)
    target = _locate(proj, "Accumulator::add")
    # the span starts at the line start, so the indentation belongs to the function file
    assert target["original_text"].startswith("    fn add(&mut self")
    edited = "    fn add(&mut self, value: i64) {\n        self.total = self.total + value;\n    }"
    out = _splice(proj, target, edited)
    assert out.ok, out.message
    text = (proj / "src/main.rs").read_text()
    assert "    fn add(&mut self, value: i64) {\n        self.total = self.total + value;\n    }\n}" in text


def test_splice_classifies_uses_helpers_items_and_hoists_uses(fake_rs, tmp_path):
    proj = _toy(tmp_path)
    target = _locate(proj, "parse_number")
    edited = (
        "use std::str::FromStr;\n"
        "use std::env;\n"
        "const BASE: u32 = 10;\n"
        "struct Parsed(i64);\n"
        "impl Parsed {\n    fn get(&self) -> i64 { self.0 }\n}\n"
        "fn digits_ok(s: &str) -> bool {\n    s.chars().all(|c| c.is_digit(BASE))\n}\n"
        "fn parse_number(text: &str) -> Option<i64> {\n    if !digits_ok(text) { return None; }\n"
        "    i64::from_str(text).ok().map(Parsed).map(|p| p.get())\n}\n"
    )
    out = _splice(proj, target, edited)
    assert out.ok, out.message
    assert out.additions["includes"] == ["use std::str::FromStr;", "use std::env;"]
    assert out.additions["helpers"] == ["Parsed::get", "digits_ok"]
    assert out.additions["globals_types"] == ["const:BASE", "struct:Parsed", "impl:Parsed"]
    text = (proj / "src/main.rs").read_text()
    # only the genuinely new `use` is hoisted to the top, existing ones are not duplicated
    assert text.startswith("use std::str::FromStr;\nuse std::env;\nuse std::process::ExitCode;\n")
    assert text.count("use std::env;") == 1
    assert text.index("impl Transform for Square") < text.index("const BASE") < text.index("fn is_digit_char")


def test_splice_uses_go_to_crate_root_for_module_files(fake_rs, tmp_path):
    proj = tmp_path / "p"
    (proj / "src").mkdir(parents=True)
    (proj / "src/main.rs").write_text("//! crate docs\nmod util;\nfn main() { util::f(); }\n")
    (proj / "src/util.rs").write_text("pub fn f() -> usize {\n    1\n}\n")
    target = rs_lang.locate(proj, "src/main.rs", "p", "::f")
    edited = "use std::collections::HashMap;\npub fn f() -> usize {\n    HashMap::<u8, u8>::new().len()\n}\n"
    out = rs_lang.splice(proj, "src/main.rs", "p", target, edited, ALLOW_ALL)
    assert out.ok, out.message
    assert (proj / "src/main.rs").read_text() == "//! crate docs\nuse std::collections::HashMap;\nmod util;\nfn main() { util::f(); }\n"
    assert (proj / "src/util.rs").read_text().startswith("pub fn f() -> usize {\n    HashMap")


@pytest.mark.parametrize(
    "toggle, extra, needle",
    [
        ("allow_new_helpers", "fn h() -> i64 { 1 }\n", "new helper functions are not allowed: h"),
        ("allow_new_includes", "use std::fmt;\n", "new `use` declarations are not allowed"),
        ("allow_new_globals_types", "static LIMIT: i64 = 3;\n", "new globals/types are not allowed: static:LIMIT"),
        ("allow_new_globals_types", "impl Accumulator {\n    fn zero() -> i64 { 0 }\n}\n", "impl:Accumulator"),
    ],
)
def test_splice_toggles_enforced(fake_rs, tmp_path, toggle, extra, needle):
    body = "fn is_digit_char(c: char) -> bool {\n    c.is_ascii_digit()\n}\n"
    proj = _toy(tmp_path)
    out = _splice(proj, _locate(proj, "is_digit_char"), extra + body, dict(ALLOW_ALL, **{toggle: False}))
    assert not out.ok and out.stage == "additions" and needle in out.message
    proj2 = _toy(tmp_path / "again")
    assert _splice(proj2, _locate(proj2, "is_digit_char"), extra + body).ok


@pytest.mark.parametrize(
    "header, field",
    [
        ("fn apply<T: Transform>(op: &T, value: i64) -> i32", "fn_sig"),  # return type
        ("fn apply<T: Transform>(op: &T, value: u64) -> i64", "fn_sig"),  # param type
        ("fn apply<T: Transform>(op: &T, v: i64) -> i64", "param_patterns"),  # param name
        ("fn apply<U: Transform>(op: &U, value: i64) -> i64", "generics"),
        ("fn apply<T: Transform + Copy>(op: &T, value: i64) -> i64", "predicates"),
        ("pub fn apply<T: Transform>(op: &T, value: i64) -> i64", "visibility"),
        ("async fn apply<T: Transform>(op: &T, value: i64) -> i64", "asyncness"),
        ("unsafe fn apply<T: Transform>(op: &T, value: i64) -> i64", "fn_sig"),
        ("#[inline]\nfn apply<T: Transform>(op: &T, value: i64) -> i64", "attributes"),
    ],
)
def test_splice_signature_violations(fake_rs, tmp_path, header, field):
    proj = _toy(tmp_path)
    out = _splice(proj, _locate(proj, "apply"), header + " {\n    op.transform(value) as _\n}\n")
    assert not out.ok and out.stage == "signature"
    assert f"{field}: expected" in out.message


def test_splice_target_must_be_defined_exactly_once(fake_rs, tmp_path):
    proj = _toy(tmp_path)
    out = _splice(proj, _locate(proj, "is_digit_char"), "fn is_digit(c: char) -> bool { c.is_ascii_digit() }\n")
    assert not out.ok and out.stage == "signature" and "found 0" in out.message


def test_splice_compile_error_and_changed_bytes(fake_rs, tmp_path):
    proj = _toy(tmp_path)
    target = _locate(proj, "is_digit_char")
    out = _splice(proj, target, "fn is_digit_char(c: char) -> bool {\n")
    assert not out.ok and out.stage == "build" and "fake compile error" in out.message
    proj2 = _toy(tmp_path / "b")
    out = _splice(proj2, dict(_locate(proj2, "is_digit_char"), original_text="other"), "x")
    assert not out.ok and out.stage == "splice"


def test_split_uses_ignores_indented_and_pub_use():
    uses, body = rs_lang._split_uses("pub(crate) use a::b;\nfn f() {\n    use std::fmt;\n}\n")
    assert uses == ["pub(crate) use a::b;"] and "    use std::fmt;" in body


def test_hoist_uses_does_not_split_doc_comment_from_item():
    text, _ = rs_lang._hoist_uses("/// Parses.\nfn parse() {}\n", ["use std::fmt;"])
    assert text == "use std::fmt;\n/// Parses.\nfn parse() {}\n"


def test_signature_diff_lists_every_field():
    want = {k: k for k in rs_lang.SIG_FIELDS}
    assert rs_lang.signature_diff(want, dict(want)) == []
    assert len(rs_lang.signature_diff(want, {})) == len(rs_lang.SIG_FIELDS)
