# Stage 4F.9.7 — Independent Interoperability and Security Validation

**Status:** In progress. The bounded integration checks below pass; production qualification and external review remain open.

## Verified checks

- **Independent TLS stack:** ASTEROID's OpenSSL 3.5.10 TLS 1.3 client, using the custom Ring 3 TCP BIO and strict peer policy, completed a bidirectional echo exchange with a GnuTLS 3.8.3 server restricted to TLS 1.3. QEMU repeated the check on all three production boot passes.
- **Hybrid TLS:** X25519MLKEM768 remains restricted and negotiated by both OpenSSL 3.5.10 endpoints; the Ring 3 client verifies the selected group and exchanges application data.
- **Sanitizer-backed parser mutation:** 8,192 deterministic mutations of a real TLS 1.3 ClientHello were parsed by an OpenSSL 3.5.10 build compiled with AddressSanitizer and UndefinedBehaviorSanitizer. The run completed without a sanitizer report. This is a bounded mutation smoke, not coverage-guided fuzzing.
- **Handshake timing guard:** each Ring 3 TLS handshake is required to complete within 1,000 kernel timer ticks (10 seconds at the configured 100 Hz tick rate). This is a regression ceiling, not a throughput or latency benchmark.
- **Memory cleanse primitive:** the Ring 3 test verifies OPENSSL_cleanse zeroes a test buffer. It does not prove that every private-key copy or all allocator/provider state is erased.
- **Certificate signatures:** ML-DSA-65 root and leaf keys are generated in Ring 3; the signed X.509 chain is verified with TLS-server purpose, authentication level, SAN identity, wrong-host rejection, and wrong-signing-key rejection.

## CI evidence

- Tested implementation commit: 6000903dd4a878cb75658da32f67544e1da3aaf9.
- Boot Pipeline run: 51807702627 — passed.
- CodeQL run: 51807702535 — passed.
- OpenSSL Freestanding Port Probe run: 51807702571 — passed.
- QEMU serial markers include GNUTLS_TLS13_RING3_INTEROP_OK, TLS13_HYBRID_RING3_E2E_OK, MLDSA65_CERT_AUTH_RING3_OK, TLS_HANDSHAKE_PERF_BOUNDS_OK, and OPENSSL_CLEANSE_ZEROING_RING3_OK on the three production boot passes.

## Remaining qualification gates

- Coverage-guided fuzzing for TLS records/handshakes, X.509/ASN.1, CRLs, Roughtime packets, and malformed certificate chains.
- Independent implementation and version matrix beyond the current GnuTLS 3.8.3 classical TLS peer; hybrid TLS interoperability with independent PQ-capable stacks.
- Latency/throughput measurements, retransmission and packet-loss behavior, memory high-water marks, and stress testing.
- Private-key lifecycle and erasure review, including provider/allocator copies and failure paths.
- Production Roughtime server and trust-anchor provisioning, reboot-resistant anti-rollback, physical entropy qualification, and hardware RTC integrity.
- Independent cryptographic review. No FIPS validation or production quantum-safe guarantee is claimed.

## Sanitizer scope note

The first Clang coverage-instrumented run reported a function-pointer type diagnostic at OpenSSL 3.5.10's generic typed-stack free callback: pd_free(OSSL_PROPERTY_DEFINITION *) is dispatched through OPENSSL_sk_pop_free(void *). The next run disables only Clang's UBSan function-type check for this upstream callback boundary; AddressSanitizer and all remaining UBSan checks stay enabled. The diagnostic is recorded for upstream/vendor review and is not silently counted as a clean full-UBSan run.
