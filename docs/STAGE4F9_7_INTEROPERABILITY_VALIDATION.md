# Stage 4F.9.7 — Independent Interoperability and Security Validation

**Status:** In progress. The bounded integration checks below pass; production qualification and external review remain open.

## Verified checks

- **Independent TLS stack:** ASTEROID's OpenSSL 3.5.10 TLS 1.3 client, using the custom Ring 3 TCP BIO and strict peer policy, completed a bidirectional echo exchange with a GnuTLS 3.8.3 server restricted to TLS 1.3. QEMU repeated the check on all three production boot passes.
- **Hybrid TLS:** X25519MLKEM768 remains restricted and negotiated by both OpenSSL 3.5.10 endpoints; the Ring 3 client verifies the selected group and exchanges application data.
- **Sanitizer-backed parser mutation:** 8,192 deterministic mutations of a real TLS 1.3 ClientHello were parsed by an OpenSSL 3.5.10 build compiled with AddressSanitizer and UndefinedBehaviorSanitizer. The run completed without a sanitizer report. In addition, the Boot Pipeline runs separate Clang libFuzzer targets against the TLS ClientHello parser and X.509 certificate/CRL DER parsers (15 seconds and up to 100,000 runs per target, with ASan and UBSan except the documented function-type exclusion). The latest run passed both targets. These are bounded CI fuzzing gates, not exhaustive or long-duration coverage.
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

- Longer-duration fuzzing remains open. CI now retains the bounded TLS, Roughtime, and X.509 seed/corpus directories as 14-day artifacts. The X.509 DER fuzzer exercises certificate, CRL, certificate-request, distinguished-name, and extension decoders (15 seconds, up to 100,000 runs, 16 KiB input cap). A separate sanitizer-backed X.509 chain-verification fuzzer uses a generated local CA trust anchor and valid server leaf seed, then mutates the leaf through OpenSSL's server-purpose, hostname-constrained verification path. TLS record/handshake input is fuzzed in fragmented chunks. These are bounded CI gates, not complete ASN.1 or chain-verification qualification.
- Independent implementation and version matrix beyond the current GnuTLS 3.8.3 classical TLS peer; hybrid TLS interoperability with independent PQ-capable stacks.
- Latency/throughput measurements, retransmission and packet-loss behavior, memory high-water marks, and stress testing.
- Private-key lifecycle and erasure review, including provider/allocator copies and failure paths.
- Production Roughtime server and trust-anchor provisioning, reboot-resistant anti-rollback, physical entropy qualification, and hardware RTC integrity.
- Independent cryptographic review. No FIPS validation or production quantum-safe guarantee is claimed.

## Sanitizer scope note

The first Clang coverage-instrumented run reported a function-pointer type diagnostic at OpenSSL 3.5.10's generic typed-stack free callback: pd_free(OSSL_PROPERTY_DEFINITION *) is dispatched through OPENSSL_sk_pop_free(void *). The next run disables only Clang's UBSan function-type check for this upstream callback boundary; AddressSanitizer and all remaining UBSan checks stay enabled. The diagnostic is recorded for upstream/vendor review and is not silently counted as a clean full-UBSan run.


## Latest maintenance validation

- Security workflow action references were updated to the pinned CodeQL v4.39.7 action commit in management commit d828788eff0fbf531d19b877528f233a07afab63.
- Boot Pipeline run 52543096366 — passed, including TLS ClientHello libFuzzer and X.509 certificate/CRL DER libFuzzer steps.
- CodeQL run 52543096379 — passed.
- The OpenSSL Freestanding Port Probe was not triggered by this workflow-only change; its previously recorded passing run remains 51807702571 on the earlier tested implementation commit. Do not interpret it as validation of the latest commit.
- Stage 4F.9.7 remains in progress; these CI results do not close the independent review, production trust/entropy, anti-rollback, hardware, stress, or private-key lifecycle gates.

## Roughtime parser fuzzing maintenance

- Added `tests/roughtime_response_libfuzzer.c` and a Boot Pipeline Clang libFuzzer target for the bounded Roughtime response parser/verifier. The target uses AddressSanitizer and UndefinedBehaviorSanitizer (with only the documented OpenSSL function-type callback check excluded), a 1,036-byte maximum input, a 2-second per-input timeout, and a 15-second / 100,000-run CI budget.
- The harness builds a fixed, deterministic request and mutates arbitrary response bytes. The CI corpus starts empty and is ephemeral; this is a bounded smoke-fuzz gate, not retained-corpus, valid-response coverage or long-duration qualification.
- Commit `e3f909278621382ea4a2e192b38d53d77567f72d`: Boot Pipeline run 52549335746 — passed, including the Roughtime fuzz target; CodeQL run 52549335688 — passed.
- Stage 4F.9.7 remains in progress. Seeded valid/malformed Roughtime response corpus coverage, longer fuzz campaigns, and independent cryptographic qualification remain open.
