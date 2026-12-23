#!/usr/bin/env python3
"""Write ../visible/unit/test_x.c and ../hidden/unit/test_x_hidden.c from unit/test_x.c.

@{public|held-out}@ in a template gives the value of each set, so both files have the same tests
with different values, and the visible one never contains a held-out value.
"""
import re
from pathlib import Path

HERE = Path(__file__).resolve().parent
CHOICE = re.compile(r"@\{(.*?)\|(.*?)\}@", re.S)
count = 0
for number, (name, suffix) in enumerate((("visible", ""), ("hidden", "_hidden")), 1):
    folder = HERE.parent / name / "unit"
    folder.mkdir(exist_ok=True)
    wanted = {}
    for template in sorted((HERE / "unit").glob("test_*.c")):
        text = template.read_text()
        for test in re.split(r"^TEST(?:_XFAIL)?\(", text, flags=re.M)[1:]:
            if not any(m[1] != m[2] for m in CHOICE.finditer(test)):
                print(f"note: {template.name}: {test.split(')')[0]} has the same values in both sets") if number == 1 else None
        wanted[f"{template.stem}{suffix}.c"] = CHOICE.sub(lambda m: m[number], text)
        count += len(re.findall(r"^TEST(?:_XFAIL)?\(", text, re.M)) if number == 1 else 0
    for old in folder.glob("test_*.c"):
        if old.name not in wanted:
            old.unlink()
    for file, text in wanted.items():
        (folder / file).write_text(text)
print(f"{count} tests in {len(wanted)} files, in both sets")
