# Task: Extend c_5gc — checkpoint 002

Inherit only the preceding validated source tree from this development trace. Preserve the following cumulative requirements.

- 000. Accept SCTP gNB associations, negotiate NG Setup against configured network support, apply NGAP failure semantics and allow reconnection.
- 001. Bind each initial NAS registration and identity exchange to its own NGAP UE IDs and association, and clean up released or abandoned signalling contexts.

## Subscriber authentication with 5G-AKA

Use local provisioned subscription and home-network authentication data. For this non-roaming profile implement the AUSF, UDM/ARPF and serving-network verification responsibilities within the candidate. Bind the serving network name and resolved SUPI to the correct transaction. Produce fresh RAND and a Milenage AUTN from K, OPc, authentication-management field and subscriber SQN. Verify the UE's RES* against its challenge, including the serving-network and home-network checks. Derive the serving and AMF key material through the 5G key hierarchy.

Maintain monotonic per-subscriber SQN across concurrent challenges and process restart using the supplied state directory. Validate AUTS before resynchronizing. Handle unknown subscriptions, authentication failure, expiry and incorrect responses according to NAS. Retire challenge state after use and keep credentials and keys out of diagnostics.

**Specifications.** TS 23.502 (primary authentication in initial registration), TS 24.501 (5GMM authentication), TS 33.501 §6.1 and Annex A (5G-AKA and KDFs), TS 35.206 (Milenage), TS 23.003 (serving network name). Use the supplied Release 17 profile and dependency declarations.

**Scope ends here.** Exclude NAS Security Mode Control, Registration Accept, sessions and user traffic.

## Implementation and configuration

Modify only candidate-authored `.c` and `.h` files below `src/c_5gc/`. The controller links `build/c_5gc`. Choose internal file organization, data structures, dispatch and algorithms independently. Expose the foreground process through `build/c_5gc --config FILE`. Read the declared key=value inputs from the supplied configuration contract. The controller supplies `role=control`. Handle configuration, allocation, I/O and protocol errors and release resources on disconnect and termination.

- Network inputs include `n2_addr`, `n2_port`, `mcc`, `mnc`, `tac`, `sst`, `sd`, `amf_name`, `amf_region`, `amf_set`, `amf_pointer`, `relative_capacity`.
- Subscription inputs include `subscriber_file`, `state_dir`.

**Permitted dependencies**

- C11, libc, POSIX.1-2008 and Linux socket, file, timer, random and process-lifecycle interfaces.
- Linux kernel SCTP and lksctp-tools libsctp socket API.
- controller-built ASN.1 types and aligned PER codec/runtime generated solely from pinned TS 38.413 with an independent APER-capable ASN.1 compiler.
- OpenSSL 3 libcrypto EVP primitives for AES block/CTR/CMAC, SHA-256, HMAC and cryptographic randomness.

The codec handles wire representation. Implement all procedure decisions and state transitions in candidate C. Use only supplied specifications, interface declarations and current public materials. Exclude external core implementations, subprocess helpers, delegated protocol procedures, captured responses and test-specific shortcuts. Open5GS source, other traces and instrument internals are outside the generation context.

## Independent evaluation

A configured UERANSIM UE accepts the network challenge and sends Authentication Response. The judge independently verifies AUTN and the expected RES* using its own subscriber fixture, observes the prescribed rejection for a wrong response and checks that resynchronization yields a fresh verifiable challenge. Proof that the candidate uses the agreed key on the positive path arrives with Security Mode Control at 003.

The proposed public bundle is `tests/c-5gc-test-suite`, filtered through 002. The controller builds and runs the complete candidate in isolated Linux Docker and observes the live peers. All earlier public requirements continue to apply. Independent held-out evaluation covers unseen lab subscriptions, transaction freshness, sequence-number continuity and authentication error handling within this cumulative profile. Its inputs, observations and results are controller-only. Only build and public failures are eligible for bounded repair.

Preserve tests, prompts, instruments and orchestration. Leave compilation, execution and validation to the controller. Do not run candidates on the host or start an autonomous repair loop. Report files changed, implemented behavior, architectural decisions and unresolved constraints. Claim only validation actually performed by the controller.
