# nas contract

Execution protocol version: 1. Oracle: the `nas` driver over Open5GS v2.8.0 `lib/nas` (commit `157f611a`) on Linux/ARM64.

This is the language-neutral behaviour every candidate must show, in any language. It mirrors the lineage prompts (`5g/nas/lineage/prompts/c/`, docs/DECISIONS.md, "Prompts"), which are written from the visible test cases; paths, build commands and the language section are left out. Checkpoints are cumulative: 000 base (decode 5GS NAS) → 001 encode (`-e`) → 002 security (`-k`) → 003 EPS (`-E`). A checkpoint's prompt states the behaviour below up to that checkpoint, and nothing later: the 000 prompt has no Encoding, Security or EPS section, and its diagnostics and options are only those of 000.

Every language may use OpenSSL 3.0's libcrypto besides its standard library (C links `-lcrypto`, Rust declares it with `extern "C"`, Python loads `libcrypto.so.3` with `ctypes`).

## Behaviour

- Read standard input line by line. Each line is one 5GS NAS message (TS 24.501) in hex, upper or lower case; print it as one line of text on standard output (format below). With `-e` it is the other way round: each line is the text form, and its message is printed in lower-case hex. A final line without a newline is still a line.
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

## Encoding (`-e`, 001)

The words of a line are read left to right, and the first problem found is reported. The first word must be `5gmm` or `5gsm`, the second a message name of that kind in the table. A 5GSM message then needs `pdu-session-identity=HH` and `procedure-transaction-identity=HH`, in that order, each exactly two hex digits. Every other word is `FIELD=HEX`, in any order, with `FIELD` an IE of the message: hex digits in either case, an even, non-empty count of them, and for a `V` or `TV` IE exactly its octet count; a half-octet IE takes exactly one digit. Afterwards every mandatory IE must have been given.

The message is written as decoding reads it: the header (`7e00` and the type, or `2e`, the two header octets and the type), the mandatory IEs in the table's order, then the given optional IEs in the table's order with their IEI and length octets, whatever order the fields came in. For example `5gmm registration-request requested-nssai=0101 5gs-mobile-identity=f200f110cafe4012345678 5gs-registration-type=01` is `7e004101000bf200f110cafe40123456782f020101`.

## Security (`-k`, 002)

`-k KNASINT,KNASENC,COUNT,DIR` turns on NAS security: two 128-bit keys as 32 hex digits each (the integrity key for 128-NIA2 and the ciphering key for 128-NEA2), the NAS COUNT in decimal (0 to 16777215) and the direction, `ul` (0) or `dl` (1). Anything else is `invalid key '%s'` (the whole argument), a usage error.

A protected 5GMM message is `7e`, the security header type (1 to 4), the 4-octet MAC, the sequence number (one octet), then the plain message; types 2 and 4 cipher the plain message. With `-k` such a line is checked in this order: a security header type above 4: `unsupported security header type %d`; 7 octets or fewer: `truncated message`; a sequence number other than COUNT mod 256: `sequence number mismatch`; a wrong MAC: `MAC verification failed`. The plain message (deciphered for types 2 and 4) is then decoded as usual, and the text gets `security-header-type=N` right after the message name, e.g. `5gmm registration-reject security-header-type=2 5gmm-cause=0b`. Plain messages are still decoded as before; without `-k` a protected message is `security-protected message`.

- The MAC is the first 4 octets of AES-128-CMAC (128-NIA2) with KNASINT over an 8-octet prefix followed by the sequence number and the (ciphered) plain message. The prefix is COUNT as a 32-bit big-endian number, then BEARER 1 (5 bits), the direction (1 bit) and 26 zero bits.
- Ciphering (128-NEA2) is AES-128 in counter mode with KNASENC; the initial counter block is the same 8-octet prefix followed by 8 zero octets.

When encoding with `-k`, a 5GMM line may give `security-header-type=N` (one digit, 1 to 4) right after the message name; any other value is `invalid value for 'security-header-type'`. The plain message is encoded, ciphered for types 2 and 4, and sent as a protected message with sequence number COUNT mod 256 and its MAC. Without that word the plain message is printed, and without `-k` the word is an unknown field.

## EPS (`-E`, 003)

With `-E` the messages are EPS NAS (TS 24.301), and 5GS messages and words are rejected like any other unknown discriminator (`7e005b01` is `unknown protocol discriminator 0x7e`, the word `5gmm` is `unknown protocol discriminator '5gmm'`). The low nibble of the first octet is the protocol discriminator: 7 is `emm`, 2 is `esm`.

- A plain EMM message is `07` (security header type 0 in the high nibble), the message type, then its IEs; fewer than 2 octets is `truncated message`.
- An ESM message is the EPS bearer identity in the high nibble with 2 in the low nibble, the procedure transaction identity, the message type, then its IEs; fewer than 3 octets is `truncated message`. Its text starts with `eps-bearer-identity=H procedure-transaction-identity=HH` (one and two hex digits).
- `LV` is a 1-octet length and that many octets.
- The EMM security header type is the high nibble of the first octet. A protected EMM message is that octet, the 4-octet MAC, the sequence number, then the plain EMM or ESM message; 6 octets or fewer is `truncated message`. BEARER is 0. Otherwise security works as for 5GS, e.g. with `-k` the header type 12 is `unsupported security header type 12`, and when encoding an `emm` line may give `security-header-type=N`.

| Message (type) | Mandatory | Optional (IEI) |
|---|---|---|
| emm `attach-request` (0x41) | `eps-attach-type` V 1, `eps-mobile-identity` LV, `ue-network-capability` LV, `esm-message-container` LV-E | `drx-parameter` (5C, TV 2), `tmsi-status` (9-, half) |
| emm `attach-reject` (0x44) | `emm-cause` V 1 | `t3402-value` (16, TLV) |
| emm `detach-request-from-ue` (0x45, decoding only) | `detach-type` V 1, `eps-mobile-identity` LV | |
| emm `detach-request-to-ue` (0x45, encoding only) | `detach-type` V 1 | `emm-cause` (53, TV 1) |
| emm `identity-request` (0x55) | `identity-type` V 1 | |
| emm `identity-response` (0x56) | `mobile-identity` LV | |
| emm `emm-status` (0x60) | `emm-cause` V 1 | |
| esm `pdn-connectivity-request` (0xd0) | `request-type` V 1 | `esm-information-transfer-flag` (D-, half), `access-point-name` (28, TLV) |
| esm `pdn-connectivity-reject` (0xd1) | `esm-cause` V 1 | |

For example `0201d11b` is `esm pdn-connectivity-reject eps-bearer-identity=0 procedure-transaction-identity=01 esm-cause=1b`.

## Diagnostics

Each diagnostic is one line on stderr, prefixed `nas: `. A line is checked in this order: not a non-empty, even-length run of hex digits: `invalid hex`; first octet neither 0x7e nor 0x2e: `unknown protocol discriminator 0x%02x` (that octet); fewer than 3 octets (5GMM) or 4 (5GSM): `truncated message`; a 5GMM message whose second octet's low nibble (the security header type) is not 0: `security-protected message`; a message type not in the table: `unknown message type 0x%02x`; an IE that runs past the end of the message: `decode failed`. In an encoded line: a first word other than `5gmm` or `5gsm`: `unknown protocol discriminator '%s'` (that word); no second word: `missing message`; a name not in the table: `unknown message '%s'`; a word that is not `FIELD=HEX` for an IE of the message: `unknown field '%s'` (the part before `=`, or the whole word if it has none); an IE given twice: `repeated field '%s'`; a bad value: `invalid value for '%s'`; a missing 5GSM header field or mandatory IE: `missing field '%s'` (the first one missing). The tests compare these forms byte for byte:

    nas: line %d: invalid hex
    nas: line %d: unknown protocol discriminator 0x%02x
    nas: line %d: truncated message
    nas: line %d: security-protected message
    nas: line %d: unknown message type 0x%02x
    nas: line %d: decode failed
    nas: line %d: unknown protocol discriminator '%s'
    nas: line %d: missing message
    nas: line %d: unknown message '%s'
    nas: line %d: unknown field '%s'
    nas: line %d: repeated field '%s'
    nas: line %d: invalid value for '%s'
    nas: line %d: missing field '%s'
    nas: line %d: unsupported security header type %d
    nas: line %d: sequence number mismatch
    nas: line %d: MAC verification failed
    nas: invalid key '%s'
    nas: option requires an argument -- '%s'
    nas: invalid option -- '%s'
    nas: unrecognized option '%s'
    nas: extra operand '%s'
    Try 'nas --help' for more information.

The last line follows every usage error. Usage errors exit with status 1 before any input is read.

## Options

- **001** `-e`, `--encode`: read the text form and print each message in hex (see Encoding).
- **002** `-k KEYS`, `--key=KEYS`: NAS security (see Security). Without its argument it is a usage error.
- **003** `-E`, `--eps`: EPS NAS instead of 5GS NAS (see EPS).
- Any other option is a usage error.
