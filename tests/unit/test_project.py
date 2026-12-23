"""Project discovery and working copies (src/project.py)."""

from __future__ import annotations

import json
from pathlib import Path

import pytest

from src.cache import tree_hash
from src.project import IGNORED_DIRS, Project, copy_tree, discover, kept_dirs, make_working_copy

FIXTURES = Path(__file__).resolve().parents[1] / "fixtures"


def _write(root: Path, rel: str, text: str = "") -> None:
    path = root / rel
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text)


def test_discover_c_fixture():
    proj = discover(FIXTURES / "c_toy", "c")
    assert proj == Project((FIXTURES / "c_toy").resolve(), "c", "c_multi", ("main.c", "util.c"))


def test_discover_c_single_nested_and_ignored(tmp_path):
    _write(tmp_path, "src/tool.c")
    _write(tmp_path, "include/tool.h")
    for ignored in IGNORED_DIRS:
        _write(tmp_path, f"{ignored}/gen.c")
        _write(tmp_path, f"src/{ignored}/deep.c")
    proj = discover(tmp_path, "c")
    assert proj.kind == "c_single" and proj.sources == ("src/tool.c",) and proj.crate_name is None


def test_discover_c_sorted_and_a_file_named_like_ignored_dir_kept(tmp_path):
    _write(tmp_path, "b.c")
    _write(tmp_path, "a/z.c")
    _write(tmp_path, "build.c")  # only directories are ignored
    assert discover(tmp_path, "c").sources == ("a/z.c", "b.c", "build.c")


def test_discover_c_without_sources(tmp_path):
    _write(tmp_path, "build/only.c")
    with pytest.raises(ValueError, match="no .c files"):
        discover(tmp_path, "c")


def test_discover_cargo_fixture():
    proj = discover(FIXTURES / "rust_toy", "rust")
    assert proj.kind == "cargo" and proj.sources == ("src/main.rs",) and proj.crate_name == "toy"


def test_discover_cargo_hyphenated_name_and_bin_path(tmp_path):
    _write(tmp_path, "Cargo.toml", '[package]\nname = "my-tool"\n\n[[bin]]\nname = "x"\n\n[[bin]]\nname = "y"\npath = "src/bin/y.rs"\n')
    _write(tmp_path, "src/bin/y.rs", "fn main() {}\n")
    proj = discover(tmp_path, "rust")
    assert proj.sources == ("src/bin/y.rs",) and proj.crate_name == "my_tool"


def test_discover_cargo_without_package_name_uses_dir(tmp_path):
    root = tmp_path / "some-dir"
    _write(root, "Cargo.toml", "[workspace]\n")
    _write(root, "src/main.rs")
    assert discover(root, "rust").crate_name == "some_dir"


def test_discover_cargo_library_only_is_rejected(tmp_path):
    _write(tmp_path, "Cargo.toml", '[package]\nname = "lib"\n')
    _write(tmp_path, "src/lib.rs")
    with pytest.raises(ValueError, match="no binary root src/main.rs"):
        discover(tmp_path, "rust")


def test_discover_rust_single_file(tmp_path):
    _write(tmp_path, "word-count.rs")
    _write(tmp_path, "target/debug/build/out.rs")  # build output ignored
    proj = discover(tmp_path, "rust")
    assert proj == Project(tmp_path.resolve(), "rust", "rust_single", ("word-count.rs",), "word_count")


def test_discover_rust_ambiguous_or_empty(tmp_path):
    with pytest.raises(ValueError, match="exactly one .rs file"):
        discover(tmp_path, "rust")
    _write(tmp_path, "a.rs")
    _write(tmp_path, "b.rs")
    with pytest.raises(ValueError, match=r"\['a.rs', 'b.rs'\]"):
        discover(tmp_path, "rust")


def test_discover_python_fixture():
    p = discover(FIXTURES / "py_toy", "python")
    assert p.language == "python" and p.kind == "py_multi"
    assert p.sources == ("toy.py", "util.py")  # the entry script (defines main) first
    assert p.crate_name is None


def test_discover_python_single_file_and_ignored_dirs(tmp_path):
    _write(tmp_path, "prog.py", "def main(): pass\n")
    _write(tmp_path, ".venv/lib/site.py")
    _write(tmp_path, "__pycache__/prog.py")
    p = discover(tmp_path, "python")
    assert p.kind == "py_single" and p.sources == ("prog.py",)


@pytest.mark.parametrize("files,entry", [
    ({"__main__.py": "", "main.py": "", "a.py": "def main(): pass\n"}, "__main__.py"),
    ({"main.py": "", "a.py": "def main(): pass\n"}, "main.py"),
    ({"pkg/x.py": "def main(): pass\n", "b.py": "x = 1\n", "a.py": "def main(): pass\n"}, "a.py"),
])
def test_discover_python_entry_choice(tmp_path, files, entry):
    for rel, text in files.items():
        _write(tmp_path, rel, text)
    p = discover(tmp_path, "python")
    assert p.sources[0] == entry and sorted(p.sources) == sorted(files)


def test_discover_python_ambiguous_or_empty(tmp_path):
    _write(tmp_path, "a.py", "def main(): pass\n")
    _write(tmp_path, "b.py", "def main(): pass\n")
    _write(tmp_path, "broken.py", "def (:\n")
    with pytest.raises(ValueError, match=r"cannot pick the Python entry script.*\['a.py', 'b.py'\]"):
        discover(tmp_path, "python")
    empty = tmp_path / "empty"
    empty.mkdir()
    with pytest.raises(ValueError, match="no .py files"):
        discover(empty, "python")


def test_discover_unknown_language(tmp_path):
    with pytest.raises(ValueError, match="unknown language 'go'"):
        discover(tmp_path, "go")


def test_discover_resolves_root(tmp_path, monkeypatch):
    _write(tmp_path, "p/a.c")
    monkeypatch.chdir(tmp_path)
    assert discover(Path("p"), "c").root == (tmp_path / "p").resolve()


def test_make_working_copy_from_file(tmp_path):
    src = tmp_path / "prog.c"
    src.write_text("int main(void){return 0;}\n")
    dest = tmp_path / "work"
    _write(dest, "stale.txt")
    assert make_working_copy(src, dest) == dest
    assert sorted(p.name for p in dest.iterdir()) == ["prog.c"]
    assert src.read_text() == (dest / "prog.c").read_text()


def test_make_working_copy_from_dir_skips_ignored(tmp_path):
    src = tmp_path / "in"
    _write(src, "main.c", "x")
    _write(src, ".git/HEAD")
    _write(src, "target/debug/bin")
    _write(src, "sub/build/obj.o")
    _write(src, "sub/keep.c")
    dest = tmp_path / "nested" / "out"
    make_working_copy(src, dest)
    files = sorted(p.relative_to(dest).as_posix() for p in dest.rglob("*") if p.is_file())
    assert files == ["main.c", "sub/keep.c"]
    assert (src / ".git" / "HEAD").exists()  # input untouched


def test_make_working_copy_missing_input(tmp_path):
    with pytest.raises(FileNotFoundError):
        make_working_copy(tmp_path / "nope", tmp_path / "out")


def test_copy_tree_replaces_destination(tmp_path):
    src = tmp_path / "src"
    _write(src, "a.c", "new")
    _write(src, "__pycache__/x.pyc")
    dest = tmp_path / "dest"
    _write(dest, "old.c")
    copy_tree(src, dest)
    assert sorted(p.name for p in dest.iterdir()) == ["a.c"] and (dest / "a.c").read_text() == "new"


# ---------------------------------------------------------------- build.sources
def _listed(root: Path, rows) -> None:
    _write(root, "sources.json", json.dumps(rows))


def test_source_list_limits_the_project_and_keeps_order_and_flags(tmp_path):
    for rel in ("b.c", "a.c", "tools/target/x.c", "unused.c"):
        _write(tmp_path, rel)
    _listed(tmp_path, [{"file": "b.c", "flags": ["-DB=1"]}, {"file": "tools/target/x.c"}])
    proj = discover(tmp_path, "c", "sources.json")
    assert proj.sources == ("b.c", "tools/target/x.c") and proj.kind == "c_multi"
    assert proj.source_flags == {"b.c": ("-DB=1",), "tools/target/x.c": ()}
    assert discover(tmp_path, "c").sources == ("a.c", "b.c", "unused.c")  # unset: discovery is unchanged


@pytest.mark.parametrize("rows,match", [
    ([{"file": "../a.c"}], "plain relative"), ([{"file": "/a.c"}], "plain relative"), ([{"file": "a.h"}], "plain relative"),
    ([{"file": "a.c"}, {"file": "a.c"}], "listed twice"), ([{"file": "gone.c"}], "no such file"), ([], "lists no files"),
    ([{"flags": []}], "cannot read"), ("a.c", "cannot read"),
])
def test_source_list_errors(tmp_path, rows, match):
    _write(tmp_path, "a.c")
    _listed(tmp_path, rows)
    with pytest.raises(ValueError, match=match):
        discover(tmp_path, "c", "sources.json")


def test_source_list_is_c_only(tmp_path):
    with pytest.raises(ValueError, match="only supported for C"):
        discover(tmp_path, "python", "sources.json")


def test_copies_and_hash_keep_an_ignored_directory_that_holds_a_listed_source(tmp_path):
    root = tmp_path / "in"
    _write(root, "a.c")
    _write(root, "cmake/target/x.c", "1")
    _write(root, "build/out.o")
    keep = kept_dirs(["a.c", "cmake/target/x.c"])
    assert keep == {"target"} and kept_dirs(["a.c", "src/b.c"]) == frozenset()
    one = make_working_copy(root, tmp_path / "one", keep)
    two = copy_tree(one, tmp_path / "two", keep)
    assert (two / "cmake/target/x.c").is_file() and not (one / "build").exists()
    assert not (make_working_copy(root, tmp_path / "three") / "cmake/target").exists()
    before = tree_hash(two, keep), tree_hash(two)
    (two / "cmake/target/x.c").write_text("2")
    assert tree_hash(two, keep) != before[0] and tree_hash(two) == before[1]
