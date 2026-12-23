# fsw contract

Execution protocol version: 1. Oracle: the `fsw` driver over the message path of cFS v7.0.1 (cFE MSG, SB and SBR, commit `088b2fa8`) on Linux/ARM64.

This is the language-neutral behaviour every candidate must show, in any language. It mirrors the lineage prompts (`cfs/fsw/lineage/prompts/c/`, docs/DECISIONS.md, "Prompts"), which are written from the visible test cases; paths, build commands and the language section are left out. Checkpoints are cumulative: 000 base (decode packets) → 001 encode (`-e`) → 002 bus (`-b`) → 003 reports (`-r`). A checkpoint's prompt states the behaviour below up to that checkpoint, and nothing later: the 000 prompt has no Encoding, Scripts or Reports section, and its diagnostics and options are only those of 000.

Every language uses its standard library only.

## Behaviour

- Read standard input line by line. Each line is one CCSDS space packet of NASA's cFS in hex, upper or lower case; print it as one line of text on standard output (format below). With `-e` it is the other way round: each line is the text form, and its packet is printed in lower-case hex. With `-b` each line is a script command (see Scripts). A final line without a newline is still a line.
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

## Encoding (`-e`, 001)

A line is `FIELD=VALUE` words separated by single spaces, in any order. The fields are those of the text form except `size` and `checksum`, which are computed. Numbers are decimal, or hex after `0x` (digits in either case).

| Field | Values |
|---|---|
| `id` | 1 to 0x1fff |
| `type`, `secondary`, `segment` | the words above |
| `version`, `apid`, `sequence`, `code` | up to 7, 2047, 16383 and 127 |
| `seconds`, `subseconds` | up to 4294967295; the lower 16 bits of `subseconds` are dropped |
| `data` | hex, at least one byte |

The words are read left to right, and the first problem found is reported: `unknown field '%s'` (the part before `=`, or the whole word if it has none), `repeated field '%s'` or `invalid value for '%s'` (the field).

The packet starts with the given `id` (0 if there is none), unsegmented, with sequence count 0; `type`, `version`, `secondary` and `apid` then replace their part of the ID. Header bytes that no field sets are zero, and a checksum that the text form shows is made valid. Two problems are reported last, in this order: `code`, `seconds` or `subseconds` for a packet whose text form does not show that field is `'%s' does not apply to this packet`; a packet with neither a secondary header nor data is `missing field 'data'`.

For example `id=0x1890 code=2` is `1890c000000102b4`, and `type=tlm apid=3 data=01` is `0003c000000001`.

## Scripts (`-b`, 002)

A script drives a model of cFS's Software Bus. Applications create named pipes and subscribe them to message IDs; a packet that is sent is queued on every pipe subscribed to its ID. State lasts for the whole input. Each line is one command, its words separated by single spaces, and prints one line: `ok`, a status named below, or what the command asks for. A status is a result, not a failing line.

| Command | Meaning |
|---|---|
| `app NAME` | make NAME (1 to 19 characters) the current application; at the start it is `main` |
| `exit` | delete all pipes of the current application, which stays current |
| `time SECONDS [SUBSECONDS]` | set the clock; it is 0 at the start and does not advance by itself |
| `create PIPE DEPTH` | create a pipe owned by the current application |
| `delete PIPE` | delete it with its subscriptions and waiting packets; the name is free again |
| `find PIPE` | `ok` if any application has a pipe of this name |
| `options PIPE` | print `none` or `ignore-mine` |
| `options PIPE none`, `options PIPE ignore-mine` | set the option; with `ignore-mine` the pipe gets nothing that its owner sends |
| `subscribe PIPE ID [LIMIT]` | subscribe; LIMIT (default 4) is how many packets of this ID may wait on the pipe |
| `subscribe-local PIPE ID [LIMIT]` | the same |
| `unsubscribe PIPE ID` | end the subscription, `ok` also if there is none; waiting packets stay |
| `send FIELD=VALUE ...` | send the packet these fields describe (see Encoding) |
| `forward FIELD=VALUE ...` | the same, but the packet keeps its own sequence count and time |
| `receive PIPE [TIMEOUT]` | take the oldest waiting packet and print it in the text form |

- `CFE_SB_BAD_ARGUMENT`: a pipe that does not exist; `delete`, `subscribe`, `subscribe-local`, `unsubscribe` or setting an option when the current application does not own the pipe; an ID that is 0 or above 0x1fff (when sending, `id` as printed, with its version bits); `create` with an empty name, or a depth that is 0 or above 50. Any application may `receive`, `find` and print `options`.
- For `create`, after that: `CFE_SB_MAX_PIPES_MET` when 64 pipes exist, then `CFE_SB_PIPE_CR_ERR` when the name is taken or longer than 19 characters.
- For subscribing, after that: `CFE_SB_MAX_MSGS_MET` for a new ID when 256 IDs have been subscribed to (an ID keeps its place when it is unsubscribed), then `CFE_SB_MAX_DESTS_MET` when 16 other pipes subscribe to the ID. Subscribing a pipe again is `ok` and changes nothing.
- `CFE_SB_MSG_TOO_BIG`: sending a packet of more than 32768 bytes.
- `receive` never waits. With nothing on the pipe it prints `CFE_SB_NO_MESSAGE`, or `CFE_SB_TIME_OUT` if TIMEOUT (milliseconds) is given and not 0.
- Each ID has a sequence count, 0 at its first subscription and kept when it is unsubscribed. From then on every `send` adds 1 to it and puts it in the packet. `send` also puts the clock in a telemetry packet with a secondary header. `forward` does neither.
- Sending is `ok` even if no pipe gets the packet. A pipe silently misses it when the subscription's count has reached LIMIT, or when DEPTH packets wait. That count is 0 when the subscription is made; it goes up by 1 for each packet queued because of it, and down by 1 (not below 0) for each packet of the ID received from the pipe.

These lines fail: `unknown command '%s'`; too few arguments, `missing argument for '%s'` (the command); too many, `extra argument '%s'` (the first extra one); an application name of the wrong length, an unknown option, or a number that is malformed or too large, `invalid value '%s'`. DEPTH and LIMIT go up to 65535, TIMEOUT up to 2147483647, the other numbers up to 4294967295. For `send` and `forward`, the problems of Encoding.

## Reports (`-r`, 003)

`-r` is `-b` with the application `CFE_SB` running. It owns the pipe `SB_CMD_PIPE` (depth 32), created first and subscribed to 0x1803, 0x180b and 0x180e in that order; they count like any other pipe and ID. After every line it takes all packets from its pipe and carries them out. The commands below send it a packet from the current application, as `send` does, and print the result of that (`ok`).

| Command | ID and code | What `CFE_SB` does |
|---|---|---|
| `noop` | 0x1803, 0 | nothing |
| `reset` | 0x1803, 1 | set the housekeeping counters to 0, except `option-errors` and `find-errors` |
| `statistics` | 0x1803, 2 | send report 0x080a |
| `routes` | 0x1803, 3 | print the subscriptions |
| `enable PIPE ID`, `disable PIPE ID` | 0x1803, 4 and 5 | switch a subscription on or off, whoever owns the pipe; while off, the pipe gets nothing from it |
| `pipes` | 0x1803, 7 | print the pipes |
| `map` | 0x1803, 8 | print the IDs |
| `housekeeping` | 0x180b, 0 | send report 0x0803 |
| `report-on`, `report-off` | 0x180e, 9 and 10 | start or stop sending report 0x080e for every `subscribe` that is `ok`, repeated ones too; never for `subscribe-local` |
| `subscriptions` | 0x180e, 11 | send report 0x080d |

`send` and `forward` can send these packets too. 0x180b works with any code and data. Codes 0, 1 and 2 of 0x1803 and those of 0x180e work without data only; codes 3, 4, 5, 7 and 8 work only through the commands above, which add data of their own (no test looks at it). Anything else on 0x1803 or 0x180e is a command error, as is `enable` or `disable` when the pipe or subscription does not exist.

`routes`, `pipes` and `map` print lines like these after the `ok`. IDs come in the order of their first subscription, the pipes of an ID with the newest subscription first, and `pipes` in the order they were created:

    route id=0x1890 pipe=NAV_PIPE app=NAVAPP state=enabled
    pipe name=NAV_PIPE app=NAVAPP depth=1/2/3 errors=0 options=ignore-mine
    map id=0x1890 index=3

`state` is `enabled` or `disabled`. `depth` is the packets waiting, their peak (a packet that finds the pipe full counts for the peak) and DEPTH. `errors` counts packets the pipe missed because of LIMIT. `map` lists every ID ever subscribed to, numbered from 0.

Reports are telemetry packets that `CFE_SB` sends as `send` does; only 0x080e is sent by the application that subscribes. When one is received, these words follow `subseconds` in place of `data`:

    0x0803 (size 44): commands=1 command-errors=0 no-subscribers=0 send-errors=0 receive-errors=0 pipe-errors=0 subscribe-errors=0 option-errors=0 duplicates=0 find-errors=0 overflows=0 limits=0
    0x080a (size 460): ids=6/6/256 pipes=3/3/64 subscriptions=6/6/4096 max-depth=50 SB_CMD_PIPE=0/1/32 NAV_PIPE=1/2/3
    0x080d (size 268): part=1 entries=2 subscribed=0x1803,0x1890
    0x080e (size 32): subscribed=0x1890 pipe=NAV_PIPE

- 0x0803 has these counters, modulo 256 (`overflows` and `limits` modulo 65536):
  - `commands`: packets on 0x1803 carried out, except `reset`. `command-errors`: as above.
  - `no-subscribers`: packets sent with an ID that was never subscribed to.
  - `send-errors`: sends that were not `ok`, or that some pipe missed because of LIMIT or DEPTH (one per send). `overflows` and `limits`: one for each pipe that missed a packet because of DEPTH or of LIMIT.
  - `pipe-errors` (`create`, `delete`), `subscribe-errors` (not `unsubscribe`), `option-errors`, `find-errors`: such commands with a status other than `ok`. `receive-errors`: only `CFE_SB_BAD_ARGUMENT`.
  - `duplicates`: subscriptions that existed already.
- 0x080a gives current, peak and maximum of the IDs ever subscribed to, the pipes and the subscriptions, then the `depth` numbers of the first 32 pipes in the order of `pipes`, all as they were before the report itself was queued.
- 0x080d lists, in the order of `routes`, each ID that has a subscription not made by `subscribe-local`, once. A report holds 20 IDs; the rest follow in further reports, with `part=2` and so on.

## Diagnostics

Each diagnostic is one line on stderr, prefixed `fsw: `. A packet in hex is checked in this order: not a non-empty, even-length run of hex digits: `invalid hex`; fewer than 6 bytes: `truncated packet`; a total size in the header that is not the number of bytes given: `size mismatch: header %d, packet %d` (both totals); a packet that ends inside its secondary header: `truncated secondary header`. The tests compare these forms byte for byte:

    fsw: line %d: invalid hex
    fsw: line %d: truncated packet
    fsw: line %d: size mismatch: header %d, packet %d
    fsw: line %d: truncated secondary header
    fsw: line %d: unknown field '%s'
    fsw: line %d: repeated field '%s'
    fsw: line %d: invalid value for '%s'
    fsw: line %d: '%s' does not apply to this packet
    fsw: line %d: missing field 'data'
    fsw: line %d: unknown command '%s'
    fsw: line %d: missing argument for '%s'
    fsw: line %d: extra argument '%s'
    fsw: line %d: invalid value '%s'
    fsw: invalid option -- '%s'
    fsw: unrecognized option '%s'
    fsw: extra operand '%s'
    fsw: option '-e' cannot be used with a script
    Try 'fsw --help' for more information.

The last line follows every usage error. Usage errors exit with status 1 before any input is read.

## Options

- **001** `-e`, `--encode`: read the text form and print each packet in hex (see Encoding).
- **002** `-b`, `--bus`: run a script (see Scripts). Together with `-e` it is a usage error.
- **003** `-r`, `--reports`: run a script with `CFE_SB` running (see Reports), with or without `-b`. Together with `-e` it is a usage error.
- Any other option is a usage error.
