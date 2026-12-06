# Stage 4F — Internal Security Review (Pre-Stage 4G)

**Review status:** COMPLETE for the currently implemented Stage 4F scope  
**Review type:** Internal source review and regression-evidence review; not an independent security audit, penetration test, or certification  
**Development branch:** `management-asteroid-os`  
**Review baseline:** `c99101a46c5ad8dc808e7cc2a112eb4da464f43f`  
**Boot Pipeline:** https://github.com/JainTeerthYatri/ASTEROID-OS/actions/runs/47640443734  
**CodeQL:** https://github.com/JainTeerthYatri/ASTEROID-OS/actions/runs/47640443769

## Review scope

Reviewed the integrated Ethernet/IPv4 stack, default-deny firewall, packet buffers, ARP/IPv4/ICMP/UDP/TCP parsing and delivery, connection tracking, anti-spoof/rate-limit paths, process-owned network APIs, bounded TCP sockets, and the boot-seeded random generator used for TCP initial sequence numbers.

Evidence reviewed:
- Host parser, delivery, connection-tracking, driver, and network-guard tests built with AddressSanitizer and UndefinedBehaviorSanitizer.
- RFC 8439 ChaCha20 block known-answer test.
- Production, divide-error, and invalid-opcode QEMU boot and persistent-reboot variants.
- QEMU E1000 ARP plus UDP DNS request/response through the firewall and endpoint callback.
- No-disk boot.
- QEMU boot with RDSEED disabled, verifying TCP listener/connect fail closed while UDP DNS and normal boot continue.
- CodeQL C/C++ analysis.

## Findings closed during this work

### F4F-01 — Unsolicited ARP could influence neighbour cache

**Severity before fix:** High  
**Status:** Fixed and regression-tested

The earlier receive path could learn IP-to-MAC mappings from ARP requests and did not require an outstanding request for new reply mappings. The updated implementation:
- Learns only from ARP replies matching an outstanding bounded request.
- Requires the reply to target the configured local IPv4 and MAC addresses.
- Does not learn from ARP requests; requests may be answered without populating the cache.
- Rejects and counts unsolicited replies and conflicting live IP-to-MAC claims.
- Expires pending requests and cache entries using bounded fixed-capacity tables.

Host tests cover solicited replies, unsolicited replies, request non-learning, and conflicting claims. This reduces poisoning risk but does not authenticate ARP; a same-subnet attacker may still race a legitimate outstanding request.

### F4F-02 — ARP traffic bypassed token-bucket rate limiting

**Severity before fix:** Medium  
**Status:** Fixed and regression-tested

ARP now uses the same bounded token-bucket framework with protocol key zero. Nonzero sender IPv4 addresses receive per-source buckets; zero-source ARP probes share a bucket. The fixed table and refill policy remain a basic limiter, not DDoS protection.

### F4F-03 — TCP conntrack did not fully bound sequence/ACK windows

**Severity before fix:** Medium  
**Status:** Fixed and regression-tested

Connection tracking now validates sequence and acknowledgement numbers against the peer's expected sequence and advertised window, rejects future ACKs and out-of-window RST/segments, accepts complete bounded retransmissions without advancing state twice, and requires the complete segment (payload plus FIN sequence consumption) to fit within the receive window.

### F4F-04 — TCP send/receive window handling was incomplete

**Severity before fix:** Medium  
**Status:** Fixed within the bounded TCP profile

The stack respects the peer-advertised send window, advertises remaining receive-buffer capacity, and sends a window-update ACK after userspace consumes buffered data. It remains a deliberately constrained profile, not a complete RFC TCP implementation.

### F4F-05 — IPv4 anti-spoof checks did not reject subnet network/broadcast host addresses

**Severity before fix:** Medium  
**Status:** Fixed and regression-tested

The configured subnet mask must be nonzero and contiguous. IPv4/ARP source and destination checks reject subnet network/broadcast host values for ordinary subnets, while preserving the defined /31 and /32 handling.

### F4F-06 — Valid RST during a TCP handshake was dropped by conntrack

**Severity before fix:** Medium  
**Status:** Fixed and regression-tested

A valid RST response to an outbound SYN, or a valid client reset after SYN-ACK, was previously rejected by the conntrack handshake states. That prevented the TCP state machine from seeing the reset and could leave a half-open entry until timeout. The tracker now admits only strict, sequence/ACK-valid reset flag combinations in `SYN_SENT` and `SYN_RECEIVED`, clears the entry, and passes the packet onward. Host regression tests cover server refusal and client abort and assert that the connection-tracking entry is removed.

## Residual risks — not closed by this review

1. **No authenticated secure transport.** There is no TLS 1.3, peer/certificate authentication, AEAD record layer, replay/downgrade protection, ML-KEM, or ML-DSA integration. Stage 4F.9 remains blocked. Do not expose TCP services to untrusted networks.
2. **Boot PRNG assurance is limited.** The kernel uses an RFC 8439 ChaCha20 core in a small rekeying PRNG, seeded from Limine best-effort values mixed with CPU RDSEED. It has a known-answer test and fail-closed behavior when RDSEED is unavailable, but no independent cryptographic review, runtime entropy pool/reseed, comprehensive health telemetry, or user-space random service. QEMU RDSEED is emulated and does not prove physical hardware entropy quality. Do not claim FIPS validation or use it as a substitute for a reviewed TLS library.
3. **TCP is a constrained profile.** Fixed 512-byte buffers, one outstanding data segment, same-subnet active connect, and no TCP options, window scaling, SACK, congestion control, ECN, general routing, or complete POSIX stream/readiness semantics.
4. **No general IP network.** One configured IPv4 interface only; no DHCP, gateway routing, IPv6, fragmentation, or general multi-interface route selection.
5. **ARP remains unauthenticated.** Solicited-only learning prevents unsolicited cache updates, but an attacker on the same L2 segment can race an outstanding ARP request. There is no cryptographic neighbour authentication or static trust database.
6. **Rate limiting is not a DDoS system.** Source-IP keys can be spoofed; ARP probe traffic shares a source-zero bucket; the 64-bucket table is fixed and fail-closed on exhaustion.
7. **Concurrency and hardware limits.** The tested kernel is single-CPU QEMU scope. SMP locking, IOMMU/DMA isolation, interrupt-driven NIC operation, other NIC families, and physical hardware qualification are not established.
8. **No formal assurance.** No kernel-wide fuzzing campaign, formal verification, external penetration test, independent cryptographic review, or hostile-firmware assessment has been completed.

## Handoff to Stage 4G

Stage 4G should independently audit the firewall rule engine and all packet parsing/length arithmetic; ARP pending/cache transitions; rate-bucket exhaustion and spoofing; TCP state transitions and wraparound; user-copy/capability boundaries; random-source assumptions; and E1000 DMA/lifecycle behavior. It should include fuzzing, fault injection, and hardware-specific threat analysis.

**Conclusion:** Stage 4F.10's automated validation and internal pre-4G review are complete for the implemented scope. Stage 4F as a whole is **not complete** because Stage 4F.9 secure transport remains blocked and the residual risks above remain open.
