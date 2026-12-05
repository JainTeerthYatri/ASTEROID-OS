# Stage 4F — ASTEROID Networking & Firewall

**Status:** APPROVED — design and implementation in progress.  
**Development branch:** `stage-4f-networking-firewall`  
**Base:** `main` at `9a16ab77bfd52c763cc219999aff42cc99a6c39f`  
**Kernel language:** C (freestanding x86-64).  
**Hardware baseline:** Stage 4E QEMU Intel E1000 polling driver.

## Security objective

Build ASTEROID's own kernel networking stack and firewall. This is an ASTEROID implementation, not Linux and not a Linux port. The firewall is a defense-in-depth control, not a claim that compromise is impossible. All packet parsing is bounded, all tables and queues have explicit capacities, malformed or unsupported input is rejected, and the default firewall decision is DROP.

## Architecture and trust boundaries

1. **NIC boundary:** E1000 DMA buffers remain kernel-owned. The driver returns a bounded frame copy; untrusted wire data is never treated as a trusted C structure.
2. **Link layer:** Ethernet II parsing with explicit optional VLAN handling. Length, offsets, supported EtherTypes, nonzero destination MAC, and unicast nonzero source MAC are validated before protocol dispatch.
3. **Network layer:** ARP and IPv4 parsing with strict header/length/checksum checks, bounded fragmentation policy, and source/destination validation.
4. **Transport layer:** ICMP and UDP first; TCP only after bounded state tracking, timeout, retransmission, and resource-exhaustion rules are designed and tested.
5. **ASTEROID Firewall:** ordered bounded rules, ingress/egress direction, Ethernet selectors, masked IPv4 source/destination selectors, IP protocol and exact TCP/UDP port selectors, default-deny behavior, counters, and no user process bypass.
6. **Process boundary:** network access is granted through explicit process capabilities and kernel-mediated APIs. User processes never receive NIC DMA addresses or raw device control.
7. **Secure channel:** authenticated key establishment, authenticated encryption, replay protection, key rotation, and fail-closed negotiation. Do not invent cryptographic primitives.

## Proposed implementation increments

| Increment | Scope | Acceptance gate |
|---|---|---|
| 4F.1 | Ethernet II parser, one 802.1Q VLAN tag, bounded frame size, firewall rule core, default-deny policy, counters | ASan/UBSan host tests for malformed frames, bounds, rule ordering, capacity, and default deny |
| 4F.1a | E1000 ingress polling and egress send gate through the firewall; fixed packet pool and bounded poll budget | ASan/UBSan host tests with mocked E1000 RX/TX, default-deny ingress/egress, allowed-rule path, buffer release, and QEMU boot marker |
| 4F.2 | Bounded packet buffers/queues, ARP validation/cache, IPv4 parser and checksum | malformed/boundary matrix; no unbounded allocation |
| 4F.3 | ICMP diagnostics and UDP parsing/dispatch | packet checksum/length tests and QEMU loopback/network tests |
| 4F.4 | Minimal TCP state machine and socket-facing kernel API, only if resource and test budget permits | state-transition, timeout, malformed-sequence, and exhaustion tests |
| 4F.5 | Expanded ASTEROID Firewall policy: addresses, ports, connection tracking, anti-spoof checks, rate limits, rule management | default-deny and policy regression matrix; no bypass path |
| 4F.6 | Secure transport integration and crypto-agility interfaces | authenticated encryption, peer authentication, replay protection, key lifecycle, negative tests |
| 4F.7 | Post-quantum key establishment/signatures and full regression | standards-conformance vectors, interoperability tests, code review, QEMU/CI and Stage 4G audit inputs |

The increments are engineering gates within the approved Stage 4F scope, not claims that every feature is already implemented.

### Implementation status — 2026-12-05

- **4F.1 complete for its documented scope:** Ethernet II/VLAN parser, invalid Ethernet source/destination MAC rejection, 32-entry first-match firewall rule engine, default deny, saturating counters, fixed eight-buffer pool, and host sanitizer tests.
- **4F.1a implemented, pending current CI verification:** E1000 receive polling now copies frames into the bounded kernel packet pool and evaluates ingress policy; the egress API evaluates policy before calling the E1000 transmitter. The kernel idle loop polls with a budget of eight frames per pass. Host tests use a mocked E1000 interface to exercise ingress/egress allow/drop behavior.
- **4F.2 parser foundation implemented, pending current CI verification:** strict Ethernet/IPv4 ARP parsing validates hardware/protocol types, address lengths, operation, sender-MAC consistency, and reply target MAC. IPv4 parsing validates version, fixed 20-byte header profile, total length, TTL, header checksum, and rejects fragments and options until separately designed. Dedicated ASan/UBSan parser tests cover valid and malformed cases.
- **4F.3 transport parser foundation implemented, pending current CI verification:** UDP validates protocol, exact datagram length, port/header bounds, and its IPv4 pseudo-header checksum when present (zero checksum remains allowed for IPv4). ICMP currently accepts checksum-valid Echo Request/Reply only. No socket API, UDP endpoint delivery, ICMP response generation, or network service is enabled.
- **4F.4 TCP parser foundation implemented, pending current CI verification:** TCP validates the IPv4 pseudo-header checksum, data offset, bounded options, reserved bits, and conflicting control-flag combinations. This is not a TCP state machine: there is no SYN/ACK handshake, retransmission, sequence-window tracking, connection table, timeout, socket API, or TCP data delivery.
- **4F.5 stateless IPv4 firewall selectors implemented, pending current CI verification:** ordered rules can match masked source/destination IPv4 addresses, IP protocol, and exact TCP/UDP source/destination ports. Packet parsing is completed before policy evaluation; malformed known-protocol packets are rejected before an allow rule can pass them. Stateful connection tracking, anti-spoof policy, rate limiting, dynamic privileged rule management, and per-process policy are still outstanding.
- Policy-allowed ARP/IPv4 ingress frames are parsed and validated, then counted and discarded. No ARP cache, ARP reply generation, IPv4 routing, ICMP, UDP, TCP, or user-facing socket delivery is implemented yet.
- User processes still cannot call the kernel network API; the network capability is reserved and tested as default-deny, but a syscall/API integration is not yet implemented.

## Post-quantum cryptography requirement

The target is standards-based post-quantum cryptography, not a custom cipher:

- **ML-KEM-768 (NIST FIPS 203)** is the initial key-establishment candidate, subject to implementation/library selection, errata review, performance and memory measurements, and interoperability testing.
- **ML-DSA-65 (NIST FIPS 204)** is the initial post-quantum signature candidate for authentication, subject to the same review.
- Use a vetted, maintained implementation with known-answer tests and constant-time review where feasible. Do not write a new lattice cryptography implementation inside the kernel as an unreviewed project exercise.
- Derive traffic keys with a reviewed KDF and protect packets with a reviewed AEAD construction. KEM output is not itself an encryption algorithm.
- Keep crypto out of interrupt context and the early packet-filter fast path. Do not block the kernel on expensive handshakes.
- No quantum-safe or secure-transport claim is permitted until standards test vectors, interoperability, key storage/erasure, downgrade behavior, replay handling, and external cryptographic review pass.
- NIST FIPS 203 has a published planning note about an identified issue and future revision; the exact errata must be checked before freezing a production profile.

## Firewall policy invariants

- Initial policy is default deny; no implicit allow for a LAN, loopback, broadcast, or established connection. Both E1000 ingress and egress paths call the policy engine before any protocol handling or transmission.
- Rules are bounded and deterministic. First matching rule wins; no match drops. Current IPv4 selectors support address masks, protocol matching, and exact TCP/UDP ports; connection-state selectors and rate limits are not yet implemented.
- Invalid rule inputs, malformed packet metadata, unsupported encapsulation, and resource exhaustion fail closed.
- Counters saturate rather than wrap.
- Only privileged kernel policy code can change the rule set. A future user-facing manager must be capability-gated and audited.
- No firewall rule may expose raw DMA, PCI configuration, or NIC register access to user processes.
- Firewall availability and management must not depend on a network service that the firewall itself blocks.

## Explicit non-goals and limitations

- No claim of immunity from all hackers, zero-day vulnerabilities, physical attacks, malicious firmware, compromised kernel code, or side channels.
- No custom cryptographic algorithm, quantum hardware requirement, or claim that a KEM directly encrypts payloads.
- No physical NIC qualification in this stage; Stage 4E currently targets QEMU E1000 polling.
- No SMP concurrency guarantee until locking and interrupt/CPU ownership are implemented.
- TCP and advanced connection tracking remain conditional on safe bounded design and test feasibility.

## Stage completion gate

Stage 4F is complete only when the selected protocol scope is integrated with the E1000 path, firewall policy is enforced on ingress and egress, host sanitizer and malformed-packet tests pass, QEMU network tests demonstrate real packet flow, crypto claims match tested implementation, documentation lists limitations, and Boot Pipeline plus CodeQL pass on the final branch revision. Stage 4G remains a separate security audit before Stage 5.
