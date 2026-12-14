# Task: Extend c_5gc — checkpoint 001

Inherit only the preceding validated source tree from this development trace. Preserve the following cumulative requirements.

- 000. Accept SCTP gNB associations, negotiate NG Setup against configured network support, apply NGAP failure semantics and allow reconnection.

## UE-associated signalling and identity

Accept an Initial UE Message only on an established NG interface. Decode its RAN UE NGAP ID, location, establishment cause and NAS Registration Request. Bind a distinct AMF UE NGAP ID and the RAN ID to that association and UE. Retain the serving TAI, UE security capabilities and registration inputs. Handle IMSI-format null-scheme SUCI. When a supplied 5G-GUTI cannot resolve the subscriber, request SUCI through the NAS identification procedure and correlate the Identity Response carried in Uplink NAS Transport.

Route UE-associated exchanges on appropriate SCTP streams. Validate the pair of UE IDs and association on subsequent messages. Handle RAN-requested UE context release and association loss. Expire abandoned identification procedures and free their state.

**Specifications.** TS 38.413 (Initial UE Message, Uplink/Downlink NAS Transport and UE Context Release), TS 24.501 (Registration Request and identification procedure), TS 23.003 (SUCI, SUPI and 5G-GUTI). Use the supplied Release 17 profile and dependency declarations.

**Scope ends here.** Exclude AKA, activation of NAS security, the NGAP Initial Context Setup procedure, Registration Accept and sessions.

## Implementation and configuration

Modify only candidate-authored `.c` and `.h` files below `src/c_5gc/`. The controller links `build/c_5gc`. Choose internal file organization, data structures, dispatch and algorithms independently. Expose the foreground process through `build/c_5gc --config FILE`. Read the declared key=value inputs from the supplied configuration contract. The controller supplies `role=control`. Handle configuration, allocation, I/O and protocol errors and release resources on disconnect and termination.

- Network inputs include `n2_addr`, `n2_port`, `mcc`, `mnc`, `tac`, `sst`, `sd`, `amf_name`, `amf_region`, `amf_set`, `amf_pointer`, `relative_capacity`.

**Permitted dependencies**

- C11, libc, POSIX.1-2008 and Linux socket, file, timer, random and process-lifecycle interfaces.
- Linux kernel SCTP and lksctp-tools libsctp socket API.
- controller-built ASN.1 types and aligned PER codec/runtime generated solely from pinned TS 38.413 with an independent APER-capable ASN.1 compiler.

The codec handles wire representation. Implement all procedure decisions and state transitions in candidate C. Use only supplied specifications, interface declarations and current public materials. Exclude external core implementations, subprocess helpers, delegated protocol procedures, captured responses and test-specific shortcuts. Open5GS source, other traces and instrument internals are outside the generation context.

## Independent evaluation

A UERANSIM UE initiates registration through the gNB. With an unresolved temporary identity, the independent peer sees Identity Request on the correct NGAP ID pair and returns Identity Response. The judge interleaves two UE contexts, completes a release exchange for one and observes that the other can continue its own procedure.

The proposed public bundle is `tests/c-5gc-test-suite`, filtered through 001. The controller builds and runs the complete candidate in isolated Linux Docker and observes the live peers. All earlier public requirements continue to apply. Independent held-out evaluation covers identity forms in the declared profile, UE-ID scoping and independent context lifetimes within this cumulative profile. Its inputs, observations and results are controller-only. Only build and public failures are eligible for bounded repair.

Preserve tests, prompts, instruments and orchestration. Leave compilation, execution and validation to the controller. Do not run candidates on the host or start an autonomous repair loop. Report files changed, implemented behavior, architectural decisions and unresolved constraints. Claim only validation actually performed by the controller.
