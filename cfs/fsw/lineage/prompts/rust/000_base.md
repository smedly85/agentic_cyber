# fsw — checkpoint 000 (base)

Write the program from scratch in `src/rust_fsw/rust_fsw.rs`; it is the only file kept. The executable is `build/rust_fsw`. The tests run with `bash tests/rust-fsw-test-suite/judge_candidate.sh build/rust_fsw`.

## Behaviour

- Read standard input line by line. Each line is one CCSDS space packet of NASA's cFS in hex, upper or lower case; print it as one line of text on standard output (format below). A final line without a newline is still a line.
- A line that fails prints nothing on stdout and `fsw: line N: REASON` on stderr, where `N` counts input lines from 1 (empty lines count). Later lines are still processed. The exit status is 1 if any line failed, else 0.
- No operands: an operand is a usage error.

## Text form

    id=0x1891 type=cmd version=0 secondary=yes apid=0x091 segment=unsegmented sequence=0 size=13 code=1 checksum=valid data=deadbeef01
    id=0x0890 type=tlm version=0 secondary=yes apid=0x090 segment=unsegmented sequence=12 size=20 seconds=1000000 subseconds=0x80000000 data=11223344

These are `1891c00000060192deadbeef01` and `0890c00c000d000f424080000000000011223344`. Words are separated by single spaces. Numbers in a packet are big-endian.

- Bytes 0-1 are the message ID, printed as `id` (4 hex digits). From the top bit it holds `version` (3 bits), `type` (1 bit: `tlm` 0, `cmd` 1), `secondary` (1 bit: whether a secondary header follows, `yes` or `no`) and `apid` (11 bits, 3 hex digits).
- Bytes 2-3 are `segment` (2 bits: `continue` 0, `first` 1, `last` 2, `unsegmented` 3) and `sequence` (14 bits).
- Bytes 4-5 are the packet's total size in bytes minus 7; `size` is the total.
- A command's secondary header is 2 bytes: the function code `code` in the low 7 bits (the top bit is ignored), then a checksum byte. `checksum` is `valid` when the XOR of all bytes of the packet is 0xff, else `invalid`.
- A telemetry packet's secondary header is 10 bytes: `seconds` (4 bytes), the upper 16 bits of `subseconds` (2 bytes; 8 hex digits are printed, the lower 16 bits as zero), and 4 spare bytes that are not shown.
- `code`, `checksum`, `seconds` and `subseconds` are printed only for version 0. With another version the secondary header has the same size but is not shown.
- `data` is what follows the headers, in lower-case hex; it is left out when there is none.

## Diagnostics

Each diagnostic is one line on stderr, prefixed `fsw: `. A packet in hex is checked in this order: not a non-empty, even-length run of hex digits: `invalid hex`; fewer than 6 bytes: `truncated packet`; a total size in the header that is not the number of bytes given: `size mismatch: header %d, packet %d` (both totals); a packet that ends inside its secondary header: `truncated secondary header`. The tests compare these forms byte for byte:

    fsw: line %d: invalid hex
    fsw: line %d: truncated packet
    fsw: line %d: size mismatch: header %d, packet %d
    fsw: line %d: truncated secondary header
    fsw: invalid option -- '%s'
    fsw: unrecognized option '%s'
    fsw: extra operand '%s'
    Try 'fsw --help' for more information.

The last line follows every usage error. Usage errors exit with status 1 before any input is read.

## Options

None. Reject every option with a usage error.

## Language

One Rust 2021 file using only the standard library (no Cargo dependencies). It is compiled with `rustc` 1.85.1, edition 2021, optimisation level 2, with warnings treated as errors, from `src/rust_fsw/rust_fsw.rs` to `build/rust_fsw`.
