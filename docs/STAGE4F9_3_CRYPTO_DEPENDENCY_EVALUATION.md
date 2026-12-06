# Stage 4F.9.3 — Cryptographic Dependency Evaluation

**Evaluation date:** 2026-12-06  
**Status:** OpenSSL 3.5.10 LTS remains the primary vetted runtime candidate. Static archives, selected freestanding dependency linking, and the initial Ring 3 OpenSSL/RAND/X.509/ML-KEM smoke path are implemented. TLS 1.3 and production certificate/time integration are not complete.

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

The pinned OpenSSL 3.5.10 static-library build completed successfully in GitHub Actions. The expanded freestanding link probe now includes:
- TLS 1.3 client and custom BIO entry points;
- explicit certificate verification time and X.509 APIs;
- the ASTEROID kernel-backed RAND adapter;
- ML-KEM-768 and ML-DSA-65 symbols;
- the Roughtime v1 verifier and monotonic trusted-time snapshot helper.

The selected link probe has **zero unresolved external symbols**. The complete static archives still expose **53 external symbols** in broader or unused code paths. These include libc allocation/string helpers, ctype/errno/conversion functions, clock and UTC conversion calls, process/environment lookups, and directory/stat/logging operations. The full-archive inventory is not the same as the dependency set pulled into the selected Ring 3 executable. The CI artifact 'asteroid-openssl-3.5.10-port-probe' contains 'archive-external-symbols.txt', 'link-probe-unresolved-symbols.txt', the runtime and adapter objects, and the pinned archives.

A separate Ring 3 static ELF now links the selected OpenSSL objects with the ASTEROID runtime and kernel random adapter. The QEMU Boot Pipeline passed the initial 'OPENSSL_RING3_RUNTIME_OK' smoke marker on checkpoint 'e4b386014a'; the test exercises OpenSSL initialization, capability-gated kernel entropy, X.509 chain/SAN/expiry/revocation policy checks, and an ML-KEM-768 keygen/encapsulation/decapsulation round trip. The original 4 KiB user stack caused a QEMU page fault; the ELF loader now maps a bounded 64 KiB RW/NX stack with an unmapped guard page, and that Boot Pipeline passed.

The OpenSSL RAND integration currently uses the deprecated 'RAND_METHOD' compatibility interface ('RAND_set_rand_method') to route RAND requests directly to the kernel CSPRNG. This is an initial runtime bridge, not the final provider architecture. Before production adoption, the RAND bridge must be reviewed and migrated to a supported OpenSSL 3 provider/EVP_RAND integration if the library's provider-based operations do not consistently honor the compatibility method. No host entropy source is enabled and no external seed bytes are credited as entropy.

The Roughtime v1 verifier, in-memory monotonic snapshot helper, same-subnet TCP query client, and three-server/two-pass measurement sequence are compiled and linked in the expanded port probe. The TCP client is limited to directly connected IPv4 peers and has not yet been tested against a live server in QEMU. The full positive/negative QEMU fixture suite and six-response measurement sequence are still being validated. Image-pinned server-list provisioning, protected persistent anti-rollback, TLS 1.3 client integration, and authenticated-time-to-X.509 production path are not claimed.

**Interpretation:** the selected OpenSSL/TLS/PQC/RAND/Roughtime/time-snapshot code paths can be linked into the freestanding Ring 3 runtime, and the initial crypto smoke tests execute in QEMU. This is not yet a complete native OpenSSL port, general-purpose POSIX runtime, TLS implementation, or production trusted-time service.

## ASTEROID-specific porting constraints

The current user-space layer is a freestanding syscall wrapper environment, not a POSIX system. It does not yet provide a complete C runtime, allocator, standard file descriptors, POSIX sockets, an OS entropy syscall, or authenticated UTC.

The OpenSSL static-library build still uses the linux-x86_64 Configure target as a source/build feasibility target; it is not a native ASTEROID Configure target. The selected code is separately compiled/linked into the freestanding Ring 3 ELF. The OpenSSL build probe disables facilities that must not be silently mapped to Linux host services:

- static libraries only; no shared objects or dynamically loaded providers;
- no threads, async engine, DSO, socket BIO, stdio BIO, or POSIX file I/O;
- no filename-based certificate loading; certificate material must be supplied from ASTEROID VFS memory buffers;
- no automatic host entropy source (`--with-rand-seed=none`); runtime integration must fail closed until an explicit ASTEROID random source is installed and verified;
- custom BIO over the ASTEROID stream ABI;
- explicit authenticated UTC passed to certificate verification; RTC, PIT ticks, unauthenticated NTP/DNS/DHCP and host wall-clock time are not trust anchors.

The probe compiles static libcrypto and libssl for the x86-64 build environment, inventories full-archive external symbols, and separately relocatably links the selected freestanding adapter/code paths. The successful selected-path link and QEMU smoke test do not prove every OpenSSL feature is portable or that all 53 full-archive external symbols are safely implemented.

## Entropy and time policy

The kernel currently has a fail-closed RDSEED-seeded ChaCha generator. It is not independently reviewed or FIPS validated. A capability-gated Ring 3 random-byte syscall is implemented and QEMU-tested, including denial and no-RDSEED failure. The initial OpenSSL RAND bridge routes requests to that syscall and the Ring 3 smoke passes; its deprecated compatibility API must be reviewed/migrated before production. Do not claim FIPS validation or independent cryptographic review.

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

1. Complete QEMU validation of the Roughtime v1 positive/negative response fixture and monotonic snapshot tests.
2. Validate the Roughtime verifier, same-subnet TCP transport, and three-server/two-pass measurement sequence against QEMU fixtures/live test servers; provision the pinned server list and operator identities in the OS image.
3. Define protected or reboot-fresh anti-rollback policy; do not claim persistence until storage integrity is established.
4. Connect authenticated time and uncertainty bounds to X.509 chain/hostname/validity/revocation verification.
5. Replace or formally approve the deprecated RAND_METHOD bridge with a supported OpenSSL 3 provider/EVP_RAND design.
6. Integrate TLS 1.3 over the ASTEROID Ring 3 TCP custom BIO and verify a real handshake in QEMU.
7. Treat ML-KEM as an initial smoke-tested primitive only; complete wire interoperability and TLS hybrid group validation. Keep ML-DSA certificate authentication as a separate later gate.

No cryptographic primitive, TLS protocol, KEM, signature scheme, KDF, or AEAD is to be implemented from scratch in the kernel.
