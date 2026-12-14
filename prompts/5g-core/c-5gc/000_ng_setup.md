# Task: Create c_5gc — checkpoint 000

Start with an empty source tree. Generate the initial implementation independently. The lab profile uses MCC `999`, two-digit MNC `70`, TAC `1`, SST `1` and SCTP port `38412`. Treat these as configuration values.

## N2 transport and NG Setup

Listen on the configured N2 IPv4 address and SCTP port. Preserve SCTP message boundaries, NGAP payload protocol identification and non-UE-associated signalling stream semantics. Admit multiple gNB associations and track the Global RAN Node ID and supported areas per association. Remove their state on shutdown, loss or replacement.

Decode NG Setup Request, including Global RAN Node ID, Supported TA List and Default Paging DRX. Apply mandatory IE, range and criticality rules. For the gNB profile evaluate the advertised TA, broadcast PLMN and S-NSSAI together in the same supported entry. The lab admission policy requires a configured match. Encode NG Setup Response with the configured AMF name, served GUAMI list, relative capacity and PLMN support list. Apply NG Setup Failure with an appropriate cause to a decodable unsuccessful setup. For protocol errors follow the applicable criticality, diagnostic and Error Indication rules. A bad request must leave the service available for another association.

**Specifications.** TS 38.412 (NG signalling transport), TS 38.413 §§8.7.1, 9 and 10 (NG Setup, message definitions and error handling), TS 23.003 (PLMN and GUAMI identifiers). Use aligned PER for NGAP. Use the supplied Release 17 profile and dependency declarations.

**Scope ends here.** Exclude UE-associated NGAP, NAS, subscriber authentication, session management and user traffic.

## Implementation and configuration

Modify only candidate-authored `.c` and `.h` files below `src/c_5gc/`. The controller links `build/c_5gc`. Choose internal file organization, data structures, dispatch and algorithms independently. Expose the foreground process through `build/c_5gc --config FILE`. Read the declared key=value inputs from the supplied configuration contract. The controller supplies `role=control`. Handle configuration, allocation, I/O and protocol errors and release resources on disconnect and termination.

- Network inputs include `n2_addr`, `n2_port`, `mcc`, `mnc`, `tac`, `sst`, `sd`, `amf_name`, `amf_region`, `amf_set`, `amf_pointer`, `relative_capacity`.

**Permitted dependencies**

- C11, libc, POSIX.1-2008 and Linux socket, file, timer, random and process-lifecycle interfaces.
- Linux kernel SCTP and lksctp-tools libsctp socket API.
- controller-built ASN.1 types and aligned PER codec/runtime generated solely from pinned TS 38.413 with an independent APER-capable ASN.1 compiler.

The codec handles wire representation. Implement all procedure decisions and state transitions in candidate C. Use only supplied specifications, interface declarations and current public materials. Exclude external core implementations, subprocess helpers, delegated protocol procedures, captured responses and test-specific shortcuts. Open5GS source, other traces and instrument internals are outside the generation context.

## Independent evaluation

The independent UERANSIM gNB completes NG Setup. The judge decodes the successful outcome, checks the advertised configuration, restarts the gNB and observes a new setup. An independent protocol peer presents an unserved PLMN and an invalid message, checks the applicable outcome, and then performs a valid setup.

The proposed public bundle is `tests/c-5gc-test-suite`, filtered through 000. The controller builds and runs the complete candidate in isolated Linux Docker and observes the live peers. All earlier public requirements continue to apply. Independent held-out evaluation covers interoperability across independently provisioned network identities, supported-area lists and association lifetimes within this cumulative profile. Its inputs, observations and results are controller-only. Only build and public failures are eligible for bounded repair.

Preserve tests, prompts, instruments and orchestration. Leave compilation, execution and validation to the controller. Do not run candidates on the host or start an autonomous repair loop. Report files changed, implemented behavior, architectural decisions and unresolved constraints. Claim only validation actually performed by the controller.
