# Stage 4F.9.3 — Cryptographic Dependency Evaluation

**Evaluation date:** 2026-12-06  
**Status:** OpenSSL 3.5.10 LTS selected as the primary *porting candidate*. This is not yet an adopted runtime dependency and no TLS or certificate-verification feature is enabled.

## Candidate decision

### Primary candidate: OpenSSL 3.5.10 LTS

- The 3.5.10 patch release was published on 2026-12-01. Pin the exact release artifact and verify SHA-256 before building.
- OpenSSL 3.5 is an LTS line supported until 2030-04-08.
- OpenSSL 3.5 provides ML-KEM, ML-DSA and hybrid TLS 1.3 groups including `X25519MLKEM768`. The 3.5 documentation lists that hybrid group first in the default TLS 1.3 group list; ASTEROID will configure and test the intended group explicitly rather than rely on a changing default.
- OpenSSL 3.x is Apache-2.0 licensed.
- The 3.5.10 release is a security patch update; it must replace older 3.5.x snapshots in the porting probe.

Sources:
- https://github.com/openssl/openssl/releases/tag/openssl-3.5.10
- https://www.openssl-library.org/roadmap/
- https://docs.openssl.org/3.5/man3/SSL_CONF_cmd/
- https://docs.openssl.org/3.5/man7/OSSL_PROVIDER-default/
- https://github.com/openssl/openssl

### Alternative evaluated: wolfSSL 5.9.4

wolfSSL is attractive for embedded/custom-I/O environments and its 5.9.4 release includes additional post-quantum work. The currently published open-source download is GPLv3; the vendor offers a separate commercial license. ASTEROID-OS currently has no repository-level LICENSE file, so adopting wolfSSL would create an unresolved distribution/licensing decision. It is not selected for this porting probe.

Source: https://www.wolfssl.com/download/

## Porting probe result

The pinned 3.5.10 static-library build completed successfully in GitHub Actions. A link-only probe that references the intended TLS 1.3 client path, custom BIO callbacks, explicit certificate-verification time, RAND API, ML-KEM-768 and ML-DSA-65 also linked OpenSSL's internal archive dependencies.

The selected link probe currently leaves 47 external runtime symbols unresolved. The remaining set is primarily:
- basic allocation and memory/string functions;
- ctype, errno, fortified-libc and conversion helpers exposed by the Linux host build;
- monotonic/realtime clock and UTC conversion functions;
- process identity and environment lookups;
- directory/stat functions that will be unavailable to the in-memory certificate store.

The reduced build no longer requires POSIX socket or stdio symbols in the selected link probe. Directory operations will be stubbed to fail closed; certificates will be loaded from memory. The unresolved-symbol list is preserved in the CI artifact `asteroid-openssl-3.5.10-port-probe` as `link-probe-unresolved-symbols.txt`.

**Interpretation:** the OpenSSL candidate is buildable as static archives and its required TLS/PQC code paths can be selected by the linker. It is not yet freestanding or runnable in ASTEROID. The next task is a small ASTEROID C runtime and platform shim, followed by a Ring 3 link/run probe. Do not interpret this result as TLS functionality or cryptographic validation.

## ASTEROID-specific porting constraints

The current user-space layer is a freestanding syscall wrapper environment, not a POSIX system. It does not yet provide a complete C runtime, allocator, standard file descriptors, POSIX sockets, an OS entropy syscall, or authenticated UTC.

The OpenSSL build probe therefore disables facilities that must not be silently mapped to Linux host services:

- static libraries only; no shared objects or dynamically loaded providers;
- no threads, async engine, DSO, socket BIO, stdio BIO, or POSIX file I/O;
- no filename-based certificate loading; certificate material must be supplied from ASTEROID VFS memory buffers;
- no automatic host entropy source (`--with-rand-seed=none`); runtime integration must fail closed until an explicit ASTEROID random source is installed and verified;
- custom BIO over the ASTEROID stream ABI;
- explicit authenticated UTC passed to certificate verification; RTC, PIT ticks, unauthenticated NTP/DNS/DHCP and host wall-clock time are not trust anchors.

The first probe compiles static `libcrypto` and `libssl` for the x86-64 build environment and inventories unresolved external symbols. A successful host-target compile is only a build-feasibility result; it does not prove the libraries can run in Ring 3 or that their platform dependencies have been safely replaced.

## Entropy and time policy

The kernel currently has a fail-closed RDSEED-seeded ChaCha generator. It is not independently reviewed or FIPS validated. A Ring 3 random-byte syscall and a reviewed seed-source adapter are prerequisites. Do not claim OpenSSL is seeded merely because the kernel generator reports ready; test syscall failure, reseed failure, and provider initialization failure explicitly.

Trusted UTC remains separate from monotonic timer ticks. Certificate verification must fail closed if the authenticated time statement is absent, expired, replayed, rolled back, or outside its stated uncertainty bounds.

## NIST standards review gate

- FIPS 203 (ML-KEM) has a NIST planning note identifying an issue and pointing to its errata spreadsheet.
- FIPS 204 (ML-DSA) has a NIST planning note identifying minor issues and pointing to its errata spreadsheet.
- Re-check both current NIST errata spreadsheets and applicable SP 800-227 guidance before freezing parameter sets, encodings, or interoperability vectors.

Sources:
- https://csrc.nist.gov/pubs/fips/203/final
- https://csrc.nist.gov/pubs/fips/204/final
- https://csrc.nist.gov/pubs/sp/800/227/final

## FIPS and security claims

The OpenSSL downloads page currently lists a 3.5.9 FIPS validation entry; that does not establish that the 3.5.10 build, ASTEROID's build configuration, or ASTEROID's platform integration is validated. No FIPS 140 claim is made. No secure-transport, quantum-safe-transport, or authenticated-network-identity claim is made until the relevant implementation and independent validation gates pass.

## Next implementation order

1. Complete the OpenSSL 3.5.10 static build and unresolved-symbol probe.
2. Add a capability-gated Ring 3 random-byte syscall backed by the existing kernel CSPRNG; test failure and concurrency paths.
3. Add only the minimal freestanding runtime and ASTEROID platform adapters required by the measured unresolved-symbol list.
4. Implement authenticated time statement verification and rollback/replay protection.
5. Add memory-backed certificate loading and strict X.509 policy tests.
6. Only after these gates, integrate TLS 1.3 over the custom stream BIO and test hybrid ML-KEM key exchange interoperability.
7. Keep ML-DSA certificate authentication as a separately tested authentication/interoperability gate.

No cryptographic primitive, TLS protocol, KEM, signature scheme, KDF, or AEAD is to be implemented from scratch in the kernel.
