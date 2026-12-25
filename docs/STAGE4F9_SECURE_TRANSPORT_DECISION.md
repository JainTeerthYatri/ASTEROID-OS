# Stage 4F.9 — Secure Transport Architecture Decision

**Status:** Stages 4F.9.1–4F.9.6 pass their deterministic QEMU integration gates. Stage 4F.9.7 has passed independent GnuTLS 3.8.3 TLS 1.3 echo interoperability, an 8,192-case ASan/UBSan TLS ClientHello mutation smoke, a 10-second handshake ceiling, and an OPENSSL_cleanse zeroing primitive test. Coverage-guided fuzzing, production trust/entropy qualification, performance benchmarking, private-key erasure review, and external cryptographic review remain open.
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

## Remaining platform and production limitations

1. The userland environment is a freestanding ELF shell/program model, not a POSIX environment with a C runtime, allocator, thread model, or dynamic linker suitable for a large TLS library.
2. TCP remains a bounded prototype: 512-byte buffers, one outstanding data segment, same-subnet connect, no negotiated window scaling/SACK/congestion control, and a single-socket readiness wait. Peer TCP options are validated and ignored; they are not negotiated.
3. The kernel now has a ChaCha20-based boot PRNG. Its production initialization requires four Limine best-effort seed values plus four RDSEED words, rejects consecutive repeated RDSEED values, XOR-mixes the sources, and rekeys before output. This improves TCP initial-sequence unpredictability, but the generator is not independently reviewed, has no runtime entropy pool/reseed or comprehensive health telemetry, and must not be treated as a certified CSPRNG or reused for TLS keys/nonces without further review. Limine explicitly describes its entropy values as best-effort and not guaranteed hardware-grade.
4. The current trusted-time and X.509 path is an in-memory QEMU-verified implementation; persistent anti-rollback, production trust-anchor provisioning, live public Roughtime server qualification, and secure key-storage/erasure contracts remain open.
5. OpenSSL 3.5.10 is statically built and exercised in Ring 3. Real classical and hybrid TLS 1.3 handshakes pass over the custom TCP BIO against a separately built OpenSSL 3.5.10 host peer; classical TLS 1.3 also interoperates with an independent GnuTLS 3.8.3 echo server. The deterministic ASan/UBSan ClientHello mutation test passes, but coverage-guided fuzzing and external review remain open.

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

## 4F.9.2 implementation progress — initial user-space stream ABI

The development branch now contains an initial, deliberately bounded user-mode API:

- `user/include/asteroid/syscall.h` publishes syscall ABI version 1 and the stable syscall numbers. The documented calling convention is `INT 0x80`, syscall number in RAX, and up to three arguments in RDI/RSI/RDX; negative errno values are returned in RAX.
- `user/include/asteroid/stream.h` defines the initial stream handle and API.
- `user/lib/stream.c` implements listen, accept, connect, send, receive, and close wrappers over the existing kernel TCP syscalls.
- `asteroid_stream_status()` and syscall 21 expose nonblocking readiness bits: connected, readable, writable, and closing. The kernel validates process capabilities and socket ownership before returning status; stale handles return `-9`.
- The API validates null handles, zero ports, zero/oversized transfers, and clears a handle only after a successful close.
- Host TCP stack regression tests now assert readiness transitions across established, readable, drained, closing, wrong-owner, and stale-handle states, alongside the existing handshake and payload send/receive tests.
- TCP close now accepts a process holding bind, send, or receive capability; the TCP stack still checks that the socket belongs to the calling PID, allowing outbound-only clients to release their own sockets without granting cross-process access.
- `tests/user/stream_abi_compile.c` and a CI compile gate check that both the runtime and a representative user program compile as freestanding x86-64 objects with warnings treated as errors.

The API exposes the existing TCP implementation's bounded contract: 512-byte maximum transfer, one outstanding data segment, and active connect can return `-11` while ARP resolution is pending. A new `asteroid_stream_wait()` / syscall 22 provides blocking readiness waits with an optional timer-tick timeout. It rechecks socket state after each scheduler wake; it does not busy-spin. The nonblocking status snapshot remains available. This is a single-socket wait primitive, not poll/select or a multi-descriptor event queue. The ABI still has no general descriptor table, general-purpose C runtime, allocator, dynamic linker, TLS, or certificate service.

A Ring 3 ELF smoke program calls the user wrappers through the real `INT 0x80` path. In the RDSEED-ready production QEMU boot, it connects to a host TCP echo peer, exchanges a 23-byte payload, verifies connected/readable readiness, verifies a bounded timeout while no data is ready, receives the echoed payload, observes peer closing, closes the socket, and confirms the stale handle is retired. The CI workflow requires the `STREAM_TCP_RING3_E2E_AND_WAIT_OK` marker and verifies the host peer received the payload. The no-RDSEED QEMU boot continues to verify fail-closed connect behavior and the `STREAM_ABI_RING3_EXECUTION_OK` marker. The wait remains a single-socket primitive, not poll/select or a multi-descriptor event queue.

## 4F.9.3 implementation progress — trusted time and X.509 (QEMU-verified)

The current management checkpoint has an end-to-end deterministic QEMU test path for the trusted-time-to-certificate decision:

- OpenSSL 3.5.10 is fetched from a pinned release archive and SHA-256 verified, then built as freestanding static `libcrypto.a` and `libssl.a` archives.
- The Ring 3 OpenSSL smoke ELF is linked against the selected runtime and crypto objects with no unresolved symbols in the selected executable path; ELF W^X, size, and unsupported AVX checks are enforced.
- The Ring 3 test performs six Roughtime v1 TCP queries (two chained measurements from each of three distinct pinned test operators), verifies signed responses and the quorum consensus, and checks the `ROUGHTIME_TCP_QUORUM_E2E_OK` serial marker. The host-side test peer logs are checked for the expected request counts.
- A trusted-time snapshot is accepted only from the resulting multi-server sample and monotonic tick source. Snapshot age, uncertainty, expiry, and nondecreasing-time constraints are enforced by the snapshot API.
- The X.509 verifier checks the full server chain at both endpoints of the authenticated UTC uncertainty interval, enforces SAN hostname matching (never CN fallback), server-auth purpose, strict chain policy, authentication level, bounded depth, and mandatory CRL checking.
- QEMU fixtures verify acceptance for the expected SAN, rejection of a mismatched hostname, rejection when the CRL is absent, and rejection when trusted time places the leaf outside its validity window.
- The production QEMU serial log contains `OPENSSL_RING3_RUNTIME_OK` and `ROUGHTIME_TCP_QUORUM_E2E_OK`; the artifact was inspected from the passing Boot Pipeline run. Boot Pipeline, CodeQL, and the OpenSSL port probe all passed at the same HEAD.

This closes the deterministic QEMU implementation and integration gate for 4F.9.3. It does not claim public live-server availability, production trust-anchor/server-list provisioning, persistent anti-rollback, physical hardware entropy qualification, independent cryptographic review, or FIPS validation. Those deployment/security qualifications remain explicit follow-up gates.

## Required implementation sequence

1. Independently review and harden the existing kernel random generator: document RDSEED trust assumptions, add robust entropy-source health/reseed policy, test failure paths (including the QEMU no-RDSEED boot), and preserve fail-closed behavior with no fallback to timestamps or predictable counters.
2. Complete the user-space runtime and streaming socket ABI. The bounded stream wrappers, nonblocking readiness snapshot, blocking single-socket wait, QEMU Ring 3 payload exchange, readiness wake-up, timeout, close, and stale-handle cleanup checks are complete. General descriptor tables, multi-descriptor poll/select, and a full POSIX runtime remain outside this stage.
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

**Current outcome:** Stages 4F.9.1–4F.9.6 pass their deterministic QEMU integration gates. The Boot Pipeline, CodeQL, and OpenSSL freestanding port probe passed on commit 6000903dd4a878cb75658da32f67544e1da3aaf9. QEMU verifies the Roughtime quorum, authenticated-time X.509 policy, classical TLS 1.3, hybrid X25519MLKEM768 TLS 1.3, ML-DSA-65 signed certificate-chain validation, a 10-second TLS handshake ceiling, and the OPENSSL_cleanse zeroing primitive. Stage 4F.9.7 also passes an independent GnuTLS 3.8.3 TLS 1.3 echo exchange over Ring 3 TCP and 8,192 deterministic TLS ClientHello mutations against ASan/UBSan-instrumented OpenSSL 3.5.10. This is bounded integration evidence, not a full coverage-guided fuzz campaign, comprehensive performance benchmark, proof of private-key erasure, FIPS validation, or production quantum-safe guarantee. Production server/trust-anchor provisioning, persistent anti-rollback, physical entropy qualification, full parser fuzzing, performance measurement, and external cryptographic review remain open.
