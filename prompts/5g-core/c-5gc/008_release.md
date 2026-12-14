# Task: Extend c_5gc — checkpoint 008

Inherit only the preceding validated source tree from this development trace. Preserve the following cumulative requirements.

- 000. Accept SCTP gNB associations, negotiate NG Setup against configured network support, apply NGAP failure semantics and allow reconnection.
- 001. Bind each initial NAS registration and identity exchange to its own NGAP UE IDs and association, and clean up released or abandoned signalling contexts.
- 002. Authenticate provisioned subscribers with fresh 5G-AKA challenges, verify responses and resynchronization, persist SQN and derive the UE-specific keys.
- 003. Activate the mutually supported AES NAS integrity and ciphering algorithms after AKA, verify protected NAS and maintain per-UE counters.
- 004. Complete protected initial registration and NGAP Initial Context Setup for authorized UEs, allocate distinct temporary identities and handle failure.
- 005. Run SMF-side and UPF-side PFCP peers on configured N4 endpoints, exchange Association Setup and heartbeats, and recover the association.
- 006. Establish an authorized IPv4 PDU session with one QoS flow, negotiate both tunnel endpoints and install corresponding PFCP rules with failure rollback.
- 007. Forward IPv4 packets bidirectionally between UERANSIM and an isolated data network, applying negotiated tunnel, QFI, PDR and FAR state.

## Session release, deregistration and reuse

Handle UE-requested release of an established PDU session using protected NAS, NGAP PDU Session Resource Release and PFCP Session Deletion. Correlate the released session, stop its forwarding and reclaim address, tunnel, rule and transaction state. Preserve registration for a UE that releases only its session. Implement normal connected-mode UE-originating deregistration with acknowledgement where required, session cleanup and NGAP UE Context Release. Complete teardown safely across peer loss, duplicate messages and bounded timeouts.

Allow a UE to establish a new session after release and to register anew after deregistration. Reuse a released pool address when capacity requires it, preventing stale tunnel traffic from reaching its new owner. Retain the subscriber's authentication sequence state.

**Specifications.** TS 23.502 §§4.2.2.3 and 4.3.4 (deregistration and PDU session release), TS 24.501 (UE-originating deregistration and 5GSM release), TS 38.413 (PDU Session Resource Release and UE Context Release), TS 29.244 (PFCP Session Deletion). Use the supplied Release 17 profile and dependency declarations.

**Scope ends here.** Exclude handover, idle-mode service request or paging, roaming, inter-PLMN operation, production service discovery, charging and high availability.

## Implementation and configuration

Modify only candidate-authored `.c` and `.h` files below `src/c_5gc/`. The controller links `build/c_5gc`. Choose internal file organization, data structures, dispatch and algorithms independently. Expose the foreground process through `build/c_5gc --config FILE`. Read the declared key=value inputs from the supplied configuration contract. The controller starts independent instances with `role=control` and `role=upf`. Handle configuration, allocation, I/O and protocol errors and release resources on disconnect and termination.

- Network inputs include `n2_addr`, `n2_port`, `mcc`, `mnc`, `tac`, `sst`, `sd`, `amf_name`, `amf_region`, `amf_set`, `amf_pointer`, `relative_capacity`.
- Subscription inputs include `subscriber_file`, `state_dir`.
- NAS security inputs include `integrity`, `ciphering`.
- PFCP inputs include `n4_addr`, `n4_port`, `peer_addr`, `peer_port`, `node_id`, `peer_node_id`.
- PDU session inputs include `dnn`, `ipv4_pool`, `n3_addr`, `n3_port`, `five_qi`, `session_ambr_ul`, `session_ambr_dl`.
- Data network inputs include `n6_fd`, `mtu`.

**Permitted dependencies**

- C11, libc, POSIX.1-2008 and Linux socket, file, timer, random and process-lifecycle interfaces.
- Linux kernel SCTP and lksctp-tools libsctp socket API.
- controller-built ASN.1 types and aligned PER codec/runtime generated solely from pinned TS 38.413 with an independent APER-capable ASN.1 compiler.
- OpenSSL 3 libcrypto EVP primitives for AES block/CTR/CMAC, SHA-256, HMAC and cryptographic randomness.
- Linux read/write on a controller-provisioned layer-3 TUN descriptor.

The codec handles wire representation. Implement all procedure decisions and state transitions in candidate C. Use only supplied specifications, interface declarations and current public materials. Exclude external core implementations, subprocess helpers, delegated protocol procedures, captured responses and test-specific shortcuts. Open5GS source, other traces and instrument internals are outside the generation context.

## Independent evaluation

UERANSIM establishes traffic, releases the session, and establishes another while still registered. The judge observes release on NAS/N2 and deletion on N4, loss of old-tunnel delivery and successful new-tunnel traffic. Normal deregistration followed by fresh registration and a new data transfer succeeds while a second UE keeps its session.

The proposed public bundle is `tests/c-5gc-test-suite`, filtered through 008. The controller builds and runs the complete candidate in isolated Linux Docker and observes the live peers. All earlier public requirements continue to apply. Independent held-out evaluation covers independent teardown orderings, bounded pool reuse and isolation across repeated service cycles within this cumulative profile. Its inputs, observations and results are controller-only. Only build and public failures are eligible for bounded repair.

Preserve tests, prompts, instruments and orchestration. Leave compilation, execution and validation to the controller. Do not run candidates on the host or start an autonomous repair loop. Report files changed, implemented behavior, architectural decisions and unresolved constraints. Claim only validation actually performed by the controller.
