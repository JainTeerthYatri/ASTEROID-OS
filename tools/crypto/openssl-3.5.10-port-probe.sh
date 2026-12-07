#!/usr/bin/env bash
set -euo pipefail

VERSION="3.5.10"
SHA256="809c73022dfbda5dc7c6c6908cb838d59cbbace61c02f4e6b5cbf0b3c456ca03"
WORK_ROOT="${RUNNER_TEMP:-/tmp}/asteroid-openssl-port-probe"
SOURCE_DIR="${WORK_ROOT}/openssl-${VERSION}"
ARCHIVE="${WORK_ROOT}/openssl-${VERSION}.tar.gz"
OUTPUT_DIR="${GITHUB_WORKSPACE:-$(pwd)}/build/openssl-port-probe"

mkdir -p "${WORK_ROOT}" "${OUTPUT_DIR}"
curl --fail --location --retry 3 --output "${ARCHIVE}" \
  "https://github.com/openssl/openssl/releases/download/openssl-${VERSION}/openssl-${VERSION}.tar.gz"
echo "${SHA256}  ${ARCHIVE}" | sha256sum --check --status

tar -xzf "${ARCHIVE}" -C "${WORK_ROOT}"
cd "${SOURCE_DIR}"

./Configure linux-x86_64 \
  no-shared no-threads no-async no-dso no-module no-sock no-afalgeng no-ui-console no-autoload-config no-atexit no-secure-memory no-stdio no-asm \
  no-posix-io no-filenames no-apps no-tests no-legacy no-comp no-zlib \
  --with-rand-seed=none \
  --prefix="${OUTPUT_DIR}/install" \
  --openssldir="/asteroid/ssl" \
  -fno-stack-protector -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 \
  -fno-pic -fno-pie -fno-tree-vectorize -mno-red-zone -mno-mmx -mno-avx -mno-avx2 -mno-avx512f \
  > "${OUTPUT_DIR}/configure.log" 2>&1

make -j2 build_libs > "${OUTPUT_DIR}/build.log" 2>&1
test -s libcrypto.a
test -s libssl.a

nm -u libcrypto.a libssl.a > "${OUTPUT_DIR}/unresolved-symbols.raw.txt"
nm -g --defined-only libcrypto.a libssl.a \
  | awk 'NF >= 3 { print $3 }' | sort -u > "${OUTPUT_DIR}/defined-symbols.txt"
awk '$1 == "U" { print $2 }' "${OUTPUT_DIR}/unresolved-symbols.raw.txt" \
  | sort -u > "${OUTPUT_DIR}/undefined-symbols.txt"
comm -23 "${OUTPUT_DIR}/undefined-symbols.txt" "${OUTPUT_DIR}/defined-symbols.txt" \
  > "${OUTPUT_DIR}/archive-external-symbols.txt"

gcc -Iinclude -I. -I"${GITHUB_WORKSPACE:-$(pwd)}/user/include" \
  -O0 -ffreestanding -fno-builtin -fno-stack-protector -mno-red-zone -mno-mmx -mno-avx -mno-avx2 -mno-avx512f \
  -c "${GITHUB_WORKSPACE:-$(pwd)}/tools/crypto/openssl-link-probe.c" \
  -o "${OUTPUT_DIR}/openssl-link-probe.o"
gcc -std=gnu11 -Wall -Wextra -Werror -I"${GITHUB_WORKSPACE:-$(pwd)}/user/include" \
  -O0 -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -fno-tree-vectorize -mno-red-zone -mno-mmx -mno-avx -mno-avx2 -mno-avx512f \
  -c "${GITHUB_WORKSPACE:-$(pwd)}/user/lib/asteroid_runtime.c" \
  -o "${OUTPUT_DIR}/asteroid-runtime.o"

gcc -std=gnu11 -Wall -Wextra -Werror -Wno-deprecated-declarations \
  -I"${GITHUB_WORKSPACE:-$(pwd)}/user/include" -Iinclude -I. \
  -O0 -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -fno-tree-vectorize -mno-red-zone -mno-mmx -mno-avx -mno-avx2 -mno-avx512f \
  -c "${GITHUB_WORKSPACE:-$(pwd)}/user/lib/openssl_rand.c" \
  -o "${OUTPUT_DIR}/openssl-rand-adapter.o"
gcc -std=gnu11 -Wall -Wextra -Werror -ffreestanding -fno-builtin \
  -fno-stack-protector -fno-pic -fno-pie -fno-tree-vectorize -mno-red-zone -mno-mmx -mno-avx -mno-avx2 -mno-avx512f \
  -I"${GITHUB_WORKSPACE:-$(pwd)}/user/include" \
  -c "${GITHUB_WORKSPACE:-$(pwd)}/user/lib/random.c" \
  -o "${OUTPUT_DIR}/openssl-user-random.o"

gcc -std=gnu11 -Wall -Wextra -Werror -Wno-deprecated-declarations \
  -I"${GITHUB_WORKSPACE:-$(pwd)}/user/include" -Iinclude -I. \
  -O0 -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -fno-tree-vectorize -mno-red-zone -mno-mmx -mno-avx -mno-avx2 -mno-avx512f \
  -c "${GITHUB_WORKSPACE:-$(pwd)}/user/lib/roughtime.c" \
  -o "${OUTPUT_DIR}/roughtime.o"

gcc -std=gnu11 -Wall -Wextra -Werror \
  -I"${GITHUB_WORKSPACE:-$(pwd)}/user/include" \
  -O0 -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -fno-tree-vectorize -mno-red-zone -mno-mmx -mno-avx -mno-avx2 -mno-avx512f \
  -c "${GITHUB_WORKSPACE:-$(pwd)}/user/lib/trusted_time.c" \
  -o "${OUTPUT_DIR}/trusted-time.o"

gcc -std=gnu11 -Wall -Wextra -Werror -Wno-deprecated-declarations \
  -I"${GITHUB_WORKSPACE:-$(pwd)}/user/include" -Iinclude -I. \
  -O0 -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -fno-tree-vectorize -mno-red-zone -mno-mmx -mno-avx -mno-avx2 -mno-avx512f \
  -c "${GITHUB_WORKSPACE:-$(pwd)}/user/lib/roughtime_tcp.c" \
  -o "${OUTPUT_DIR}/roughtime-tcp.o"

# Compile-only CodeQL extraction uses a harmless stub; the QEMU smoke
# build generates real ephemeral CA/leaf DER fixtures at build time.
cat > "${OUTPUT_DIR}/openssl_test_certs.h" <<'EOF'
#ifndef ASTEROID_OPENSSL_TEST_CERTS_H
#define ASTEROID_OPENSSL_TEST_CERTS_H
static const unsigned char ASTEROID_TEST_ROOT_DER[] = {0U};
static const unsigned char ASTEROID_TEST_LEAF_DER[] = {0U};
static const unsigned char ASTEROID_TEST_ROOT_CRL_DER[] = {0U};
#define ASTEROID_TEST_ROOT_DER_LEN 1U
#define ASTEROID_TEST_LEAF_DER_LEN 1U
#define ASTEROID_TEST_ROOT_CRL_DER_LEN 1U
#define ASTEROID_TEST_VALID_TIME 1LL
#define ASTEROID_TEST_EXPIRED_TIME 2LL
#endif
EOF

gcc -std=gnu11 -Wall -Wextra -Werror -Wno-deprecated-declarations \
  -I"${GITHUB_WORKSPACE:-$(pwd)}/user/include" -I"${SOURCE_DIR}/include" -I"${SOURCE_DIR}" -I"${OUTPUT_DIR}" \
  -O0 -ffreestanding -fno-builtin -fno-stack-protector -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 -fno-pic -fno-pie -fno-tree-vectorize -mno-red-zone -mno-mmx -mno-avx -mno-avx2 -mno-avx512f \
  -c "${GITHUB_WORKSPACE:-$(pwd)}/tests/user/openssl_smoke.c" \
  -o "${OUTPUT_DIR}/openssl-smoke-test.o"

gcc -std=gnu11 -Wall -Wextra -Werror \
  -I"${GITHUB_WORKSPACE:-$(pwd)}/user/include" \
  -O0 -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -fno-tree-vectorize -mno-red-zone -mno-mmx -mno-avx -mno-avx2 -mno-avx512f \
  -c "${GITHUB_WORKSPACE:-$(pwd)}/user/lib/stream.c" \
  -o "${OUTPUT_DIR}/stream.o"

gcc -std=gnu11 -Wall -Wextra -Werror -Wno-deprecated-declarations \
  -I"${GITHUB_WORKSPACE:-$(pwd)}/user/include" -I"${SOURCE_DIR}/include" -I"${SOURCE_DIR}" \
  -O0 -ffreestanding -fno-builtin -fno-stack-protector -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 -fno-pic -fno-pie -fno-tree-vectorize -mno-red-zone -mno-mmx -mno-avx -mno-avx2 -mno-avx512f \
  -c "${GITHUB_WORKSPACE:-$(pwd)}/user/lib/x509_verify.c" \
  -o "${OUTPUT_DIR}/x509-verify.o"
gcc -std=gnu11 -Wall -Wextra -Werror -O0 -ffreestanding -fno-builtin \
  -fno-stack-protector -fno-pic -fno-pie -fno-tree-vectorize -mno-red-zone -mno-mmx -mno-avx -mno-avx2 -mno-avx512f \
  -c "${GITHUB_WORKSPACE:-$(pwd)}/tests/asteroid_runtime_test.c" \
  -o "${OUTPUT_DIR}/asteroid-runtime-test.o"
ld -static -nostdlib -e _start -o "${OUTPUT_DIR}/asteroid-runtime-test" \
  "${OUTPUT_DIR}/asteroid-runtime-test.o" "${OUTPUT_DIR}/asteroid-runtime.o"
"${OUTPUT_DIR}/asteroid-runtime-test"
ld -r -o "${OUTPUT_DIR}/openssl-link-probe-reloc.o" \
  "${OUTPUT_DIR}/openssl-link-probe.o" \
  "${OUTPUT_DIR}/openssl-rand-adapter.o" \
  "${OUTPUT_DIR}/openssl-user-random.o" \
  "${OUTPUT_DIR}/roughtime.o" \
  "${OUTPUT_DIR}/trusted-time.o" \
  "${OUTPUT_DIR}/roughtime-tcp.o" \
  "${OUTPUT_DIR}/stream.o" \
  "${OUTPUT_DIR}/x509-verify.o" \
  "${OUTPUT_DIR}/asteroid-runtime.o" \
  libssl.a libcrypto.a
nm -u "${OUTPUT_DIR}/openssl-link-probe-reloc.o" \
  | awk '$1 == "U" { print $2 }' | sort -u \
  > "${OUTPUT_DIR}/link-probe-unresolved-symbols.txt"
if [[ -s "${OUTPUT_DIR}/link-probe-unresolved-symbols.txt" ]]; then
  cat "${OUTPUT_DIR}/link-probe-unresolved-symbols.txt"
  echo "ASTEROID runtime does not yet satisfy the selected OpenSSL dependency set." >&2
  exit 1
fi
if objdump -d "${OUTPUT_DIR}/openssl-link-probe-reloc.o" | grep -Eiq ':[[:space:]]+v[a-z0-9]+[[:space:]]|%(ymm|zmm)[0-9]'; then
  echo "Selected OpenSSL runtime path contains AVX instructions; ASTEROID currently preserves x87/SSE with FXSAVE, not AVX state." >&2
  exit 1
fi

cp configdata.pm "${OUTPUT_DIR}/configdata.pm"
cp LICENSE.txt "${OUTPUT_DIR}/OPENSSL-LICENSE.txt"
cp libcrypto.a libssl.a "${OUTPUT_DIR}/"

{
  echo "OpenSSL version: ${VERSION}"
  echo "Pinned SHA-256: ${SHA256}"
  echo "Target: linux-x86_64 static archives"
  echo "Build options: no-shared no-threads no-async no-dso no-module no-sock no-afalgeng no-ui-console no-autoload-config no-atexit no-secure-memory no-stdio no-asm no-posix-io no-filenames no-apps no-tests no-legacy no-comp no-zlib --with-rand-seed=none -fno-stack-protector -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 -fno-pic -fno-pie -fno-tree-vectorize -mno-red-zone -mno-mmx -mno-avx -mno-avx2 -mno-avx512f"
  echo "This probe does not establish freestanding runtime compatibility, secure entropy, trusted time, TLS correctness, PQ interoperability, or FIPS validation."
} > "${OUTPUT_DIR}/RESULT.txt"

echo "OpenSSL ${VERSION} static build probe passed."
echo "Archive external symbol inventory: ${OUTPUT_DIR}/archive-external-symbols.txt"
echo "Selected TLS/PQC link-probe dependencies: ${OUTPUT_DIR}/link-probe-unresolved-symbols.txt"
