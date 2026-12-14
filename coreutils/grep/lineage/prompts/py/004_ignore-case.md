# grep — checkpoint 004 (ignore-case)

Extend your implementation in `src/py_grep/py_grep.py` (it already exists); it is the only file kept, and everything earlier checkpoints required must keep passing. The executable is `build/py_grep.py`. The tests run with `bash tests/py-grep-test-suite/judge_candidate.sh build/py_grep.py -H -h -r -i`.

## Behaviour

- `py_grep PATTERN [FILE]...`. PATTERN is a fixed byte string, never a regular expression (`a.c` and `[abc]` match literally); the empty pattern matches every line. Matching is case-sensitive. With no FILE, read standard input; otherwise read only the files, in the order given (the same file may be named twice). `-` is an ordinary file name.
- A line is any byte string ending in a newline; a final line without one is still a line. NUL, carriage return and invalid UTF-8 are ordinary bytes. Write each selected line once, unchanged, followed by a newline.
- With one file, selected lines are written as they are; with two or more files, each selected line is prefixed with the file name exactly as given and `:`. This depends only on the number of operands, not on matches or errors.
- A symlink named as an operand is followed. A missing or unreadable file, or a directory, is diagnosed on stderr naming it, and the remaining files are still searched.
- Exit status: 0 if any line was selected and no error occurred, 1 if no line was selected and no error occurred, 2 if any error occurred (even when lines were selected). No PATTERN or an unknown option is a usage error: status 2, empty stdout, a diagnostic on stderr.
- Options may appear anywhere before `--`; after `--` every argument is an operand. Short options may be combined (`-rhi`) and repeated. Successful runs have empty stderr.

## Diagnostics

Diagnostics go to stderr, name the file or option concerned, and may use any wording.

## Options

- `-H`, `--with-filename`: prefix every selected line with its file name, also for a single file; standard input is named `(standard input)`.
- `-h`, `--no-filename`: never prefix. Of `-H` and `-h`, the one given last wins, in any spelling or combination (`-Hh` means `-h`).
- `-r`, `--recursive`: a directory operand is searched recursively, in pre-order, visiting each directory's entries in ascending byte order of their names. Regular files are searched and directories descended into; every symlink met during the walk is skipped (also dangling or looping ones), while a symlink named as an operand is still followed. A file that cannot be read is diagnosed (status 2) and the walk continues. Names in the walk are the operand as written, then `/` and the entry names (no doubled `/` after an operand ending in `/`; `./dir` stays `./dir/...`).
- With `-r` and neither `-H` nor `-h`, lines are prefixed when there are several operands or any operand is a directory; a single regular-file operand is not prefixed. Without `-r`, a directory operand is an error.
- `-i`, `--ignore-case`: match ignoring case for the ASCII letters `A`–`Z`/`a`–`z` only; other bytes (punctuation, bytes 0x80 and above) must match exactly. Output keeps the original bytes.
- Any other option is a usage error.

## Language

One Python program using only the standard library. The controller checks that `src/py_grep/py_grep.py` compiles and runs it with Python 3.12.8 as `build/py_grep.py`.
