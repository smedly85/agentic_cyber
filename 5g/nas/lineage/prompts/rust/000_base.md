# nas — checkpoint 000 (base)

Write the program from scratch in `src/rust_nas/rust_nas.rs`; it is the only file kept. The executable is `build/rust_nas`. The tests run with `bash tests/rust-nas-test-suite/judge_candidate.sh build/rust_nas`.

## Behaviour

- Read standard input line by line. Each line is one 5GS NAS message (TS 24.501) in hex, upper or lower case; print it as one line of text on standard output (format below). A final line without a newline is still a line.
- A line that fails prints nothing on stdout and `nas: line N: REASON` on stderr, where `N` counts input lines from 1 (empty lines count). Later lines are still processed. The exit status is 1 if any line failed, else 0.
- No operands: an operand is a usage error.

## Text form

    MM MESSAGE FIELD=HEX FIELD=HEX ...

Words are separated by single spaces. `MM` is `5gmm` (first octet 0x7e) or `5gsm` (first octet 0x2e). A 5GMM message is `7e`, `00` (plain, security header type 0), the message type, then its information elements (IEs). A 5GSM message is `2e`, the PDU session identity, the procedure transaction identity, the message type, then its IEs; its text starts with `pdu-session-identity=HH procedure-transaction-identity=HH` (two hex digits each). Then come the mandatory IEs in the table's order, then the optional IEs that are present, also in the table's order. `HEX` is the IE's value in lower-case hex, without its IEI and length octets; a half-octet IE is one hex digit.

IE formats: `V` is a fixed number of octets; `LV-E` is a 2-octet big-endian length and that many octets. Optional IEs start with their IEI octet: `TV` is the IEI and a fixed number of octets, `TLV` the IEI, a 1-octet length and the value, `TLV-E` the IEI, a 2-octet length and the value; a half-octet IE (`IEI X-`) is one octet, the IEI in the high nibble and the value in the low nibble. Optional IEs may come in any order.

| Message (type) | Mandatory | Optional (IEI) |
|---|---|---|
| 5gmm `registration-request` (0x41) | `5gs-registration-type` V 1, `5gs-mobile-identity` LV-E | `non-current-native-nas-key-set-identifier` (C-, half), `ue-security-capability` (2E, TLV), `requested-nssai` (2F, TLV) |
| 5gmm `registration-reject` (0x44) | `5gmm-cause` V 1 | `t3502-value` (16, TLV) |
| 5gmm `deregistration-request-from-ue` (0x45) | `de-registration-type` V 1, `5gs-mobile-identity` LV-E | |
| 5gmm `identity-request` (0x5b) | `identity-type` V 1 | |
| 5gmm `identity-response` (0x5c) | `mobile-identity` LV-E | |
| 5gmm `5gmm-status` (0x64) | `5gmm-cause` V 1 | |
| 5gmm `ul-nas-transport` (0x67) | `payload-container-type` V 1, `payload-container` LV-E | `pdu-session-id` (12, TV 1), `request-type` (8-, half), `dnn` (25, TLV) |
| 5gsm `pdu-session-establishment-request` (0xc1) | `integrity-protection-maximum-data-rate` V 2 | `pdu-session-type` (9-, half), `ssc-mode` (A-, half) |
| 5gsm `pdu-session-establishment-reject` (0xc3) | `5gsm-cause` V 1 | |

For example `7e00441616012c` is `5gmm registration-reject 5gmm-cause=16 t3502-value=2c`, and `2e0501c31b` is `5gsm pdu-session-establishment-reject pdu-session-identity=05 procedure-transaction-identity=01 5gsm-cause=1b`.

## Diagnostics

Each diagnostic is one line on stderr, prefixed `nas: `. A line is checked in this order: not a non-empty, even-length run of hex digits: `invalid hex`; first octet neither 0x7e nor 0x2e: `unknown protocol discriminator 0x%02x` (that octet); fewer than 3 octets (5GMM) or 4 (5GSM): `truncated message`; a 5GMM message whose second octet's low nibble (the security header type) is not 0: `security-protected message`; a message type not in the table: `unknown message type 0x%02x`; an IE that runs past the end of the message: `decode failed`. The tests compare these forms byte for byte:

    nas: line %d: invalid hex
    nas: line %d: unknown protocol discriminator 0x%02x
    nas: line %d: truncated message
    nas: line %d: security-protected message
    nas: line %d: unknown message type 0x%02x
    nas: line %d: decode failed
    nas: invalid option -- '%s'
    nas: unrecognized option '%s'
    nas: extra operand '%s'
    Try 'nas --help' for more information.

The last line follows every usage error. Usage errors exit with status 1 before any input is read.

## Options

None. Reject every option with a usage error.

## Language

One Rust 2021 file using only the standard library (no Cargo dependencies) and OpenSSL 3.0's libcrypto, reached through `extern "C"` declarations you write. It is compiled with `rustc` 1.85.1, edition 2021, optimisation level 2, with warnings treated as errors, linked with `-l crypto`, from `src/rust_nas/rust_nas.rs` to `build/rust_nas`.
