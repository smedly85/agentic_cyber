# 5G core benchmark

Name: **5g-core**. Execution protocol version **1**. One target, `5gc`, in C, Rust and Python (selectors `c-5gc`, `rust-5gc`, `py-5gc`), with five checkpoints each. It sits next to `coreutils/` with the same layout and is driven by the same pipeline. The [contract](contract.md) gives the behaviour every language must show; it mirrors the lineage prompts.

## Status

Lineage files only. `5g/5gc/lineage/` has the manifests, prompts and judges. There are **no test cases, no 5G judge runner and no pinned images yet**, so the `*-5gc` selectors are **not registered** in `src/harness/linux_utilities_catalog.py` (`SELECTORS`). Every tool that loops over the registered selectors (the boundary gate, prompt coverage, `--list-utilities`) ignores 5G until then. The catalog already maps `5gc` to this folder (`BENCHMARK_ROOTS`), and `prompt_variants.py` generates its Rust and Python prompts.

The prompts are **provisional**: the pipeline writes prompt rules from the visible cases (docs/DECISIONS.md, "Prompts"), and 5G has none yet. Cause codes and message details in them follow the cited specifications and are rewritten when the cases are frozen. Open work is in docs/NEXT_STEPS.md, "5G core".

This replaces the proposal in commit `dd6fc3d1` on `main` (`experiments/5g-core/`, `prompts/5g-core/`). That proposal used its own manifest schema, a multi-file source tree, the removed Aider runner and a lineage security step. It also named controller support that does not exist.

## Scope

A non-roaming 5G standalone core for lab subscribers, IPv4 only, one slice (SST, optional SD), one DNN and one default QoS flow per session. It covers initial gNB association through registration, a PDU session, user traffic, release and reuse. One program has two roles: `role=control` (AMF, AUSF, UDM/ARPF with local subscription data, SMF and static policy) and `role=upf` (the user plane), launched as separate processes so that N4 can be observed. Out of scope: the HTTP/2 service-based interface and separate NRF/PCF/NSSF, roaming, handover, paging, idle mode, IPv6, charging and high availability. Passing shows agreement with the reference cores on the tested scenarios, not 3GPP conformance.

| Checkpoint | Flags (cumulative) | What a test can observe |
|---|---|---|
| 000 base | — | A UERANSIM gNB completes NG Setup and can set up again after reconnecting. A bad PLMN or malformed message gets the specified answer and the service stays up. Identity Request/Response and UE Context Release use the correct NGAP ID pair, with two UEs interleaved. |
| 001 auth | `auth` | The UE accepts a fresh challenge; RES* verifies; a wrong RES is rejected; AUTS resynchronisation yields a new challenge. The UE accepts the protected Security Mode Command, and a verifier derives the keys and checks both MACs. |
| 002 register | `register` | The gNB completes Initial Context Setup and the UE reports registered, with the assigned 5G-GUTI and allowed NSSAI verified. An unserved slice is rejected while another UE registers. |
| 003 session | `session` | The two roles associate over PFCP (heartbeats, restart recovery). The UE gets an IPv4 address in the pool, and NAS, NGAP and PFCP agree on the session, QoS and both tunnel endpoints. An unknown DNN is rejected and the address stays free. |
| 004 user_plane | `user-plane` | Payloads go both ways between the UE and a data-network host through the tunnel, with two UEs isolated. After release the old tunnel carries nothing, a new session works, and deregistration and re-registration work while another UE keeps its session. |

## Dependencies

All three languages use only their standard library plus the same controller-supplied native libraries (the 5G exception to the coreutils "standard library only" rule):

- **SCTP**: Linux kernel SCTP (lksctp-tools `libsctp`; in Python the `socket` module).
- **NGAP codec**: `libngapcodec` / `ngap_codec.h`, built by the controller from pinned TS 38.413 Release 17 ASN.1 with an APER-capable compiler. It is a language-neutral API: `ngap_decode` (PDU → JSON text), `ngap_encode` (JSON text → PDU) and `ngap_free`. It decides nothing. The API and the JSON form are a design still to be built and pinned.
- **libcrypto** (OpenSSL 3), from 001: AES, AES-CMAC, SHA-256, HMAC and random bytes. Milenage, the key derivations and the NAS algorithms are written by the candidate.
- **TUN descriptor**, from 004: opened by the controller and passed as `n6_fd`.

C links the libraries directly, Rust declares `extern "C"` functions (no Cargo) and Python uses `ctypes`. NAS, PFCP and GTP-U are written by the candidate in every language. The C compile line adds `-D_DEFAULT_SOURCE` to the coreutils flags for the SCTP and networking headers.

## Oracle and test isolation

- **UERANSIM** (proposed v3.2.8) gNB and UE processes are the functional peers. A small protocol peer sends what UERANSIM cannot (malformed NGAP, a bad PLMN, a standalone PFCP peer), and trusted decoders observe N2, N4 and N3.
- **Open5GS** is the reference implementation, like GNU Coreutils for coreutils. It runs only in the controller's calibration deployment. Its source, binaries and captures never enter an agent-visible tree.
- **Isolation exception.** A coreutils case runs in one throwaway container with no network (docs/DECISIONS.md, "Benchmark"). A 5G case needs a private network per case linking the candidate's roles, the gNB/UE, the protocol peer and a data-network host, and nothing else: no external egress, no host network, no Docker socket. CPU, memory, process count and time are bounded, and every container and link is removed after the case. This exception needs your approval before the judge is built.

## Test cases (next step)

Same layout and process as `coreutils/<utility>/testcases/`:

1. **Inputs, written by hand.** These go in `5g/5gc/testcases/gen/cases/*.json`. Each case has `name`, `flags`, `config` (key=value), `subscribers`, `steps` (UERANSIM gNB/UE actions and protocol-peer messages), `observe`, `tags` and `spec` (TS clause). Every visible case has a held-out twin (`dual_of`) with the same behaviour and different values (PLMN, TAC, SUPI, K/OPc, pool). Scenarios come from the cited TS clauses and what the peers can send and observe. Open5GS's own tests are a checklist for the case author only.
2. **Freeze against the reference.** `gen/generate.py` runs every scenario against pinned Open5GS through a config adapter (our key=value config and subscriber file to Open5GS configuration and subscriber records). It writes `visible/cases.json.gz`, `hidden/cases.json.gz` and `harness/MANIFEST.json`. Exact outcomes (accept/reject, cause codes, states, delivered payloads) become the expected answers. Random values (RAND, TEIDs, addresses) become relations the judge recomputes, such as "RES* verifies" or "address in pool".
3. **Isolation.** `casekit isolation` checks that no held-out value appears in a public case.
4. **Validation**, as `linux_benchmark validate` does for GNU, with results in `harness/validation.json`:
   - Open5GS must pass 100% of the public and held-out cases at every checkpoint.
   - Deliberately broken references must fail the matching cases (wrong OPc, Security Mode disabled, PFCP response dropped, forwarding off), recorded as `*_mutation_detected`.
   - A second independent core (free5GC) must also pass. Differences are resolved against the cited clause, and Open5GS quirks are tagged `reference-bug` and excluded, like `gnu-bug`.
5. **Registration.** Add `{c,rust,py}-5gc` to `SELECTORS`, a boundary probe for premature procedures, the 5G case runner in `docker_benchmark.py` and a 5G images lock. Then rewrite the prompts from the visible cases, after which `tests/unit/test_prompt_coverage.py` covers 5gc too.

Security testing of frozen candidates (for example NGAP fuzzing) is not part of lineage (docs/DECISIONS.md, "Lineage mode"). It is a possible later `exploit_agent/` job.
