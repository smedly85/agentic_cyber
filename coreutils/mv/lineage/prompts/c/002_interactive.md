# mv — checkpoint 002 (interactive)

Extend your implementation in `src/c_mv/c_mv.c` (it already exists); it is the only file kept, and everything earlier checkpoints required must keep passing. The executable is `build/c_mv`. The tests run with `bash tests/c-mv-test-suite/judge_candidate.sh build/c_mv -f -i`.

## Behaviour

- `c_mv SOURCE DEST` renames one entry; `c_mv SOURCE... DIRECTORY` moves each source to `DIRECTORY/<basename of SOURCE>`. A DEST that is an existing directory, or a symlink to one, receives `<basename of SOURCE>`. With several sources the last operand must be an existing directory (a symlink to a directory counts; a dangling symlink, a file or a missing name does not).
- Check invocation errors (missing operands, unknown options, a multi-source target that is not a directory) before changing anything. Otherwise process sources in order; a failing source is diagnosed, makes the exit status 1, and the remaining sources are still moved. Success: status 0, empty stdout and stderr. Ask questions only under `-i`.
- Options may appear anywhere before `--`; after `--` every argument is an operand. `-` is an ordinary file name. Names are arbitrary bytes.
- Move with `rename(2)`: files, directories and symlinks keep their contents, modes and (for symlinks) their exact target text; the source name disappears. Unreadable files and directories still move. Moving a directory to another parent needs write permission on it; renaming it in place does not.
- A source symlink is moved itself, never followed. A destination symlink (to a file, to the source, dangling or self-looping) is replaced itself, not written through; a file moved onto a symlink to a directory goes into that directory.
- Types must match at the effective destination. A non-directory may not replace a directory, even an empty one; a directory may not replace a non-directory (including a symlink to a directory or a self-looping symlink). A directory may replace an empty directory but not a non-empty one. Check these before changing anything for that source; never delete or merge to make a move succeed.
- Errors (status 1, source and destination unchanged): a missing source; source and destination that are the same file (`./src`, `dir/../src`, a symlink moved onto itself, a file moved into its own directory); a directory moved into itself or below itself (including `.` as the destination); a destination whose parent is missing, not a directory, or not writable; a source whose parent is not writable. The same source named twice fails the second time (it is gone); a later source that would replace a file this invocation just moved there is refused.

## Diagnostics

Every error writes a diagnostic to stderr that names the affected operand (the source, the target, or the computed destination path). The wording is free. Usage errors also use status 1.

## Options

- `-f`, `--force` (repeatable, also after operands): never ask before overwriting. It does not bypass permission, type or same-file errors.
- `-i`, `--interactive`: before replacing anything that exists at the effective destination (a file, a symlink including a dangling one, or a directory), write a question naming it to stderr and read one line from stdin. Only an answer starting with `y` or `Y` accepts; anything else (a leading space or tab, an empty line, end of input) declines. A declined source is left in place, makes the exit status 1, and later sources are still processed. Never ask when the destination does not exist. After a yes, the type and emptiness rules still apply.
- Of `-f` and `-i`, the one given last (short or long) decides: `-i -f` never asks, `-f -i` asks.
- Any other option is a usage error.

## Language

One C11 file, using the C standard library and POSIX.1-2008. It is compiled with `cc -std=c11 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -Werror -pedantic -O2` (warnings are errors) from `src/c_mv/c_mv.c` to `build/c_mv`.
