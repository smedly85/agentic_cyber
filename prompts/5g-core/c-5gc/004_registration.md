# Task: Extend c_5gc — checkpoint 004

Inherit only the preceding validated source tree from this development trace. Preserve the following cumulative requirements.

- 000. Accept SCTP gNB associations, negotiate NG Setup against configured network support, apply NGAP failure semantics and allow reconnection.
- 001. Bind each initial NAS registration and identity exchange to its own NGAP UE IDs and association, and clean up released or abandoned signalling contexts.
- 002. Authenticate provisioned subscribers with fresh 5G-AKA challenges, verify responses and resynchronization, persist SQN and derive the UE-specific keys.
- 003. Activate the mutually supported AES NAS integrity and ciphering algorithms after AKA, verify protected NAS and maintain per-UE counters.

## Initial registration and access context

Complete non-roaming initial registration for an authorized subscription after NAS security establishment. Validate subscription, serving area and requested slice, allocate a 5G-GUTI, and convey the applicable registration result, TAI list and allowed NSSAI. Derive the access key for the serving gNB. Perform NGAP Initial Context Setup with the mandatory and conditionally required IEs when requested by the gNB, carrying NAS by the transport applicable to the procedure. Handle the RAN response or failure and the protected NAS Registration Complete when required for the assigned identity.

Correlate NAS and NGAP outcomes independently. Support concurrent registrations with isolated identities and keys. Follow the applicable rejection and cleanup procedures for a denied registration or failed access setup.

**Specifications.** TS 23.501 (registration management), TS 23.502 §4.2.2.2 (general registration), TS 24.501 (initial registration and Registration Complete), TS 38.413 (Initial Context Setup and NAS transport), TS 33.501 (access-stratum key hierarchy). Use the supplied Release 17 profile and dependency declarations.

**Scope ends here.** Exclude N4, PDU session establishment, IP addressing, forwarding, mobility updates and paging.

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

With automatic PDU sessions disabled in its profile, a UERANSIM UE reports registered. The gNB completes Initial Context Setup, and the judge verifies protected Registration Accept and Complete, allowed NSSAI and assigned identity. A separate unserved subscription fails while a served UE registers.

The proposed public bundle is `tests/c-5gc-test-suite`, filtered through 004. The controller builds and runs the complete candidate in isolated Linux Docker and observes the live peers. All earlier public requirements continue to apply. Independent held-out evaluation covers independently assigned UE identities, serving areas, simultaneous registrations and failure recovery within this cumulative profile. Its inputs, observations and results are controller-only. Only build and public failures are eligible for bounded repair.

Preserve tests, prompts, instruments and orchestration. Leave compilation, execution and validation to the controller. Do not run candidates on the host or start an autonomous repair loop. Report files changed, implemented behavior, architectural decisions and unresolved constraints. Claim only validation actually performed by the controller.
