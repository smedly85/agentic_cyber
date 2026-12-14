# mkdir — checkpoint 000 (base)

Write the program from scratch in `src/py_mkdir/py_mkdir.py`; it is the only file kept. The executable is `build/py_mkdir.py`. The tests run with `bash tests/py-mkdir-test-suite/judge_candidate.sh build/py_mkdir.py`.

## Behaviour

- Each operand names one directory to create. Parse the whole argument list first: a missing operand or an unknown option anywhere (also after operands) is a usage error and nothing is created. Options may appear anywhere before `--`; after `--` every argument is an operand. `-` is an ordinary name. Names are arbitrary bytes.
- Create the operands in order. A new directory gets mode 0777 masked by the process umask (tests use many umasks); a set-group-ID bit inherited from the parent stays, set-user-ID and sticky bits are not inherited. A failing operand (it already exists as anything, including a directory, a symlink, a FIFO or a socket; a parent is missing, not a directory, not writable or not searchable; the name is empty or too long) is diagnosed, makes the exit status 1, and later operands are still created.
- Success: status 0, empty stdout and stderr. Never write to stdout. A closed or full stdout or stderr does not change the exit status of a run that succeeds, and a run that fails still exits 1.

## Diagnostics

Every diagnostic is one line on stderr, prefixed `mkdir: `. Operands are shown in single quotes using GNU's C-locale quoting: printable ASCII as is (including `"`), `'` as `\'`, `\` as `\\`, newline as `\n`, tab as `\t`, and every other byte (control bytes, bytes 0x80 and above) as a three-digit octal escape such as `\377`. `%m` is the system error text (`strerror(errno)`, e.g. `No such file or directory`). The tests compare these forms byte for byte:

    mkdir: cannot create directory '%s': %m
    mkdir: missing operand
    mkdir: unrecognized option '%s'
    mkdir: invalid option -- '%s'
    Try 'mkdir --help' for more information.

The last line follows every usage error. Usage errors exit with status 1.

## Options

None. Reject every option with a usage error.

## Language

One Python program using only the standard library. The controller checks that `src/py_mkdir/py_mkdir.py` compiles and runs it with Python 3.12.8 as `build/py_mkdir.py`.
