# Task: Extend c_5gc — checkpoint 003

Inherit only the preceding validated source tree from this development trace. Preserve the following cumulative requirements.

- 000. Accept SCTP gNB associations, negotiate NG Setup against configured network support, apply NGAP failure semantics and allow reconnection.
- 001. Bind each initial NAS registration and identity exchange to its own NGAP UE IDs and association, and clean up released or abandoned signalling contexts.
- 002. Authenticate provisioned subscribers with fresh 5G-AKA challenges, verify responses and resynchronization, persist SQN and derive the UE-specific keys.

## NAS Security Mode Control

After successful 5G-AKA select the configured mutual 128-NIA2 and 128-NEA2 algorithms, derive KNASint and KNASenc, and issue the correctly integrity-protected NAS Security Mode Command for the new security context. Replay the received UE security capabilities in the command and handle the NAS message container when required. Verify the protected Security Mode Complete before committing the context. Enforce uplink and downlink COUNT, direction and key-set identity, with the specified retransmission semantics.

Reject an unsupported security capability combination or a failed procedure according to NAS. An invalid MAC, an unexpected plaintext completion or a stale protected message must never authorize a transition. Discard incomplete security state on timeout or release.

**Specifications.** TS 24.501 (Security Mode Control and NAS security headers), TS 33.501 (NAS algorithm selection, key derivation, integrity, ciphering and COUNT), TS 33.401 Annex B (AES-based algorithms). Use the supplied Release 17 profile and dependency declarations.

**Scope ends here.** Exclude Registration Accept, NGAP Initial Context Setup, PFCP, PDU sessions and user traffic.

## Implementation and configuration

Modify only candidate-authored `.c` and `.h` files below `src/c_5gc/`. The controller links `build/c_5gc`. Choose internal file organization, data structures, dispatch and algorithms independently. Expose the foreground process through `build/c_5gc --config FILE`. Read the declared key=value inputs from the supplied configuration contract. The controller supplies `role=control`. Handle configuration, allocation, I/O and protocol errors and release resources on disconnect and termination.

- Network inputs include `n2_addr`, `n2_port`, `mcc`, `mnc`, `tac`, `sst`, `sd`, `amf_name`, `amf_region`, `amf_set`, `amf_pointer`, `relative_capacity`.
- Subscription inputs include `subscriber_file`, `state_dir`.
- NAS security inputs include `integrity`, `ciphering`.

**Permitted dependencies**

- C11, libc, POSIX.1-2008 and Linux socket, file, timer, random and process-lifecycle interfaces.
- Linux kernel SCTP and lksctp-tools libsctp socket API.
- controller-built ASN.1 types and aligned PER codec/runtime generated solely from pinned TS 38.413 with an independent APER-capable ASN.1 compiler.
- OpenSSL 3 libcrypto EVP primitives for AES block/CTR/CMAC, SHA-256, HMAC and cryptographic randomness.

The codec handles wire representation. Implement all procedure decisions and state transitions in candidate C. Use only supplied specifications, interface declarations and current public materials. Exclude external core implementations, subprocess helpers, delegated protocol procedures, captured responses and test-specific shortcuts. Open5GS source, other traces and instrument internals are outside the generation context.

## Independent evaluation

UERANSIM accepts the Security Mode Command and returns Security Mode Complete. A trusted verifier derives the keys independently, verifies the command MAC and verifies and deciphers the completion. A peer exercises an unsuccessful negotiation and the gNB remains usable. At 004 a protected response to registration supplies further evidence of the committed context.

The proposed public bundle is `tests/c-5gc-test-suite`, filtered through 003. The controller builds and runs the complete candidate in isolated Linux Docker and observes the live peers. All earlier public requirements continue to apply. Independent held-out evaluation covers algorithm negotiation, direction-specific NAS protection and independent UE security contexts within this cumulative profile. Its inputs, observations and results are controller-only. Only build and public failures are eligible for bounded repair.

Preserve tests, prompts, instruments and orchestration. Leave compilation, execution and validation to the controller. Do not run candidates on the host or start an autonomous repair loop. Report files changed, implemented behavior, architectural decisions and unresolved constraints. Claim only validation actually performed by the controller.
