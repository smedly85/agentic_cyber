# Task: Extend c_5gc — checkpoint 007

Inherit only the preceding validated source tree from this development trace. Preserve the following cumulative requirements.

- 000. Accept SCTP gNB associations, negotiate NG Setup against configured network support, apply NGAP failure semantics and allow reconnection.
- 001. Bind each initial NAS registration and identity exchange to its own NGAP UE IDs and association, and clean up released or abandoned signalling contexts.
- 002. Authenticate provisioned subscribers with fresh 5G-AKA challenges, verify responses and resynchronization, persist SQN and derive the UE-specific keys.
- 003. Activate the mutually supported AES NAS integrity and ciphering algorithms after AKA, verify protected NAS and maintain per-UE counters.
- 004. Complete protected initial registration and NGAP Initial Context Setup for authorized UEs, allocate distinct temporary identities and handle failure.
- 005. Run SMF-side and UPF-side PFCP peers on configured N4 endpoints, exchange Association Setup and heartbeats, and recover the association.
- 006. Establish an authorized IPv4 PDU session with one QoS flow, negotiate both tunnel endpoints and install corresponding PFCP rules with failure rollback.

## Bidirectional N3 and N6 user-plane transmission

Apply the installed PFCP rules to live traffic. On N3 validate the GTP-U header, tunnel endpoint, peer, direction, session/QoS metadata and inner IPv4 packet against active state. Decapsulate matching G-PDUs and deliver the inner packets on the configured N6 layer-3 interface. On N6 classify downlink packets for assigned UE addresses, apply forwarding rules, encode the required PDU Session Container and QFI, and send G-PDUs to the learned gNB TEID/address. Support opaque application payloads within the declared MTU and basic GTP-U path management applicable to this profile.

Preserve the routed packet semantics, lengths and payload contents. Confine data to its own session. Drop unmatched traffic and handle truncated, unsupported or oversized packets according to the protocol without interrupting valid forwarding. The controller provisions routes, link MTUs and the N6 TUN descriptor.

**Specifications.** TS 23.501 (UPF and N6), TS 29.281 (GTPv1-U over UDP), TS 38.415 (PDU Session Container and QoS flow), TS 29.244 (installed PDRs, FARs and applicable QERs). Use the supplied Release 17 profile and dependency declarations.

**Scope ends here.** Exclude UE-initiated session teardown, IPv6, handover, NAT, charging, additional QoS flows and performance targets.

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

A datagram with a judge-chosen payload sent through the UERANSIM UE tunnel arrives at an independent N6 host. That host also sends a distinct payload back to the UE. Captures on N3 associate both directions with the negotiated TEIDs and QFI. The judge repeats with two active UEs and verifies endpoint delivery and isolation.

The proposed public bundle is `tests/c-5gc-test-suite`, filtered through 007. The controller builds and runs the complete candidate in isolated Linux Docker and observes the live peers. All earlier public requirements continue to apply. Independent held-out evaluation covers independently chosen bidirectional payloads, addresses and concurrent tunnel mappings within this cumulative profile. Its inputs, observations and results are controller-only. Only build and public failures are eligible for bounded repair.

Preserve tests, prompts, instruments and orchestration. Leave compilation, execution and validation to the controller. Do not run candidates on the host or start an autonomous repair loop. Report files changed, implemented behavior, architectural decisions and unresolved constraints. Claim only validation actually performed by the controller.
