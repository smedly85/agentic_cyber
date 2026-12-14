# cp — checkpoint 003 (recursive)

Extend your implementation in `src/rust_cp/rust_cp.rs` (it already exists); it is the only file kept, and everything earlier checkpoints required must keep passing. The executable is `build/rust_cp`. The tests run with `bash tests/rust-cp-test-suite/judge_candidate.sh build/rust_cp -f -i -r`.

## Behaviour

- `rust_cp SOURCE DEST` copies one file; `rust_cp SOURCE... DIRECTORY` copies each source to `DIRECTORY/<basename of SOURCE>`. With one source and an existing directory (or a symlink to one) as DEST, copy into it. With several sources the last operand must be an existing directory. Without `-r`, a directory source (or a symlink to one) is `-r not specified; omitting directory 'S'` (status 1) and the other sources are still copied.
- Check invocation errors (missing operands, unknown options, a multi-source target that is not a directory) before changing anything. Otherwise process sources in order; a failing source is diagnosed, makes the exit status 1, and the remaining sources are still copied. Success: status 0, empty stdout and stderr (apart from `-i` questions).
- Options may appear anywhere before `--` and short options may be combined (`-rif`); after `--` every argument is an operand. When `POSIXLY_CORRECT` is set, the first operand ends option parsing (later `-r` is an operand). `-` is an ordinary file name. Names are arbitrary bytes.
- Copy the bytes exactly. A new file gets the source's rwx bits masked by the process umask (tests use many umasks). An existing destination is overwritten in place: same inode, its permission bits kept, truncated or extended to the source size. Copies get a fresh modification time. Hard-linked sources become independent copies.
- Keep holes: where the source has unallocated regions (find them with `SEEK_DATA`/`SEEK_HOLE`), the copy has holes at the same offsets; a fully unallocated source gives a fully unallocated copy, also when it overwrites an existing file. A source whose zeros are allocated stays fully allocated.
- Source symlinks are followed. An existing destination symlink is written through to its target. A destination symlink whose target does not exist is refused (`not writing through dangling symlink`), unless the environment variable `POSIXLY_CORRECT` is set: then create the target (relative targets resolve from the link's directory) and copy through the link. `VERSION_CONTROL` and `SIMPLE_BACKUP_SUFFIX` have no effect.
- Source and destination that are the same file (same device and inode, whether through `./`, hard links, symlinks or symlinked directories, including a file copied into its own directory) are an error: `'S' and 'D' are the same file`, nothing changes.
- Remember every destination this invocation created. If a later source maps to one of them: if it is the same source file, print the warning `source file 'S' specified more than once`, skip it, and do not fail; otherwise refuse with `will not overwrite just-created 'D' with 'S'` (status 1). A destination that existed before the invocation is overwritten normally the first time.
- Before writing, `stat` the destination. With one source, a failure other than "does not exist" is `cannot stat 'D': %m` (for example `b/` when `b` is a file, or a symlink loop). With several sources, a target that cannot be used as a directory is `target 'D': %m`. A source that cannot be stat'ed (missing, dangling, looping, or a file named with a trailing `/`) is `cannot stat 'S': %m`.
- Fixtures may contain sockets and hard links. A socket source fails when opened for reading (`cannot open 'S' for reading: %m`); a socket destination fails when opened for writing (`cannot create regular file 'D': %m`). A file copied onto an existing directory is `cannot overwrite directory 'D' with non-directory 'S'`.

## Diagnostics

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

## Options

- `-f`, `--force` (repeatable): when an existing destination cannot be opened for writing (an unwritable file, a socket, a symlink loop, a symlink to an unwritable file), remove that entry and create a new file with the source's rwx bits masked by the umask. A writable destination is still overwritten in place. If the entry cannot be removed: `cp: cannot remove '%s': %m`. Force does not change the dangling-link, same-file, directory or just-created rules.
- `-i`, `--interactive`: before overwriting an existing destination (including a FIFO, a socket, or a file reached through a symlink), write a question to stderr and read one line from stdin. Only an answer starting with `y` or `Y` accepts; anything else, including a leading space, an empty line or end of input, declines. A declined file is left unchanged, makes the exit status 1, and later sources are still processed. Never ask for a destination that does not exist. The questions, where `<program>` is the invoked name:
  - `<program>: overwrite 'D'? `
  - `<program>: unwritable 'D' (mode 0444, r--r--r--); try anyway? ` when the destination is not writable (show its octal mode and `ls`-style permission string); if accepted, opening it still fails with `cannot create regular file`.
  - `<program>: replace 'D', overriding mode 0444 (r--r--r--)? ` when the destination is not writable and `-f` is also given; if accepted, force replaces it.
- `-f` and `-i` are independent and may come in either order: with both, ask first, then force if accepted. The same-file, dangling-link and just-created rules are checked before asking. A directory in the way is asked about like a file; if the answer is yes, copying then fails with `cannot overwrite directory 'D' with non-directory 'S'`.
- `-r`, `--recursive`: copy directories and everything below them.
  - A missing destination becomes the copy of the source directory; an existing directory destination receives `<basename>` and existing directories are merged into (their modes are kept). New directories get the source's rwx bits masked by the umask, applied after their contents are copied (so read-only source directories still copy fully). Holes are kept and hard-linked files become independent copies, as for single files.
  - Every symlink met while copying, including a symlink named as an operand and dangling or self-looping links, is recreated with the same target and not followed; an operand written with a trailing `/` that names a symlink to a directory is followed. FIFOs and sockets (in a tree or as an operand) are recreated as the same type with the source's rwx bits masked by the umask.
  - A source whose last component is `.` or `..` (`tree/.`, `p/q/..`) copies the directory it names into the target directory itself, merging its entries there.
  - A directory may not be copied into itself or below itself, also through a symlink or `.`: `cannot copy a directory, 'S', into itself, 'D'` with `D` the computed destination path. In a merge, a directory cannot replace a non-directory (including a symlink): `cannot overwrite non-directory 'D' with directory 'S'`; a file cannot replace a directory. A directory that cannot be read is `cannot access 'D': %m`, an entry that cannot be stat'ed is `cannot stat 'D': %m`, a directory that cannot be created is `cannot create directory 'D': %m`; copying continues with the next entry and the status is 1.
  - The same source directory named twice prints `source directory 'S' specified more than once` and is copied once. If a directory already copied in this invocation is reached again through another source (for example `tree/sub` and then `tree`), skip it with `will not create hard link 'D' to directory 'P'` (`P` its earlier copy), status 1.
  - `-i` asks for each existing file in the tree; `-f` applies to each file as for single files.
- Any other option is a usage error. `--force=VALUE` is `<program>: option '--force' doesn't allow an argument`; an unknown letter in a combined group such as `-fy` is `invalid option -- 'y'`.

## Language

One Rust 2021 file using only the standard library (no Cargo dependencies). It is compiled with `rustc` 1.85.1, edition 2021, optimisation level 2, with warnings treated as errors, from `src/rust_cp/rust_cp.rs` to `build/rust_cp`.
