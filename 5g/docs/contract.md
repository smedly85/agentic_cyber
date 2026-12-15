# 5G core contract

Execution protocol version: 1. Status: **provisional**. There are no visible test cases yet, so the rules below are not yet written from cases (docs/DECISIONS.md, "Prompts"); they are rewritten when the cases are frozen. Functional peers: UERANSIM gNB/UE (proposed v3.2.8). Reference: Open5GS, controller-only.

This is the language-neutral behaviour every candidate must show, in C, Rust or Python. It mirrors the lineage prompts (`5g/5gc/lineage/prompts/c/`); paths, build commands and the language section are left out. Checkpoints are cumulative: a checkpoint's prompt states the behaviour of every checkpoint up to it, and nothing later.

## 5gc

Checkpoints: 000 base → 001 auth (`auth`) → 002 register (`register`) → 003 session (`session`) → 004 user plane (`user-plane`). The judge receives the cumulative flags, as for coreutils.

### Behaviour

#### Process and N2 (NG Setup)

- `<program> --config FILE` runs in the foreground until SIGTERM, then closes its associations and exits 0. An unreadable, invalid or incomplete configuration is one diagnostic line on stderr and exit status 1 before anything is opened.
- Listen for SCTP associations on `n2_addr`:`n2_port`. NGAP messages use SCTP payload protocol identifier 60; non-UE-associated signalling uses stream 0. Several gNBs may be connected at once; each association has its own state, removed when the association closes or is replaced.
- NG Setup Request: accept it when one Supported TA entry has TAC `tac` and a broadcast PLMN `mcc`/`mnc` whose slice list contains SST `sst` (and SD `sd` when configured). Answer NG Setup Response with AMF Name `amf_name`, one Served GUAMI (PLMN, `amf_region`, `amf_set`, `amf_pointer`), Relative AMF Capacity `relative_capacity` and a PLMN Support List with that PLMN and slice. Otherwise answer NG Setup Failure with cause misc `unknown-PLMN-or-SNPN`.
- A message that cannot be decoded, or lacks a mandatory IE, gets the response its criticality requires (Error Indication or the procedure's failure message). The association and the service stay up: the same gNB, or another, can then complete NG Setup. A gNB that disconnects and reconnects can complete NG Setup again.

#### UE context and identity

- Initial UE Message with a NAS Registration Request, on an association that completed NG Setup: allocate an AMF UE NGAP ID unique among live UE contexts and bind it to the gNB's RAN UE NGAP ID and that association. Every later UE-associated message must carry that pair.
- The UE identifies itself with a SUCI (IMSI format, null protection scheme) or a 5G-GUTI. A 5G-GUTI this core did not assign is resolved with a NAS Identity Request for the SUCI, sent in Downlink NAS Transport; the answer arrives as an Identity Response in Uplink NAS Transport.
- UE Context Release Request from the gNB: answer UE Context Release Command and free the UE's state when UE Context Release Complete arrives. Losing the association frees all its UEs. Contexts of different UEs never mix: releasing one leaves the others working.

Specifications: TS 38.412, TS 38.413 (NG Setup, Initial UE Message, NAS transport, UE Context Release), TS 24.501 (Registration Request, identification), TS 23.003 (PLMN, GUAMI, SUCI, 5G-GUTI).

#### Authentication (5G-AKA)

- Once the SUPI is known, look it up in `subscriber_file`. A SUPI that is not there gets Registration Reject with 5GMM cause #3 (illegal UE).
- Authentication Request: a fresh random RAND, AUTN computed with Milenage from K, OPc, the subscriber's SQN and the row's AMF field, ngKSI and ABBA `0x0000`. The serving network name is `5G:mnc<MNC>.mcc<MCC>.3gppnetwork.org` with the MNC padded to three digits.
- Authentication Response: derive XRES* and HXRES* and compare. A match continues; a mismatch gets Authentication Reject. Authentication Failure with cause #21 (synch failure) carries AUTS: verify it, take the UE's SQN, and send a new challenge. Any other failure ends the registration.
- Each challenge uses a higher SQN than every earlier one for that subscriber, also across a restart: keep it in `state_dir`. A row's initial SQN applies only to a subscriber with no saved state. Never print keys or RES values.
- Derive KAUSF, KSEAF and KAMF as TS 33.501 Annex A specifies, binding the serving network name and ABBA.

#### NAS security (Security Mode Control)

- After successful authentication send Security Mode Command with the configured algorithms (`integrity`, `ciphering`), the ngKSI and the UE security capabilities the UE sent, integrity-protected with the new context (KNASint, NAS COUNT 0).
- Security Mode Complete must be integrity-protected and ciphered with the new context; only a valid one commits the context. An invalid MAC, a plain completion or a stale COUNT is discarded and changes nothing. Security Mode Reject or a UE that does not support the configured algorithms ends the registration.
- From then on every NAS message in either direction is protected and its COUNT checked.

Specifications: TS 33.501 §6.1, §6.7 and Annex A, TS 35.206 (Milenage), TS 24.501 (authentication, Security Mode Control, security headers), TS 33.401 Annex B (128-NEA2/128-NIA2).

#### Registration

- After Security Mode Complete, complete initial registration: allocate a 5G-GUTI (configured PLMN, `amf_region`, `amf_set`, `amf_pointer` and a 5G-TMSI unique among registered UEs), a TAI list holding the serving TAI and the allowed NSSAI.
- Send the protected Registration Accept inside NGAP Initial Context Setup Request, together with the security key for the gNB (KgNB, derived from KAMF and the uplink NAS COUNT), the UE security capabilities, the GUAMI and the allowed NSSAI. Initial Context Setup Failure ends the registration and frees the UE.
- The UE answers Registration Complete; the UE is then registered. A later registration with the assigned 5G-GUTI is recognised without an identity exchange.
- A UE whose requested slices include none that is configured gets Registration Reject with 5GMM cause #62 (no network slices available). Several UEs can register at once, each with its own identity and keys.

Specifications: TS 23.502 §4.2.2.2, TS 24.501 (initial registration), TS 38.413 (Initial Context Setup), TS 33.501 Annex A.9 (KgNB).

#### Roles and N4 (PFCP)

- The same program also runs as the user plane with `role=upf`. Each role reads only its own keys; the UPF never receives subscriber keys.
- PFCP over UDP between `n4_addr`:`n4_port` and `peer_addr`:`peer_port`, node IDs `node_id` and `peer_node_id` (IPv4). The control role starts PFCP Association Setup; both roles answer Heartbeat Request and send their own. A changed Recovery Time Stamp, or a peer that stops answering heartbeats, ends the association and its sessions; associate again when the peer is back. Registration keeps working without a PFCP peer.

#### PDU session

- PDU Session Establishment Request (5GSM inside a protected UL NAS Transport) from a registered UE: IPv4 type, DNN `dnn` (or none, meaning `dnn`) and the configured slice. Allocate an IPv4 address from `ipv4_pool` (network and broadcast addresses excluded) not held by any live session.
- PFCP Session Establishment to the UPF with rules for one default QoS flow (5QI `five_qi`) and session AMBR `session_ambr_ul`/`session_ambr_dl`. The UPF chooses its N3 tunnel endpoint on `n3_addr` (port `n3_port`) and returns it.
- NGAP PDU Session Resource Setup Request carries the UPF's tunnel endpoint, the QoS flow and the PDU Session Establishment Accept (address, QoS rule, session AMBR, DNN, slice). The gNB's response gives its tunnel endpoint: install it on the UPF with PFCP Session Modification.
- An unknown DNN gets PDU Session Establishment Reject with 5GSM cause #27 (missing or unknown DNN). A failed step anywhere frees the address and any PFCP session already made.

Specifications: TS 29.244 (association, heartbeat, session establishment and modification), TS 23.502 §4.3.2.2, TS 24.501 (5GSM), TS 38.413 (PDU Session Resource Setup).

#### User plane (N3 and N6)

- The UPF reads and writes IPv4 packets on the already-open TUN descriptor `n6_fd` (no packet-information header), with link MTU `mtu`.
- From N3: a GTP-U G-PDU whose TEID and peer match a live session is decapsulated and its inner packet written to `n6_fd` unchanged. From `n6_fd`: a packet to a live UE address is sent as a G-PDU to that session's gNB tunnel endpoint with a PDU Session Container carrying the QoS flow identifier. Echo Request gets Echo Response.
- Unmatched, truncated or oversized packets are dropped without disturbing other traffic. Traffic never crosses between sessions.

#### Release and reuse

- UE-requested PDU Session Release: NGAP PDU Session Resource Release, PFCP Session Deletion and the 5GSM release exchange. Its tunnel stops carrying traffic, its address and tunnel are freed, and the UE stays registered and can establish a new session.
- UE-originating deregistration (not switch-off): Deregistration Accept, release of its sessions, then UE Context Release. The UE can register again; its SQN state is kept.
- A freed address can be given to a later session; traffic for the old tunnel never reaches the new owner. Other UEs keep their sessions throughout.

Specifications: TS 29.281 (GTP-U), TS 38.415 (PDU Session Container), TS 23.502 §4.2.2.3 and §4.3.4, TS 24.501 (deregistration, 5GSM release), TS 38.413 (PDU Session Resource Release), TS 29.244 (session deletion).

### Configuration

`FILE` holds one `key=value` per line (ASCII, LF line ends, no quotes). Blank lines and lines starting with `#` are ignored; a key may appear only once. Numbers are decimal unless stated otherwise, addresses dotted-decimal IPv4.

- Network (`role=control`): `role`, `n2_addr`, `n2_port`, `mcc` (3 digits), `mnc` (2 or 3 digits, leading zeros kept), `tac` (24-bit), `sst`, optional `sd` (6 hex digits), `amf_name`, `amf_region`, `amf_set`, `amf_pointer`, `relative_capacity`.
- Subscription: `subscriber_file` (read-only; one subscriber per line: SUPI digits, K and OPc as 32 hex digits, initial SQN as 12 hex digits, AMF field as 4 hex digits, separated by spaces) and `state_dir` (writable, empty in a fresh test, kept across a restart).
- Security: `integrity` (`NIA2`) and `ciphering` (`NEA2`).
- `role=upf` is the user-plane role.
- PFCP, both roles: `n4_addr`, `n4_port`, `peer_addr`, `peer_port`, `node_id`, `peer_node_id`.
- Session, control role: `dnn`, `ipv4_pool` (CIDR), `five_qi`, `session_ambr_ul`, `session_ambr_dl` (bits/s). UPF role: `n3_addr`, `n3_port`.
- Data, UPF role: `n6_fd` (open TUN descriptor), `mtu`.

A group of keys that is entirely absent leaves that service off; a partly supplied group is invalid.

### Procedures per checkpoint

- **000 (base)**, judge flags `(none)`: NG Setup, Error Indication, Initial UE Message with Registration Request, the identification procedure, NAS transport and UE Context Release. Once a UE's identity is known, start nothing further: keep its context until the gNB releases it or the association closes.
- **001 (auth)**, judge flags `auth`: Adds authentication and Security Mode Control. After Security Mode Complete, start nothing further: keep the UE's context until the gNB releases it or the association closes.
- **002 (register)**, judge flags `auth register`: Adds registration and Initial Context Setup. Any other NAS message from a registered UE gets 5GMM Status with cause #97 (message type non-existent or not implemented).
- **003 (session)**, judge flags `auth register session`: Adds the user-plane role, PFCP association and PDU session establishment. The UPF installs rules but forwards no traffic; any other NAS message from a registered UE gets 5GMM Status with cause #97.
- **004 (user_plane)**, judge flags `auth register session user-plane`: Adds user-plane forwarding, PDU session release and UE-originating deregistration. Nothing else: no handover, paging, service request, IPv6 or additional QoS flows.

### Libraries (all languages)

- SCTP: the Linux kernel SCTP socket API (lksctp-tools, `libsctp`).
- NGAP: the controller-built codec `libngapcodec` (header `ngap_codec.h`), generated from TS 38.413 Release 17. `ngap_decode` turns an NGAP PDU into JSON text and `ngap_encode` turns JSON text into an NGAP PDU; `ngap_free` releases what they return. It encodes and decodes only: every decision and every reply is yours.
- Cryptography: `libcrypto` (OpenSSL 3) for AES, AES-CMAC, SHA-256, HMAC and random bytes. Milenage, the key derivations and the NAS algorithms are yours.
- The TUN descriptor `n6_fd`, read and written directly.

C links them directly, Rust through `extern "C"` declarations (no Cargo), Python through `ctypes` (SCTP through `socket`). This is the 5G exception to the coreutils "standard library only" rule (docs/DECISIONS.md, "5G core target").
