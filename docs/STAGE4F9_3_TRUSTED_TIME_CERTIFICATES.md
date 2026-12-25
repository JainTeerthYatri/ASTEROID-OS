# Stage 4F.9.3 — Trusted Time and Certificate Trust Architecture

**Status:** IMPLEMENTATION IN PROGRESS — Ring 3 CSPRNG and OpenSSL runtime smoke tests pass in QEMU; the RFC 10049 Roughtime v1 request/verifier, same-subnet TCP client, three-server/two-pass measurement sequence, and monotonic in-memory snapshot helper are implemented. Positive and negative signed-response fixtures pass in the Ring 3 QEMU smoke suite. Six-response consensus aggregation is independently tested for valid quorum output, causal-order rejection, uncertainty-envelope rejection, malformed samples, and per-measurement binding to the expected pinned server key. The client waits for the TCP three-way handshake's CONNECTED event before sending Roughtime requests. The complete six-response/two-pass exchange passes in QEMU against three deterministic, independently keyed TCP test peers. This is a transport fixture, not evidence of reachability or trustworthiness of public Roughtime servers. Public live-server transport and production server-list provisioning remain open. Pinned server-list provisioning and protected persistence remain incomplete. The Ring 3 TCP BIO adapter for OpenSSL TLS has been added and is now included in the freestanding compile/link probe; a real TLS 1.3 handshake, peer-certificate validation through authenticated trusted time, and QEMU client/server exchange remain required before Stage 4F.9.4 can be marked complete.
**Branch:** `management-asteroid-os`
**Kernel language:** Freestanding C and x86-64 Assembly remain unchanged.

## Security objective

Provide user-space TLS clients with a time value that can be used for certificate validity checks, while preserving a strict distinction between:
- monotonic elapsed time, which the kernel can provide from its timer;
- an untrusted wall-clock estimate, which may be useful for display and diagnostics; and
- authenticated wall-clock time, which alone may authorize X.509 validity-window decisions.

A PIT tick count, QEMU clock, CMOS/RTC reading, filesystem timestamp, DHCP option, DNS response, or unauthenticated NTP response is never trusted time.

## Bootstrap decision

Do not bootstrap certificate validation by simply disabling certificate-date checks. That creates a permanent bypass.

The selected bootstrap protocol is **Roughtime v1 (RFC 10049, October 2026)**, implemented through OpenSSL's Ed25519 and SHA-512 APIs. RFC 10049 is an IETF Experimental Protocol, not Standards Track. Its request carries a fresh 32-byte nonce and the hash of a locally pinned long-term Ed25519 key. Its response carries a delegated-key certificate, signed time response, and Merkle inclusion proof binding the response to the exact request packet. The signed time is a midpoint plus a nonzero uncertainty radius.

Implementation requirements:
- Domain-separated Ed25519 signatures for the delegated key and signed response.
- A locally provisioned long-term server public key; no key learned from unauthenticated DNS or the network.
- Exact nonce echo and Merkle proof over the complete request packet, preventing replay against a fresh request.
- Delegated-key MINT/MAXT validity interval and a policy-bounded RADI uncertainty radius.
- A bounded monotonic snapshot lifetime and an in-session interval-intersection check that rejects rollback.
- No use of RTC, host wall-clock, filesystem timestamps, DHCP, DNS, or unauthenticated NTP as a trust source.

Roughtime v1 uses Ed25519, which is not post-quantum secure; RFC 10049 explicitly notes this limitation. This time-bootstrap signature is not a substitute for the separate ML-KEM/ML-DSA transport and identity work.

RFC 10049 recommends at least three operational servers operated by different parties and a repeated measurement sequence to detect inconsistent server behavior. The current ASTEROID code implements packet construction, single-response cryptographic verification, an in-memory monotonic snapshot primitive, a TCP query client over Ring 3 streams, and the RFC three-server/two-pass measurement sequence. The transport sends/receives in 512-byte stream chunks, is limited by the current kernel TCP stack to directly connected IPv4 peers, and has no DNS or gateway routing. A deterministic three-peer TCP test fixture is present, and the complete six-response/two-pass QEMU test passes against deterministic test peers. Even after it passes, this fixture will not establish reachability or trustworthiness of public Roughtime servers. UDP is not used because the current UDP payload cap is smaller than the RFC-sized request. Production image-pinned server-list provisioning and protected persistent anti-rollback state remain incomplete. The snapshot API refuses a single-server sample and requires a three-operator measurement.

A valid signature alone is insufficient if the response can be replayed. A fresh nonce plus the request-bound Merkle proof prevents replay of an old response to a new request. The current snapshot rollback check is in-memory only; it does not survive reboot. Consensus interval aggregation is separated from socket I/O so its causal ordering, uncertainty envelope, and binding of each sample to the expected pinned server key can be verified deterministically. If secure persistent anti-rollback storage is unavailable, the service must require fresh authentication after reboot and must not claim reboot-resistant rollback protection.

The pinned key is a trust anchor, not a certificate discovered through the unauthenticated network. Key rotation requires an update authenticated by an already trusted key or a separately verified OS update. Unknown key IDs, expired key metadata, invalid signatures, nonce mismatch, stale sequence values, malformed encodings, and excessive uncertainty all fail closed.

## Time model and API boundary

The kernel exposes only monotonic ticks. A user-space time service owns wall-clock policy and publishes an immutable snapshot through a narrow IPC/shared-page contract once that facility exists.

The current user-space snapshot helper stores an authenticated UTC midpoint, uncertainty radius, monotonic reference ticks, monotonic expiry, generation, and source key ID. It intersects a new sample interval with the predicted previous interval and rejects disjoint/backward samples. The current timer ABI is 100 ticks/second; the helper applies a conservative 1000 ppm elapsed-time drift budget, a one-hour maximum snapshot age, and a 60-second hard uncertainty ceiling. This timer-drift budget is a software policy bound, not a physical-hardware qualification.

The intended future service contract remains:

- `state`: `UNAVAILABLE`, `UNTRUSTED`, or `AUTHENTICATED`;
- `utc_seconds`: signed UTC seconds at the snapshot reference point;
- `monotonic_ticks`: kernel tick value captured with the UTC sample;
- `uncertainty_ms`: maximum stated uncertainty at that point;
- `source_key_id` / quorum identifier: identity of the pinned signer set;
- `generation`: in-session update generation;
- `valid_until_ticks`: monotonic expiry deadline.

Consumers derive current UTC by adding elapsed monotonic time to the authenticated snapshot. They must reject the snapshot after its monotonic validity deadline, on arithmetic overflow, or if uncertainty exceeds the caller's policy. They must never silently downgrade an authenticated-time request to an untrusted RTC/NTP value.

The service must not set or step the kernel monotonic clock. Wall-clock correction updates a new snapshot and never moves monotonic time backwards.

## Certificate validation contract

A future TLS/X.509 verifier must require all of the following before accepting a peer:
1. An authenticated-time snapshot within policy and with acceptable uncertainty.
2. A configured trust store rooted in locally provisioned trust anchors.
3. Complete chain construction to an enabled trust anchor.
4. Signature and algorithm policy checks, including rejection of disabled algorithms and weak parameters.
5. Validity-window checks using authenticated UTC plus the uncertainty interval. If the uncertainty interval overlaps a certificate's not-yet-valid or expired boundary, reject rather than guess.
6. Subject Alternative Name hostname/IP matching against the requested reference identity; Common Name fallback is not sufficient.
7. Basic Constraints, Key Usage, Extended Key Usage, path-length, critical-extension, name-constraint, and revocation policy checks supported by the selected maintained library.
8. Explicit failure for missing time, missing trust anchors, malformed certificates, unsupported critical extensions, and unverifiable revocation requirements.

Certificate parsing and verification belong in the vetted user-space TLS/crypto library. The kernel must not grow a custom ASN.1, X.509, CMS, signature, or certificate-chain implementation.

## Clock and rollback handling

- Keep the monotonic tick source separate from UTC.
- Track uncertainty and maximum authenticated snapshot age.
- Never reduce a previously accepted in-session UTC estimate.
- Reject stale/replayed signed statements.
- Persist anti-rollback metadata only through storage whose integrity and rollback properties are documented. The current ordinary filesystem is not assumed to be tamper-proof.
- On reboot, treat time as unavailable until a fresh authenticated statement is validated, unless a future protected persistence design proves otherwise.
- An RTC value may seed a clearly marked untrusted display estimate, but it cannot satisfy certificate checks.
- If the pinned trust anchor is unavailable or the time service cannot authenticate a fresh statement, TLS connections requiring certificate validation remain unavailable.

## Dependency order

1. 4F.9.2 TCP payload exchange, readiness wake/timeout, and socket lifecycle validation — COMPLETE.
2. Add the capability-gated Ring 3 random-byte syscall backed by the kernel CSPRNG — COMPLETE. The ABI is limited to 4096 bytes per call, requires `ASTEROID_CAP_RANDOM`, and fails closed when the generator is unavailable.
3. Port and validate the selected maintained user-space cryptographic dependency. OpenSSL 3.5.10 LTS static archives build; the selected freestanding TLS/PQC/RAND/Roughtime/trusted-time link probe has zero unresolved symbols. The complete archives still expose 53 external symbols in broader/unused code paths.
4. Route OpenSSL RAND requests through the capability-gated ASTEROID kernel CSPRNG and verify OpenSSL/X.509/ML-KEM smoke operations in Ring 3 QEMU — initial smoke gate passes.
5. Implement and test Roughtime v1 request construction, delegated Ed25519 signatures, Merkle proof, nonce/replay checks, and bounded RADI.
6. Add the in-memory monotonic UTC snapshot, expiry, uncertainty, and in-session rollback checks; add server-list provisioning and the RFC multi-server/two-pass consistency policy.
7. Integrate the verified time snapshot with strict certificate validity, hostname, chain, and revocation policy.
8. Only then permit TLS clients to consume authenticated time.

This ordering avoids introducing an unaudited cryptographic primitive or a fake trusted clock merely to unblock TLS.

## Required tests

- Valid signed response with matching nonce and current sequence.
- Modified time, key ID, nonce, sequence, signature, and domain-separation label.
- Replayed response and stale sequence.
- Unknown/rotated/revoked signer key.
- Malformed and truncated encodings, oversized fields, integer overflow, and invalid UTC ranges.
- Uncertainty above policy and validity interval overlapping certificate boundaries.
- Monotonic wrap/overflow handling and expired snapshot.
- Ring 3 random service: authorized output, distinct successive outputs, capability denial, invalid user pointer, oversized request, and no-RDSEED fail-closed behaviour.
- Reboot with no protected anti-rollback state: service remains unavailable until fresh authentication.
- RTC-only, PIT-only, DHCP-only, DNS-only, and unauthenticated NTP-only cases: certificate validation remains blocked.
- Certificate hostname mismatch, invalid chain, expired/not-yet-valid leaf or intermediate, unsupported critical extension, and missing trust anchor.

## Explicit non-claims

This work does not yet provide a production trusted-time service, multi-server Roughtime consensus, reboot-resistant anti-rollback, a live network Roughtime client, or an X.509 verifier that consumes authenticated UTC. It does not establish secure boot, protected persistent anti-rollback storage, or hardware RTC integrity. No TLS client may claim authenticated peer identity until the implementation and tests above pass.

**Current outcome:** 4F.9.2 is complete and runtime-verified. OpenSSL 3.5.10 static archives and the selected freestanding dependency probe pass; the selected TLS/PQC/RAND/Roughtime/time-snapshot path has zero unresolved link symbols, while the full archive inventory still lists 53 external symbols. The kernel-backed OpenSSL RAND adapter, strict X.509 policy smoke tests, and ML-KEM-768 round-trip smoke test pass in Ring 3 QEMU. Roughtime v1 request/response verification, signer-bound six-response consensus, monotonic snapshot checks, and the complete six-response/two-pass TCP QEMU test harness is present but remains unverified. Public live-server transport, production image-pinned server provisioning, protected persistent anti-rollback, and connecting authenticated time to certificate validation remain open.
