#!/usr/bin/env python3
"""Scripted Aider command-line peer for the controller regression only."""
from pathlib import Path
import sys


args = sys.argv[1:]
if args == ["--version"]:
    print("fixture editor 1")
    sys.exit(0)

def values(option):
    return [args[i+1] for i, arg in enumerate(args) if arg == option]


root = Path("src/c_project_fixture")
editable = set(map(Path, values("--file")))
readonly = set(map(Path, values("--read")))
assert editable == {p for p in root.rglob("*") if p.is_file()}
assert editable.isdisjoint(readonly)
assert "--architect" in args and "--auto-accept-architect" in args
prompt = Path(values("--message-file")[0]).read_text()
assert "unrecognized" not in prompt
if "twice the sum" in prompt:
    assert (root / "left/value.c").read_text().startswith('#include')
    main = root / "main.c"
    main.write_text(main.read_text().replace("return 1;",
                    'return argc == 2 && strcmp(argv[1], "double") == 0 ? 2*(left()+right()) : 1;'))
elif "BEGIN QUOTED ORIGINAL TASK" in prompt:
    assert "right/value.c" in prompt and "left/value.c" in prompt
    assert root / "config/value.h" in editable
    (root / "config/value.h").write_text("#define RIGHT 3\n")
else:
    (root / "main.c").write_text('#include "values.h"\n#include <string.h>\n'
        'int main(int argc, char **argv){ (void)argv; if(argc != 1) return 1; return left()+right(); }\n')
    (root / "config").mkdir()
    (root / "config/value.h").write_text("#define RIGHT 4\n")
    (root / "values.h").write_text('#include "config/value.h"\nint left(void); int right(void);\n')
    (root / "left/value.c").write_text('#include "values.h"\nint left(void){return 2;}\n')
    (root / "right/value.c").write_text('#include "values.h"\nint right(void){return RIGHT;}\n')
print("Applied edit to fixture sources")
