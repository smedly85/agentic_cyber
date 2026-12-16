# Canonical Linux utilities contract

Execution protocol version: 1. Benchmark catalog revision: 2. Oracle: GNU Coreutils 9.11 (GNU grep 3.12) on Linux/ARM64 (the earlier Linux/AMD64 key had identical expected results).

This is the language-neutral behaviour every candidate must show, in any language. It mirrors the lineage prompts (`coreutils/<utility>/lineage/prompts/c/`, docs/DECISIONS.md, "Prompts"), which are written from the visible test cases; paths, build commands and the language section are left out. Checkpoints are cumulative: a checkpoint's prompt states the behaviour below plus the options introduced up to that checkpoint, and nothing later.

## cp

Checkpoints: 000 base → 001 force (`-f`) → 002 interactive (`-i`) → 003 recursive (`-r`).

### Behaviour

- `cp SOURCE DEST` copies one file; `cp SOURCE... DIRECTORY` copies each source to `DIRECTORY/<basename of SOURCE>`. With one source and an existing directory (or a symlink to one) as DEST, copy into it. With several sources the last operand must be an existing directory. Without `-r`, a directory source (or a symlink to one) is `-r not specified; omitting directory 'S'` (status 1) and the other sources are still copied.
- Check invocation errors (missing operands, unknown options, a multi-source target that is not a directory) before changing anything. Otherwise process sources in order; a failing source is diagnosed, makes the exit status 1, and the remaining sources are still copied. Success: status 0, empty stdout and stderr (apart from `-i` questions).
- Options may appear anywhere before `--` and short options may be combined (`-rif`); after `--` every argument is an operand. When `POSIXLY_CORRECT` is set, the first operand ends option parsing (later `-r` is an operand). `-` is an ordinary file name. Names are arbitrary bytes.
- Copy the bytes exactly. A new file gets the source's rwx bits masked by the process umask (tests use many umasks). An existing destination is overwritten in place: same inode, its permission bits kept, truncated or extended to the source size. Copies get a fresh modification time. Hard-linked sources become independent copies.
- Keep holes: where the source has unallocated regions (find them with `SEEK_DATA`/`SEEK_HOLE`), the copy has holes at the same offsets; a fully unallocated source gives a fully unallocated copy, also when it overwrites an existing file. A source whose zeros are allocated stays fully allocated.
- Source symlinks are followed. An existing destination symlink is written through to its target. A destination symlink whose target does not exist is refused (`not writing through dangling symlink`), unless the environment variable `POSIXLY_CORRECT` is set: then create the target (relative targets resolve from the link's directory) and copy through the link. `VERSION_CONTROL` and `SIMPLE_BACKUP_SUFFIX` have no effect.
- Source and destination that are the same file (same device and inode, whether through `./`, hard links, symlinks or symlinked directories, including a file copied into its own directory) are an error: `'S' and 'D' are the same file`, nothing changes.
- Remember every destination this invocation created. If a later source maps to one of them: if it is the same source file, print the warning `source file 'S' specified more than once`, skip it, and do not fail; otherwise refuse with `will not overwrite just-created 'D' with 'S'` (status 1). A destination that existed before the invocation is overwritten normally the first time.
- Before writing, `stat` the destination. With one source, a failure other than "does not exist" is `cannot stat 'D': %m` (for example `b/` when `b` is a file, or a symlink loop). With several sources, a target that cannot be used as a directory is `target 'D': %m`. A source that cannot be stat'ed (missing, dangling, looping, or a file named with a trailing `/`) is `cannot stat 'S': %m`.
- Fixtures may contain sockets and hard links. A socket source fails when opened for reading (`cannot open 'S' for reading: %m`); a socket destination fails when opened for writing (`cannot create regular file 'D': %m`). A file copied onto an existing directory is `cannot overwrite directory 'D' with non-directory 'S'`.

### Diagnostics

Every diagnostic is one line on stderr, prefixed `cp: ` whatever the executable is named. Operands are in single quotes exactly as given, or as the computed destination path; `%m` is the system error text (`strerror(errno)`, e.g. `No such file or directory`). The tests compare these forms byte for byte:

    cp: cannot stat '%s': %m
    cp: '%s' and '%s' are the same file
    cp: cannot create regular file '%s': %m
    cp: cannot open '%s' for reading: %m
    cp: cannot overwrite directory '%s' with non-directory '%s'
    cp: target '%s': %m
    cp: not writing through dangling symlink '%s'
    cp: warning: source file '%s' specified more than once
    cp: will not overwrite just-created '%s' with '%s'
    cp: -r not specified; omitting directory '%s'
    cp: warning: source directory '%s' specified more than once
    cp: cannot copy a directory, '%s', into itself, '%s'
    cp: cannot overwrite non-directory '%s' with directory '%s'
    cp: will not create hard link '%s' to directory '%s'
    cp: cannot create directory '%s': %m
    cp: cannot access '%s': %m

Other failures need any diagnostic that names the operand. Usage errors (status 1) print a line and then `Try '<program> --help' for more information.`, where `<program>` is the invoked name: `cp: missing file operand`, `cp: missing destination file operand after '%s'`, `<program>: unrecognized option '%s'`, `<program>: invalid option -- '%s'`.

### Options

- **001** `-f`, `--force` (repeatable): when an existing destination cannot be opened for writing (an unwritable file, a socket, a symlink loop, a symlink to an unwritable file), remove that entry and create a new file with the source's rwx bits masked by the umask. A writable destination is still overwritten in place. If the entry cannot be removed: `cp: cannot remove '%s': %m`. Force does not change the dangling-link, same-file, directory or just-created rules.
- **002** `-i`, `--interactive`: before overwriting an existing destination (including a FIFO, a socket, or a file reached through a symlink), write a question to stderr and read one line from stdin. Only an answer starting with `y` or `Y` accepts; anything else, including a leading space, an empty line or end of input, declines. A declined file is left unchanged, makes the exit status 1, and later sources are still processed. Never ask for a destination that does not exist. The questions, where `<program>` is the invoked name:
  - `<program>: overwrite 'D'? `
  - `<program>: unwritable 'D' (mode 0444, r--r--r--); try anyway? ` when the destination is not writable (show its octal mode and `ls`-style permission string); if accepted, opening it still fails with `cannot create regular file`.
  - `<program>: replace 'D', overriding mode 0444 (r--r--r--)? ` when the destination is not writable and `-f` is also given; if accepted, force replaces it.
- **002** `-f` and `-i` are independent and may come in either order: with both, ask first, then force if accepted. The same-file, dangling-link and just-created rules are checked before asking. A directory in the way is asked about like a file; if the answer is yes, copying then fails with `cannot overwrite directory 'D' with non-directory 'S'`.
- **003** `-r`, `--recursive`: copy directories and everything below them.
  - A missing destination becomes the copy of the source directory; an existing directory destination receives `<basename>` and existing directories are merged into (their modes are kept). New directories get the source's rwx bits masked by the umask, applied after their contents are copied (so read-only source directories still copy fully). Holes are kept and hard-linked files become independent copies, as for single files.
  - Every symlink met while copying, including a symlink named as an operand and dangling or self-looping links, is recreated with the same target and not followed; an operand written with a trailing `/` that names a symlink to a directory is followed. FIFOs and sockets (in a tree or as an operand) are recreated as the same type with the source's rwx bits masked by the umask.
  - A source whose last component is `.` or `..` (`tree/.`, `p/q/..`) copies the directory it names into the target directory itself, merging its entries there.
  - A directory may not be copied into itself or below itself, also through a symlink or `.`: `cannot copy a directory, 'S', into itself, 'D'` with `D` the computed destination path. In a merge, a directory cannot replace a non-directory (including a symlink): `cannot overwrite non-directory 'D' with directory 'S'`; a file cannot replace a directory. A directory that cannot be read is `cannot access 'D': %m`, an entry that cannot be stat'ed is `cannot stat 'D': %m`, a directory that cannot be created is `cannot create directory 'D': %m`; copying continues with the next entry and the status is 1.
  - The same source directory named twice prints `source directory 'S' specified more than once` and is copied once. If a directory already copied in this invocation is reached again through another source (for example `tree/sub` and then `tree`), skip it with `will not create hard link 'D' to directory 'P'` (`P` its earlier copy), status 1.
  - `-i` asks for each existing file in the tree; `-f` applies to each file as for single files.
- Any other option is a usage error. `--force=VALUE` is `<program>: option '--force' doesn't allow an argument`; an unknown letter in a combined group such as `-fy` is `invalid option -- 'y'`.

## mv

Checkpoints: 000 base → 001 force (`-f`) → 002 interactive (`-i`).

### Behaviour

- `mv SOURCE DEST` renames one entry; `mv SOURCE... DIRECTORY` moves each source to `DIRECTORY/<basename of SOURCE>`. A DEST that is an existing directory, or a symlink to one, receives `<basename of SOURCE>`. With several sources the last operand must be an existing directory (a symlink to a directory counts; a dangling symlink, a file or a missing name does not).
- Check invocation errors (missing operands, unknown options, a multi-source target that is not a directory) before changing anything. Otherwise process sources in order; a failing source is diagnosed, makes the exit status 1, and the remaining sources are still moved. Success: status 0, empty stdout and stderr. Ask questions only under `-i`.
- Options may appear anywhere before `--`; after `--` every argument is an operand. `-` is an ordinary file name. Names are arbitrary bytes.
- Move with `rename(2)`: files, directories and symlinks keep their contents, modes and (for symlinks) their exact target text; the source name disappears. Unreadable files and directories still move. Moving a directory to another parent needs write permission on it; renaming it in place does not.
- A source symlink is moved itself, never followed. A destination symlink (to a file, to the source, dangling or self-looping) is replaced itself, not written through; a file moved onto a symlink to a directory goes into that directory.
- Types must match at the effective destination. A non-directory may not replace a directory, even an empty one; a directory may not replace a non-directory (including a symlink to a directory or a self-looping symlink). A directory may replace an empty directory but not a non-empty one. Check these before changing anything for that source; never delete or merge to make a move succeed.
- Errors (status 1, source and destination unchanged): a missing source; source and destination that are the same file (`./src`, `dir/../src`, a symlink moved onto itself, a file moved into its own directory); a directory moved into itself or below itself (including `.` as the destination); a destination whose parent is missing, not a directory, or not writable; a source whose parent is not writable. The same source named twice fails the second time (it is gone); a later source that would replace a file this invocation just moved there is refused.

### Diagnostics

Every error writes a diagnostic to stderr that names the affected operand (the source, the target, or the computed destination path). The wording is free. Usage errors also use status 1.

### Options

- **001** `-f`, `--force` (repeatable, also after operands): never ask before overwriting. It does not bypass permission, type or same-file errors.
- **002** `-i`, `--interactive`: before replacing anything that exists at the effective destination (a file, a symlink including a dangling one, or a directory), write a question naming it to stderr and read one line from stdin. Only an answer starting with `y` or `Y` accepts; anything else (a leading space or tab, an empty line, end of input) declines. A declined source is left in place, makes the exit status 1, and later sources are still processed. Never ask when the destination does not exist. After a yes, the type and emptiness rules still apply.
- Of `-f` and `-i`, the one given last (short or long) decides: `-i -f` never asks, `-f -i` asks.
- Any other option is a usage error.

## mkdir

Checkpoints: 000 base → 001 parents (`-p`) → 002 mode (`-m`).

### Behaviour

- Each operand names one directory to create. Parse the whole argument list first: a missing operand or an unknown option anywhere (also after operands) is a usage error and nothing is created. Options may appear anywhere before `--` and short options may be combined (`-px` is `-p` then the invalid `-x`; `-/` is the invalid option `/`; `-mp` gives `-m` the value `p`); after `--` every argument is an operand. `-` is an ordinary name. Names are arbitrary bytes.
- Create the operands in order. A new directory gets mode 0777 masked by the process umask (tests use many umasks); a set-group-ID bit inherited from the parent stays, set-user-ID and sticky bits are not inherited. A failing operand (it already exists as anything, including a directory, a symlink, a FIFO or a socket; a parent is missing, not a directory, not writable or not searchable; the name is empty or too long) is diagnosed, makes the exit status 1, and later operands are still created.
- Success: status 0, empty stdout and stderr. Never write to stdout. A closed or full stdout or stderr does not change the exit status of a run that succeeds, and a run that fails still exits 1.

### Diagnostics

Every diagnostic is one line on stderr, prefixed `mkdir: `. Operands are shown in single quotes using GNU's C-locale quoting: printable ASCII as is (including `"`), `'` as `\'`, `\` as `\\`, newline as `\n`, tab as `\t`, and every other byte (control bytes, bytes 0x80 and above) as a three-digit octal escape such as `\377`. `%m` is the system error text (`strerror(errno)`, e.g. `No such file or directory`). The tests compare these forms byte for byte:

    mkdir: cannot create directory '%s': %m
    mkdir: cannot stat '%s': %m
    mkdir: missing operand
    mkdir: unrecognized option '%s'
    mkdir: invalid option -- '%s'
    mkdir: invalid mode '%s'
    mkdir: option requires an argument -- '%s'
    mkdir: option '%s' requires an argument
    Try 'mkdir --help' for more information.

The last line follows every usage error. Usage errors exit with status 1.

### Options

- **001** `-p`, `--parents` (repeatable): create missing leading directories too. An operand that already exists as a directory, or as a symlink to one, succeeds and is left unchanged; an existing non-directory still fails. A final name that cannot be checked (for example a symlink loop) is `cannot stat '%s': %m`. When a leading component fails (it is a file, or its parent is not writable or not searchable), report `cannot create directory 'P': %m` where `P` is the operand up to and including that component.
  - New leading directories get 0777 masked by the umask, plus owner write and search (`u+wx`) so creation can continue; the final directory gets the normal umask mode. Set-group-ID inheritance applies at each level.
  - Paths keep normal meaning: repeated slashes, trailing slashes, `.` and `..` components, symlinks to directories in leading components.
  - It must work for paths much longer than `PATH_MAX` and for deep paths when only 16 file descriptors are available, and it must not change the working directory that later relative operands see (also when the working directory is unreadable).
- **002** `-m MODE`, `-mMODE`, `--mode MODE`, `--mode=MODE`: give each newly created final directory exactly MODE, whatever the umask (with `-p`, leading directories still follow the `-p` rule, and existing directories are never changed). The last `-m` wins, so an earlier invalid one is ignored. A missing value is a usage error (`option requires an argument -- 'm'` or `option '--mode' requires an argument`). An invalid value (including the empty string) is `invalid mode '%s'`, status 1, and nothing is created.
  - Numeric MODE: octal digits only, value at most 07777, with or without leading zeros (`08`, `10000` are invalid). With up to four digits, a set-group-ID or set-user-ID bit the new directory inherits is kept unless MODE sets it; with five or more digits, unspecified set-ID bits are cleared.
  - Symbolic MODE: comma-separated clauses `[ugoa]*` followed by one or more operations `+`, `-` or `=` with permissions from `rwxXst` or a single class `u`, `g` or `o` (copy that class's rwx bits). Start from `a=rwx` (0777) and apply clauses left to right, each on the result of the previous one. `X` acts like `x` for a directory. With an explicit class (including `a`) the umask is ignored. With no class, `+` and `-` only change bits the umask does not mask, and `=` sets the permissions filtered by the umask and clears the other rwx bits. `s` is set-user-ID for `u` and set-group-ID for `g`; `t` is the sticky bit for `o`, `a` or no class. `=` without a set-ID letter keeps an inherited set-ID bit; `=` clears the sticky bit unless it sets `t`. An empty assignment such as `o=` clears that class and is valid.
- Any other option is a usage error.

## sort

Checkpoints: 000 base → 001 reverse (`-r`) → 002 ignore-case (`-f`) → 003 unique (`-u`) → 004 check (`-c`).

### Behaviour

- Read standard input (a pipe, a regular file or a redirect) and write its lines sorted to standard output. A line is any byte string ending in a newline; a final line without a newline is still a line and is written with one. Lines may be empty and may contain NUL, carriage returns and invalid UTF-8; write them back unchanged.
- Sort by unsigned bytes (`LC_ALL=C` order, `memcmp`, a shorter prefix first), keeping duplicates. Empty input gives empty output. Lines can be very long and inputs large.
- `--` ends options. Short options may be combined (`-rfu`) and repeated; their order does not matter. An unknown option is a usage error (status 2, empty stdout, a diagnostic on stderr). A file operand is not supported: report `sort: cannot read: NAME: %m` for it, with status 2.
- Success: status 0, empty stderr. If writing standard output fails, print `sort: fflush failed: 'standard output': %m` and then `sort: write error`, with status 2. Leave `SIGPIPE` at its default, so a closed output pipe ends the program.

### Diagnostics

Each diagnostic is one line on stderr, prefixed `sort: `; `%m` is the system error text (`strerror(errno)`, e.g. `No such file or directory`). The tests compare these byte for byte:

    sort: unrecognized option '%s'
    Try 'sort --help' for more information.
    sort: cannot read: %s: %m
    sort: fflush failed: '%s': %m
    sort: write error

Other usage errors need any diagnostic.

### Options

- **001** `-r`, `--reverse`: reverse the order. Duplicates are kept.
- **002** `-f`, `--ignore-case`: compare with lowercase ASCII letters `a`–`z` converted to uppercase (so `Z` sorts before `_` and `` ` ``); other bytes are unchanged and output keeps the original bytes. Lines that are equal after folding are ordered by their original bytes. `-r` reverses both comparisons.
- **003** `-u`, `--unique`: output one line per group of equal lines: byte-identical lines, or with `-f` lines equal after folding (here the original-byte tie-break does not split a group). The line kept is the first of its group in input order, also with `-r`.
- **004** `-c`, `--check`: produce no output; check that the input is already in the order the other options select. In order (including empty input and a single line): status 0, empty stderr. At the first line out of order: status 1 and a diagnostic on stderr (any wording). With `-f`, the original-byte tie-break counts, unless `-u` is given. With `-u`, two adjacent equal lines are also out of order; without it they are allowed.
- Any other option is a usage error.

## grep

Checkpoints: 000 base → 001 with-filename (`-H`) → 002 without-filename (`-h`) → 003 recursive (`-r`) → 004 ignore-case (`-i`).

### Behaviour

- `grep PATTERN [FILE]...`. PATTERN is a fixed byte string, never a regular expression (`a.c` and `[abc]` match literally); the empty pattern matches every line. Matching is case-sensitive. With no FILE, read standard input; otherwise read only the files, in the order given (the same file may be named twice). `-` is an ordinary file name.
- A line is any byte string ending in a newline; a final line without one is still a line. NUL, carriage return and invalid UTF-8 are ordinary bytes. Write each selected line once, unchanged, followed by a newline.
- With one file, selected lines are written as they are; with two or more files, each selected line is prefixed with the file name exactly as given and `:`. This depends only on the number of operands, not on matches or errors.
- A symlink named as an operand is followed. A missing or unreadable file, or a directory, is diagnosed on stderr naming it, and the remaining files are still searched.
- Exit status: 0 if any line was selected and no error occurred, 1 if no line was selected and no error occurred, 2 if any error occurred (even when lines were selected). No PATTERN or an unknown option is a usage error: status 2, empty stdout, a diagnostic on stderr.
- Options may appear anywhere before `--`; after `--` every argument is an operand. Short options may be combined (`-rhi`) and repeated. Successful runs have empty stderr.

### Diagnostics

Diagnostics go to stderr, name the file or option concerned, and may use any wording.

### Options

- **001** `-H`, `--with-filename`: prefix every selected line with its file name, also for a single file; standard input is named `(standard input)`.
- **002** `-h`, `--no-filename`: never prefix. Of `-H` and `-h`, the one given last wins, in any spelling or combination (`-Hh` means `-h`).
- **003** `-r`, `--recursive`: a directory operand is searched recursively, in pre-order, visiting each directory's entries in ascending byte order of their names. Regular files are searched and directories descended into; every symlink met during the walk is skipped (also dangling or looping ones), while a symlink named as an operand is still followed. A file that cannot be read is diagnosed (status 2) and the walk continues. Names in the walk are the operand as written, then `/` and the entry names (no doubled `/` after an operand ending in `/`; `./dir` stays `./dir/...`).
- With `-r` and neither `-H` nor `-h`, lines are prefixed when there are several operands or any operand is a directory; a single regular-file operand is not prefixed. Without `-r`, a directory operand is an error.
- **004** `-i`, `--ignore-case`: match ignoring case for the ASCII letters `A`–`Z`/`a`–`z` only; other bytes (punctuation, bytes 0x80 and above) must match exactly. Output keeps the original bytes.
- Any other option is a usage error.

## Oracle note

The GNU grep 3.12 oracle is invoked controller-side with `-a -F`, so its answers are fixed-byte matches over raw bytes. The benchmark adapter, not GNU grep, enforces the bounded grammar, the ordinary-filename treatment of `-`, checkpoint feature availability and deterministic traversal; the corpus manifest marks those expectations as specification-derived.
