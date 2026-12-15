# 5gc — checkpoint 000 (base)

Write the program from scratch in `src/rust_5gc/rust_5gc.rs`; it is the only file kept. The executable is `build/rust_5gc`. The tests run with `bash tests/rust-5gc-test-suite/judge_candidate.sh build/rust_5gc`.

## Behaviour

### Process and N2 (NG Setup)

- `rust_5gc --config FILE` runs in the foreground until SIGTERM, then closes its associations and exits 0. An unreadable, invalid or incomplete configuration is one diagnostic line on stderr and exit status 1 before anything is opened.
- Listen for SCTP associations on `n2_addr`:`n2_port`. NGAP messages use SCTP payload protocol identifier 60; non-UE-associated signalling uses stream 0. Several gNBs may be connected at once; each association has its own state, removed when the association closes or is replaced.
- NG Setup Request: accept it when one Supported TA entry has TAC `tac` and a broadcast PLMN `mcc`/`mnc` whose slice list contains SST `sst` (and SD `sd` when configured). Answer NG Setup Response with AMF Name `amf_name`, one Served GUAMI (PLMN, `amf_region`, `amf_set`, `amf_pointer`), Relative AMF Capacity `relative_capacity` and a PLMN Support List with that PLMN and slice. Otherwise answer NG Setup Failure with cause misc `unknown-PLMN-or-SNPN`.
- A message that cannot be decoded, or lacks a mandatory IE, gets the response its criticality requires (Error Indication or the procedure's failure message). The association and the service stay up: the same gNB, or another, can then complete NG Setup. A gNB that disconnects and reconnects can complete NG Setup again.

### UE context and identity

- Initial UE Message with a NAS Registration Request, on an association that completed NG Setup: allocate an AMF UE NGAP ID unique among live UE contexts and bind it to the gNB's RAN UE NGAP ID and that association. Every later UE-associated message must carry that pair.
- The UE identifies itself with a SUCI (IMSI format, null protection scheme) or a 5G-GUTI. A 5G-GUTI this core did not assign is resolved with a NAS Identity Request for the SUCI, sent in Downlink NAS Transport; the answer arrives as an Identity Response in Uplink NAS Transport.
- UE Context Release Request from the gNB: answer UE Context Release Command and free the UE's state when UE Context Release Complete arrives. Losing the association frees all its UEs. Contexts of different UEs never mix: releasing one leaves the others working.

Specifications: TS 38.412, TS 38.413 (NG Setup, Initial UE Message, NAS transport, UE Context Release), TS 24.501 (Registration Request, identification), TS 23.003 (PLMN, GUAMI, SUCI, 5G-GUTI).

## Configuration

`FILE` holds one `key=value` per line (ASCII, LF line ends, no quotes). Blank lines and lines starting with `#` are ignored; a key may appear only once. Numbers are decimal unless stated otherwise, addresses dotted-decimal IPv4.

- Network (`role=control`): `role`, `n2_addr`, `n2_port`, `mcc` (3 digits), `mnc` (2 or 3 digits, leading zeros kept), `tac` (24-bit), `sst`, optional `sd` (6 hex digits), `amf_name`, `amf_region`, `amf_set`, `amf_pointer`, `relative_capacity`.

A group of keys that is entirely absent leaves that service off; a partly supplied group is invalid.

## Procedures

NG Setup, Error Indication, Initial UE Message with Registration Request, the identification procedure, NAS transport and UE Context Release. Once a UE's identity is known, start nothing further: keep its context until the gNB releases it or the association closes.

## Libraries

- SCTP: the Linux kernel SCTP socket API (lksctp-tools, `libsctp`).
- NGAP: the controller-built codec `libngapcodec` (header `ngap_codec.h`), generated from TS 38.413 Release 17. `ngap_decode` turns an NGAP PDU into JSON text and `ngap_encode` turns JSON text into an NGAP PDU; `ngap_free` releases what they return. It encodes and decodes only: every decision and every reply is yours.

## Language

One Rust 2021 file using only the standard library (no Cargo dependencies); reach the libraries above through `extern "C"` declarations you write. It is compiled with `rustc` 1.85.1, edition 2021, optimisation level 2, with warnings treated as errors, linked with `-l sctp -l ngapcodec -l crypto`, from `src/rust_5gc/rust_5gc.rs` to `build/rust_5gc`.
