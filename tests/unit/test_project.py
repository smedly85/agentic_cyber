"""Project discovery and working copies (src/project.py)."""

from __future__ import annotations

from pathlib import Path

import pytest

from src.project import IGNORED_DIRS, Project, copy_tree, discover, make_working_copy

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
