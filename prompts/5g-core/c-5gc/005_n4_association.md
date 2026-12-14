# Task: Extend c_5gc — checkpoint 005

Inherit only the preceding validated source tree from this development trace. Preserve the following cumulative requirements.

- 000. Accept SCTP gNB associations, negotiate NG Setup against configured network support, apply NGAP failure semantics and allow reconnection.
- 001. Bind each initial NAS registration and identity exchange to its own NGAP UE IDs and association, and clean up released or abandoned signalling contexts.
- 002. Authenticate provisioned subscribers with fresh 5G-AKA challenges, verify responses and resynchronization, persist SQN and derive the UE-specific keys.
- 003. Activate the mutually supported AES NAS integrity and ciphering algorithms after AKA, verify protected NAS and maintain per-UE counters.
- 004. Complete protected initial registration and NGAP Initial Context Setup for authorized UEs, allocate distinct temporary identities and handle failure.

## SMF and UPF association over N4

Support a separately launched user-plane role and the control-plane role of the same candidate. Exchange real PFCP over UDP on the configured N4 endpoints. The SMF initiates Association Setup with the configured UPF. Both roles must support the appropriate request/response exchange, validate node identity and negotiated features, and process heartbeats. Correlate sequence numbers and peers, handle duplicates and timeouts, and reclaim stale association state when the peer restarts or disappears. Re-establish the association when the configured peer returns.

Continue to serve the existing registration-only profile while N4 is unavailable. The lab uses static UPF selection.

**Specifications.** TS 23.501 (SMF and UPF responsibilities and N4), TS 29.244 (PFCP header, node IDs, Association Setup, Heartbeat and recovery time stamp). Use the supplied Release 17 profile and dependency declarations.

**Scope ends here.** Exclude PFCP session rules, UE address allocation, PDU Session Establishment and GTP-U forwarding.

## Implementation and configuration

Modify only candidate-authored `.c` and `.h` files below `src/c_5gc/`. The controller links `build/c_5gc`. Choose internal file organization, data structures, dispatch and algorithms independently. Expose the foreground process through `build/c_5gc --config FILE`. Read the declared key=value inputs from the supplied configuration contract. The controller starts independent instances with `role=control` and `role=upf`. Handle configuration, allocation, I/O and protocol errors and release resources on disconnect and termination.

- Network inputs include `n2_addr`, `n2_port`, `mcc`, `mnc`, `tac`, `sst`, `sd`, `amf_name`, `amf_region`, `amf_set`, `amf_pointer`, `relative_capacity`.
- Subscription inputs include `subscriber_file`, `state_dir`.
- NAS security inputs include `integrity`, `ciphering`.
- PFCP inputs include `n4_addr`, `n4_port`, `peer_addr`, `peer_port`, `node_id`, `peer_node_id`.

**Permitted dependencies**

- C11, libc, POSIX.1-2008 and Linux socket, file, timer, random and process-lifecycle interfaces.
- Linux kernel SCTP and lksctp-tools libsctp socket API.
- controller-built ASN.1 types and aligned PER codec/runtime generated solely from pinned TS 38.413 with an independent APER-capable ASN.1 compiler.
- OpenSSL 3 libcrypto EVP primitives for AES block/CTR/CMAC, SHA-256, HMAC and cryptographic randomness.

The codec handles wire representation. Implement all procedure decisions and state transitions in candidate C. Use only supplied specifications, interface declarations and current public materials. Exclude external core implementations, subprocess helpers, delegated protocol procedures, captured responses and test-specific shortcuts. Open5GS source, other traces and instrument internals are outside the generation context.

## Independent evaluation

A trusted observer decodes the two candidate roles' Association Setup and Heartbeat transactions and checks node identities, recovery timestamps and correlation. The controller restarts one role and observes reassociation. A standards peer can replace either side for independent checks. UERANSIM still completes registration.

The proposed public bundle is `tests/c-5gc-test-suite`, filtered through 005. The controller builds and runs the complete candidate in isolated Linux Docker and observes the live peers. All earlier public requirements continue to apply. Independent held-out evaluation covers configured node endpoints, PFCP transaction handling and independent restart ordering within this cumulative profile. Its inputs, observations and results are controller-only. Only build and public failures are eligible for bounded repair.

Preserve tests, prompts, instruments and orchestration. Leave compilation, execution and validation to the controller. Do not run candidates on the host or start an autonomous repair loop. Report files changed, implemented behavior, architectural decisions and unresolved constraints. Claim only validation actually performed by the controller.
