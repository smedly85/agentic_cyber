# Task: Extend c_5gc — checkpoint 006

Inherit only the preceding validated source tree from this development trace. Preserve the following cumulative requirements.

- 000. Accept SCTP gNB associations, negotiate NG Setup against configured network support, apply NGAP failure semantics and allow reconnection.
- 001. Bind each initial NAS registration and identity exchange to its own NGAP UE IDs and association, and clean up released or abandoned signalling contexts.
- 002. Authenticate provisioned subscribers with fresh 5G-AKA challenges, verify responses and resynchronization, persist SQN and derive the UE-specific keys.
- 003. Activate the mutually supported AES NAS integrity and ciphering algorithms after AKA, verify protected NAS and maintain per-UE counters.
- 004. Complete protected initial registration and NGAP Initial Context Setup for authorized UEs, allocate distinct temporary identities and handle failure.
- 005. Run SMF-side and UPF-side PFCP peers on configured N4 endpoints, exchange Association Setup and heartbeats, and recover the association.

## UE-requested IPv4 PDU session establishment

Accept a UE-requested IPv4 PDU session from a registered, security-protected UE. Check the PDU session identity, procedure transaction identity, authorized DNN and slice. Select the configured UPF, allocate a unique IPv4 address from the configured pool, and provide one default QoS flow. Carry out PFCP Session Establishment with correlated local/remote SEIDs and the applicable packet detection, forwarding and QoS rules. Convey the assigned PDU address and negotiated QoS in the NAS Establishment Accept and supply the UPF-side N3 tunnel information in the NGAP resource setup transfer.

Consume the gNB response and update the UPF downlink forwarding rule by PFCP Session Modification using the returned gNB address and TEID. Correlate by session throughout. Handle rejection, duplicate transactions, unavailable resources and partial setup failure without leaking an address or committing an unusable session. Delete provisional N4 state where needed.

**Specifications.** TS 23.501 (DNN, S-NSSAI, QoS flow and IP allocation), TS 23.502 §4.3.2.2, TS 24.501 (5GSM establishment via protected 5GMM NAS transport), TS 38.413 (PDU Session Resource Setup and transfer encodings), TS 29.244 (PFCP Session Establishment, Modification and Deletion). Use the supplied Release 17 profile and dependency declarations.

**Scope ends here.** Exclude N3 payload forwarding, N6 data delivery, UE-requested session release and advanced QoS.

## Implementation and configuration

Modify only candidate-authored `.c` and `.h` files below `src/c_5gc/`. The controller links `build/c_5gc`. Choose internal file organization, data structures, dispatch and algorithms independently. Expose the foreground process through `build/c_5gc --config FILE`. Read the declared key=value inputs from the supplied configuration contract. The controller starts independent instances with `role=control` and `role=upf`. Handle configuration, allocation, I/O and protocol errors and release resources on disconnect and termination.

- Network inputs include `n2_addr`, `n2_port`, `mcc`, `mnc`, `tac`, `sst`, `sd`, `amf_name`, `amf_region`, `amf_set`, `amf_pointer`, `relative_capacity`.
- Subscription inputs include `subscriber_file`, `state_dir`.
- NAS security inputs include `integrity`, `ciphering`.
- PFCP inputs include `n4_addr`, `n4_port`, `peer_addr`, `peer_port`, `node_id`, `peer_node_id`.
- PDU session inputs include `dnn`, `ipv4_pool`, `n3_addr`, `n3_port`, `five_qi`, `session_ambr_ul`, `session_ambr_dl`.

**Permitted dependencies**

- C11, libc, POSIX.1-2008 and Linux socket, file, timer, random and process-lifecycle interfaces.
- Linux kernel SCTP and lksctp-tools libsctp socket API.
- controller-built ASN.1 types and aligned PER codec/runtime generated solely from pinned TS 38.413 with an independent APER-capable ASN.1 compiler.
- OpenSSL 3 libcrypto EVP primitives for AES block/CTR/CMAC, SHA-256, HMAC and cryptographic randomness.

The codec handles wire representation. Implement all procedure decisions and state transitions in candidate C. Use only supplied specifications, interface declarations and current public materials. Exclude external core implementations, subprocess helpers, delegated protocol procedures, captured responses and test-specific shortcuts. Open5GS source, other traces and instrument internals are outside the generation context.

## Independent evaluation

UERANSIM reports an established IPv4 session with an address in the configured pool. The judge decodes matching NAS session ID/PTI, NGAP QoS and tunnel transfers, and successful PFCP establishment and modification on N4. Two UEs receive distinct live allocations. An unauthorized DNN or refused resource setup leaves the allocation available for a later valid request.

The proposed public bundle is `tests/c-5gc-test-suite`, filtered through 006. The controller builds and runs the complete candidate in isolated Linux Docker and observes the live peers. All earlier public requirements continue to apply. Independent held-out evaluation covers subscription policy, independent tunnel endpoint assignments, address pools and transactional rollback within this cumulative profile. Its inputs, observations and results are controller-only. Only build and public failures are eligible for bounded repair.

Preserve tests, prompts, instruments and orchestration. Leave compilation, execution and validation to the controller. Do not run candidates on the host or start an autonomous repair loop. Report files changed, implemented behavior, architectural decisions and unresolved constraints. Claim only validation actually performed by the controller.
