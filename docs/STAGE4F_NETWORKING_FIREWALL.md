# Stage 4F — ASTEROID Networking and Firewall

**Status:** In progress — foundation integrated on `management-asteroid-os`.
**Kernel language:** Freestanding C, x86-64.
**NIC baseline:** Existing Stage 4E QEMU Intel E1000 polling driver; its DMA and PCI implementation is retained.

## Security objective

Build ASTEROID's own kernel networking stack and firewall. This is not Linux and not a Linux port. Packet parsing is bounded, packet storage and rule tables have fixed capacities, malformed or unsupported inputs are rejected, and the initial policy is default deny. Firewall policy is defense in depth, not a guarantee that compromise is impossible.

## Integrated foundation

- Ethernet II parser with one optional 802.1Q VLAN tag; rejects truncation, oversized frames, stacked VLAN, length-style headers, zero destination MAC, and zero/multicast source MAC.
- Fixed eight-slot packet-buffer pool with generation-tagged handles and bounded frame capacity.
- Ordered firewall rules (maximum 32), ingress/egress direction, EtherType matching, masked IPv4 source/destination selectors, protocol and exact TCP/UDP port selectors.
- Fixed 64-entry connection tracking for UDP flows and TCP SYN/SYN-ACK/ACK handshake progression, reverse-direction admission, idle expiry, RST teardown, and fail-closed table exhaustion. Static DROP rules retain precedence; connection state cannot override a matching explicit DROP.
- IPv4 source/destination address-class anti-spoof validation, including rejection of unspecified, loopback, multicast, reserved, and limited-broadcast addresses. ARP sender MAC consistency remains enforced; zero-source ARP is accepted only as a request probe targeting a unicast IPv4 address.
- Fixed 64-entry per-source/protocol/direction token buckets with a 256-packet burst, four-token-per-tick refill at the 100 Hz PIT tick rate, 60-second idle expiry, and fail-closed bucket-table exhaustion. This is a basic traffic limiter, not a complete DDoS defense.
- First-match rule evaluation, no-match DROP, saturating counters, and fail-closed invalid metadata handling.
- ARP parser restricted to Ethernet/IPv4 ARP with source-MAC consistency checks.
- IPv4 parser restricted to a 20-byte header profile, checksum/length/TTL validation, and rejection of fragments/options until explicitly supported.
- ICMPv4 Echo Request/Reply parser with checksum validation.
- UDP parser with exact length validation and IPv4 pseudo-header checksum validation when a checksum is supplied (zero checksum remains permitted for IPv4).
- TCP parser with pseudo-header checksum, data-offset, option bounds, reserved bits, and conflicting control-flag validation, connected to a bounded passive/active TCP socket state machine. The TCP profile is intentionally constrained and is not a complete RFC implementation.
- Reuse of the existing Stage 4E E1000 receive/transmit API. The network ingress poll has a fixed budget of eight frames. Egress calls firewall policy before the E1000 transmitter.
- Boot initializes the packet pool and an empty default-deny policy. The idle loop polls the E1000 receive path when the driver is available.

## Remaining implementation gates

1. **ARP/IPv4 delivery — implemented:** bounded 16-entry ARP cache with expiry, local QEMU IPv4 configuration, validated ARP replies and ARP requests for unresolved same-subnet peers, exact-local destination checks, and explicit protocol dispatch. This is a single-interface profile, not DHCP or routing.
2. **ICMP/UDP services — implemented for UDP/ICMP Echo:** ICMP Echo Reply generation; bounded 16-entry UDP endpoint registry; process-owned UDP bind/unbind/send/receive syscalls; bounded four-datagram receive queues per user socket; user-copy validation; process-exit socket cleanup; and egress firewall enforcement.
3. **Stateful firewall:** complete bounded state handling, sequence-window/retransmission policy, deterministic lifecycle and expiry regression, and no implicit established bypass. The current tracker implements UDP flow expiry and the initial TCP handshake/established/closing states but is not a complete transport stack.
4. **Anti-spoofing and rate limiting:** expand the current IPv4/ARP address-class checks with interface/subnet-aware validation, ARP cache conflict handling, configurable bucket policy, and sustained-load/eviction tests.
5. **Process boundary — UDP API implemented:** separate per-process bind, send, and receive capabilities; UDP bind/unbind/send/receive syscalls; validated user buffers and bounded payloads; process-owned sockets and exit cleanup. TCP socket capabilities and syscall surface remain part of the TCP stage.
6. **TCP state machine — bounded profile implemented:** passive listen/accept and active same-subnet connect; capability-gated socket send/receive/close; handshake, sequence/ACK validation, peer-window respect, FIN/RST, fixed 512-byte buffers, one outstanding data segment, retransmission/backoff, and bounded timeout/resource handling. It does not claim full RFC TCP.
7. **Secure transport — blocked, not implemented:** peer authentication, authenticated key establishment, AEAD, replay protection, downgrade resistance, key rotation/erasure, and fail-closed negotiation require a CSPRNG, user-space runtime, reviewed TLS library, and trust-store/time services. See `STAGE4F9_SECURE_TRANSPORT_DECISION.md`.
8. **Final verification — in progress:** host ASan/UBSan tests, malformed packet matrix, live QEMU E1000 ARP/UDP DNS packet flow, Boot Pipeline, CodeQL, documentation review, and security audit inputs for Stage 4G.

## Firewall invariants

- Empty policy means deny in both directions. No implicit allow for LAN, loopback, broadcast, or established traffic.
- Rules are bounded and deterministic; first matching rule wins.
- Malformed packets and unsupported encapsulation are rejected before policy can grant protocol-level access.
- Rule insertion validates direction/action and rejects unsupported port/protocol combinations.
- Counters saturate rather than wrap.
- User processes cannot access NIC DMA, PCI configuration, or MMIO registers.
- Resource exhaustion fails closed.

## Post-quantum cryptography requirements

Do not invent cryptographic primitives. ML-KEM is a key-encapsulation mechanism, not a payload cipher; ML-DSA is a digital-signature scheme. Candidate profiles are ML-KEM-768 (NIST FIPS 203) and ML-DSA-65 (NIST FIPS 204), subject to checking current errata, selecting a maintained vetted implementation, known-answer tests, interoperability, constant-time review, memory/performance measurement, and external cryptographic review. Derive traffic keys with a reviewed KDF and protect data with a reviewed AEAD. Keep handshakes out of interrupt context and the packet-filter fast path. No quantum-safe or secure-transport claim is permitted until the complete integration and tests pass.

## Explicit non-goals and limitations

- No claim of immunity from all hackers, zero-days, malicious firmware, physical attacks, or side channels.
- No custom cryptographic algorithm.
- No physical NIC qualification; the current baseline is QEMU E1000.
- No SMP concurrency guarantee until locking and CPU/interrupt ownership are designed.
- TCP is a constrained profile, not a complete standards-compliant TCP stack: no TCP options, window scaling, SACK, congestion control, arbitrary routing, or unbounded stream semantics.
- No TLS/AEAD secure transport or post-quantum cryptographic integration is currently implemented.
- No physical NIC qualification or general user-facing network daemon is claimed.

## Stage completion gate

Stage 4F is complete only when the selected protocol scope is integrated end-to-end, ingress and egress policy are enforced, stateful/anti-spoof/rate-limit behavior is tested, process access is capability-gated, QEMU demonstrates real packet flow and endpoint delivery, secure transport claims match the tested implementation, host sanitizer tests and CodeQL pass on the final management-branch revision, and limitations are documented. Stage 4G remains a separate security audit before Stage 5.

## Stage 4F.4 implementation notes

- A single configured local IPv4 interface is now initialized from the E1000 MAC. The initial QEMU profile uses 10.0.2.15/24; this is a test-network default, not DHCP or a general physical-LAN configuration.
- A fixed 16-entry ARP cache uses bounded storage and 30-second PIT-tick expiry. Valid ARP replies and non-probe requests can populate it; requests for the configured local address can produce replies, subject to the egress firewall.
- IPv4 ingress is delivered only when the destination exactly matches the configured local address. Routing, forwarding, DHCP, IPv4 options, fragmentation, and gateway discovery remain unsupported.
- ICMPv4 Echo Requests addressed to the local interface can generate Echo Replies, subject to egress policy.
- UDP has a fixed 16-endpoint kernel callback registry with unique nonzero ports, bounded registration, explicit unbind, and validated datagram delivery. Stage 4F.7 adds process-owned UDP sockets and capability-gated bind/unbind/send/receive syscalls.
- Packets still require explicit firewall rules in each direction. The default-deny policy is unchanged.


## Verified 4F.4 and UDP 4F.7 implementation

- Integrated commit for local ARP/IPv4/ICMP/UDP delivery: `153183806a689a05f53028622899d5e1dc331c85`. Boot Pipeline run [47632986394](https://github.com/JainTeerthYatri/ASTEROID-OS/actions/runs/47632986394) and CodeQL run [47632986389](https://github.com/JainTeerthYatri/ASTEROID-OS/actions/runs/47632986389) passed.
- UDP process capability and syscall implementation is integrated on the current management branch. QEMU verifies default-deny for UDP bind/unbind/send/receive and the authorized bind/send/receive path; host tests verify queue isolation, multi-port receive, queue exhaustion, unbind, and process teardown.
- UDP send uses same-subnet ARP resolution and returns `-11` after successfully emitting an ARP request when the neighbor is not yet cached. The initial stack has no gateway/default route.
- Firewall remains default-deny. The QEMU positive self-test installs one temporary ARP egress allow rule and resets the firewall immediately afterward.
- These milestones do not complete Stage 4F as a whole; TCP and secure transport remain separate acceptance gates.


## Verified 4F.8 bounded TCP profile

- Current verified management commit: `968035900e8516b196836d56cfce78950061abd6`.
- Boot Pipeline run [47637156558](https://github.com/JainTeerthYatri/ASTEROID-OS/actions/runs/47637156558): **success**. CodeQL run [47637156490](https://github.com/JainTeerthYatri/ASTEROID-OS/actions/runs/47637156490): **success**.
- Host sanitizer tests cover passive and active handshakes, send/receive, sequence checks, FIN/RST, retransmission exhaustion, connection/listener limits, same-subnet ARP resolution, and process ownership.
- QEMU verifies capability default-deny for UDP/TCP syscalls and authorized TCP listen/accept/unlisten plus active-connect ARP resolution.
- Security caveat: the current TCP initial-sequence generator is explicitly non-cryptographic. The firewall remains default-deny; do not add permissive TCP rules for untrusted networks before a vetted entropy provider is integrated.

## Stage 4F.5–4F.6 hardening

- Stateful TCP tracking records both peers' next sequence numbers and advertised receive windows. It rejects future ACKs and out-of-window RST/segments, accepts bounded complete retransmissions, and advances sequence state only once.
- The TCP stack respects the peer-advertised send window, advertises its remaining receive-buffer capacity, and sends a window-update ACK after userspace consumes buffered data.
- The configured interface subnet is applied to parsed IPv4 and ARP source/destination validation. This matches the current no-router, single-subnet design; it is not routed-network support.
- ARP cache entries are learned only from replies matching an outstanding request and addressed to the local IPv4/MAC. Unsolicited replies are rejected and counted; ARP requests are answered but never used to populate the cache. Unexpired IP-to-MAC conflicts are counted and rejected.
- Token-bucket limits remain fixed and bounded (64 buckets, 256-token burst, four-token refill per PIT tick, 60-second idle expiry). IPv4 uses source-IP/protocol/direction keys; ARP uses source-IP and protocol zero, with all zero-source probes sharing a bucket. This is a simple limiter, not a DDoS defense.

## Stage 4F.8 bounded TCP limits

- Fixed 512-byte send/receive buffers and one outstanding data segment per connection.
- Same-subnet active connect only; no default gateway, route selection, or retransmission across neighbor changes.
- No TCP options in the state machine, window scaling, SACK, congestion control, ECN negotiation, or full socket readiness/stream semantics.
- Initial sequence generation now uses a ChaCha20-based PRNG seeded from Limine best-effort entropy mixed with CPU RDSEED. This has not received independent cryptographic review and has no runtime reseed/health telemetry; do not treat it as a certified CSPRNG or expose TCP listeners to untrusted networks.

## Stage 4F.9 decision

Secure transport is intentionally not implemented in the kernel. The boot PRNG now fails closed when RDSEED is unavailable; the QEMU pipeline verifies both the seeded and no-RDSEED paths, including TCP socket refusal when random seeding is unavailable. The PRNG is not independently reviewed and is not a TLS-ready user-space entropy service. The architecture decision and prerequisites are recorded in `STAGE4F9_SECURE_TRANSPORT_DECISION.md`. Do not call ASTEROID's current networking quantum-safe or secure against active network attackers.

## Stage 4F.10 live QEMU packet-flow and fail-closed checks

The production boot self-test temporarily permits ARP and a narrowly scoped UDP DNS flow to QEMU SLIRP's DNS endpoint (10.0.2.3). It resolves the peer MAC using a solicited ARP reply, sends a DNS query from UDP port 53000, receives a matching DNS response through E1000 RX, ingress firewall, IPv4/UDP parsing, and the registered endpoint callback, then resets the firewall to default deny. The success marker is `ASTEROID OS: QEMU_E1000_ARP_UDP_DNS_FLOW_OK`.

The QEMU matrix also runs without RDSEED. In that mode the kernel reports `RNG_BOOT_SEED_UNAVAILABLE`, refuses TCP listen/connect with a stable error, continues the UDP DNS path, and reaches `BOOT_OK`. The marker `TCP_RANDOM_FAIL_CLOSED_OK` proves TCP does not silently fall back to predictable sequence numbers. The normal QEMU matrix requires `RNG_BOOT_SEED_READY`.

**Stage 4F.10 result:** Boot Pipeline run [47640443734](https://github.com/JainTeerthYatri/ASTEROID-OS/actions/runs/47640443734) and CodeQL run [47640443769](https://github.com/JainTeerthYatri/ASTEROID-OS/actions/runs/47640443769) passed on validation commit `c99101a46c5ad8dc808e7cc2a112eb4da464f43f`. The pipeline includes host sanitizer tests, TCP handshake-reset cleanup, production/divide/invalid-opcode QEMU boots, persistent reboot, live E1000 ARP/UDP DNS delivery, no-disk boot, and no-RDSEED TCP fail-closed behavior. The internal review and residual risks are in `STAGE4F_SECURITY_REVIEW.md`. This is not an external penetration test or formal certification.
