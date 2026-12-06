# Stage 4F.9 — Secure Transport Architecture Decision

**Status:** IN PROGRESS — 4F.9.1 entropy hardening has been implemented on the development branch and is under full CI verification; secure transport is not implemented or claimed.
**Branch:** `management-asteroid-os`
**Kernel language:** Freestanding C and x86-64 Assembly remain unchanged.

## Decision

Do not implement a home-grown TLS protocol, KEM, signature scheme, KDF, or AEAD primitive in the kernel. Secure transport should be a user-space service or library once ASTEROID has the runtime and kernel interfaces required to support a maintained, independently reviewed TLS implementation.

A candidate to evaluate is OpenSSL 3.5.x in user space. Its documentation describes TLS 1.3 post-quantum key exchange groups including `X25519MLKEM768`, as well as ML-KEM and ML-DSA support. This is a candidate for a porting and interoperability study, not an approved dependency or a claim that ASTEROID is FIPS validated.

## Correct cryptographic roles

- **ML-KEM-768 (NIST FIPS 203):** key-encapsulation mechanism for establishing a shared secret. It is not the algorithm that encrypts application payloads.
- **ML-DSA-65 (NIST FIPS 204):** digital-signature scheme that may be evaluated for peer/certificate authentication.
- **TLS 1.3 key schedule / HKDF:** derives traffic secrets from the authenticated key-establishment transcript.
- **AEAD:** protects TLS records, for example an appropriately configured AES-GCM or ChaCha20-Poly1305 suite.
- **Replay and downgrade protection:** provided by the complete TLS protocol state machine and strict negotiation policy, not by ML-KEM alone.

Before selecting parameter sets or code, review the current NIST FIPS 203 and FIPS 204 errata. NIST has published planning notes identifying issues for future revisions of both standards. Limine's entropy feature is explicitly best-effort and does not guarantee hardware-grade entropy; ASTEROID therefore also requires CPU RDSEED at boot. The QEMU test proves the emulated instruction path only, not physical hardware entropy quality.

## Why integration is blocked today

1. The userland environment is a freestanding ELF shell/program model, not a POSIX environment with a C runtime, allocator, thread model, or dynamic linker suitable for a large TLS library.
2. TCP is a bounded prototype: 512-byte buffers, one outstanding data segment, same-subnet connect, and no TCP options, window scaling, SACK, congestion control, or general stream/readiness semantics.
3. The kernel now has a ChaCha20-based boot PRNG. Its production initialization requires four Limine best-effort seed values plus four RDSEED words, rejects consecutive repeated RDSEED values, XOR-mixes the sources, and rekeys before output. This improves TCP initial-sequence unpredictability, but the generator is not independently reviewed, has no runtime entropy pool/reseed or comprehensive health telemetry, and must not be treated as a certified CSPRNG or reused for TLS keys/nonces without further review. Limine explicitly describes its entropy values as best-effort and not guaranteed hardware-grade.
4. There is no trusted wall-clock service, certificate trust-store interface, hostname verification service, or secure key-storage/erasure contract.
5. No vetted TLS library has been ported, built, tested, or independently reviewed for ASTEROID's ABI and memory model.

Trying to bypass these prerequisites by adding custom cryptographic code to the kernel would create a false security claim and increase risk.

## 4F.9.1 implementation progress — entropy hardening

The first implementation pass is now present on `management-asteroid-os`:

- The deterministic seed initializer is compiled only when the explicit `ASTEROID_RANDOM_TESTING` flag is enabled; production kernel builds expose only the boot-seeded entry point.
- Production boot initialization still requires Limine seed material and successful RDSEED acquisition. There is no timestamp, PIT tick, counter, or predictable fallback.
- RDSEED acquisition is bounded to 32 attempts per 64-bit word and fails closed if the instruction is unavailable or cannot produce output. Adjacent repeated 64-bit values are rejected.
- A runtime reseed API obtains fresh RDSEED material, mixes it into the live key/nonce state, clears transient buffers, and disables the generator if reseed acquisition or validation fails.
- The generator automatically requests a reseed before output would exceed a 1 MiB per-seed output budget. A single request larger than that budget is rejected.
- The boot self-test now exercises the runtime reseed path on RDSEED-capable QEMU and requires an explicit success marker. The existing no-RDSEED QEMU test continues to verify fail-closed boot initialization.
- Host tests cover the RFC 8439 ChaCha20 known-answer vector, deterministic test-only initialization, invalid/zero reseed material, successful state refresh, and output behavior.

This is hardening and regression coverage, not independent cryptographic certification. The 1 MiB budget is a conservative implementation limit, not a NIST validation claim. The kernel generator remains single-core/single-caller state with no SMP locking; it must not be used as the TLS library's entropy provider until the runtime integration and independent review are complete. Hardware entropy quality on physical machines has not been qualified by QEMU tests.

## Required implementation sequence

1. Independently review and harden the existing kernel random generator: document RDSEED trust assumptions, add robust entropy-source health/reseed policy, test failure paths (including the QEMU no-RDSEED boot), and preserve fail-closed behavior with no fallback to timestamps or predictable counters.
2. Complete the user-space runtime and streaming socket ABI needed by a TLS implementation.
3. Add trusted time and certificate/trust-store handling, including hostname and chain validation.
4. Port a maintained TLS library as a user-space component; evaluate OpenSSL 3.5.x and the hybrid `X25519MLKEM768` TLS 1.3 group as the initial candidate.
5. Confirm current FIPS 203/FIPS 204 errata and select the peer-authentication/signature profile; do not assume ML-DSA certificate interoperability without testing it.
6. Add known-answer tests, malformed-handshake tests, TLS 1.3 interoperability against independent implementations, downgrade/replay tests, fuzzing, ASan/UBSan, memory/CPU measurements, key-erasure checks, and external cryptographic review.
7. Enable secure transport only when every mandatory test passes; fail closed when the peer cannot negotiate the required policy.

## Acceptance criteria

- No custom cryptographic primitive for TLS, KEM, signatures, KDF, or AEAD. The current ChaCha20-based kernel PRNG is a separate boot-seeded utility and is not an independently reviewed secure-transport implementation.
- No use of non-cryptographic TCP sequence state or PIT ticks as entropy. QEMU RDSEED emulation verifies the boot path, not physical hardware entropy quality.
- Peer identity is verified; no anonymous or unauthenticated fallback.
- TLS 1.3 negotiation and post-quantum/hybrid key establishment are explicitly verified in tests.
- Traffic keys are derived through the reviewed TLS key schedule and records use AEAD.
- No downgrade to an unapproved classical-only mode when policy requires the hybrid group.
- Known-answer, interoperability, sanitizer, fuzz, performance, and independent review evidence is published.
- No FIPS-compliance claim unless the exact validated module/build and operating configuration are certified.

## Standards and implementation references

- NIST FIPS 203 — ML-KEM: https://csrc.nist.gov/pubs/fips/203/final
- NIST FIPS 204 — ML-DSA: https://csrc.nist.gov/pubs/fips/204/final
- OpenSSL 3.5 TLS configuration and hybrid groups: https://docs.openssl.org/3.5/man3/SSL_CONF_cmd/
- OpenSSL 3.5 provider algorithm overview: https://docs.openssl.org/3.5/man7/
- Limine protocol entropy feature (pinned protocol revision): https://github.com/Limine-Bootloader/limine-protocol/blob/877c2d4c50e170575f8b8e7fbf7b8fa89b1dc157/PROTOCOL.md#entropy-feature
- ChaCha20 IETF block-function test vector (RFC 8439, section 2.3.2): https://datatracker.ietf.org/doc/html/rfc8439#section-2.3.2

**Current outcome:** Stage 4F.9 remains blocked. The kernel boot PRNG now requires Limine seed values mixed with RDSEED and the no-RDSEED path fails closed, but this generator has not received independent cryptographic review and is not a TLS-ready user-space entropy service. No secure transport, quantum-safe transport, or network identity guarantee is present in the current kernel.