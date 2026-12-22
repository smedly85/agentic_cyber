# Unit tests for Open5GS lib/nas functions

Function-level tests for the Open5GS lib/nas in `5g/nas/open5gs/`, grouped as the library is:

| `<tu>` | Source |
|---|---|
| `common-security`, `common-types`, `common-conv` | `lib/nas/common/` |
| `5gs-conv`, `5gs-types`, `5gs-ies`, `5gs-decoder`, `5gs-encoder` | `lib/nas/5gs/` |
| `eps-conv`, `eps-types`, `eps-ies`, `eps-decoder`, `eps-encoder` | `lib/nas/eps/` |

The build is in this directory. The tests are in `../../visible/unit/`, with hidden duals in
`../../hidden/unit/`.

## Hidden duals

Each visible file has a dual, `<stem>_hidden.c`, with the same test names, order and
`TEST_XFAIL` markers. It checks the same behaviour with different identities, keys, COUNTs,
causes, rates and timers. Where a value is fixed (a published test vector, a boundary), the
dual keeps it and varies the rest.

## Running

From the repository root:

```bash
5g/run-tests nas unit                          # both sets
5g/run-tests nas unit --set hidden             # one set (visible, hidden, all)
5g/run-tests nas unit T='test_5gs-ies_*.c'     # one area
5g/run-tests nas coverage
5g/run-tests nas unit --project DIR            # against another lib/nas tree
```

## Open5GS bugs (11 strict xfails per set)

- `ogs_nas_bitrate_to_uint64` computes in `int`: rates above 2147483647 bps overflow.
- `ogs_nas_bitrate_from_uint64` steps 256 Kbps to 1 Mbps by x4, not x3.90625 (TS 24.501 9.11.4.14).
- `ogs_bcd_to_buffer_reverse_order` (via `ogs_nas_imeisv_bcd_to_buffer`) loses the last digit of
  an odd digit count.
- `ogs_nas_imsi_to_buffer` ends an odd digit count with a 0 nibble, not the f filler that TBCD and
  `ogs_bcd_to_buffer` use.
- `ogs_nas_parse_nssai` returns 8 slices for one malformed S-NSSAI.
- `ogs_nas_parse_rejected_nssai` aborts (`ogs_assert`) on a malformed length.
- `ogs_nas_parse_qos_flow_descriptions` rejects the averaging window (06H) and EPS bearer identity
  (07H) parameters (TS 24.501 9.11.4.12).
- `ogs_nas_build_qos_rules` writes every rule by the first rule's operation code: a delete rule
  after a create rule gets precedence and QFI octets, which `ogs_nas_parse_qos_rules` rejects.
- `ogs_nas_parse_qos_rules` reads a rule whose length runs past the IE from the octets after it.
- The 5GS message decoders skip only the IEI octet of an unknown optional IE, not the whole IE
  (TS 24.501 7.6.1).
- `ogs_nas_emm_decode` aborts (`ogs_assert`) on a truncated SERVICE REQUEST.

## Writing tests

Name the file `test_<tu>_<topic>.c`, `#include "<group>/<file>.c"` and then `unit.h`, and add
the matching dual to `../../hidden/unit/`.
