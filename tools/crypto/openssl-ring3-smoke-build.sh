#!/usr/bin/env bash
set -euo pipefail

WORKSPACE="${GITHUB_WORKSPACE:-$(pwd)}"
RUNNER_TMP="${RUNNER_TEMP:-/tmp}"
OPENSSL_SOURCE="${RUNNER_TMP}/asteroid-openssl-port-probe/openssl-3.5.10"
OUTPUT_DIR="${WORKSPACE}/build/openssl-port-probe"
CERT_DIR="${WORKSPACE}/build/openssl-smoke-certs"
HEADER_DIR="${WORKSPACE}/build/openssl-smoke"
ROOTFS_BIN="${WORKSPACE}/rootfs/bin"

mkdir -p "${ROOTFS_BIN}" "${CERT_DIR}" "${HEADER_DIR}"

# Rebuild the pinned, hash-verified OpenSSL archives and the ASTEROID runtime.
bash "${WORKSPACE}/tools/crypto/openssl-3.5.10-port-probe.sh"
test -s "${OUTPUT_DIR}/libcrypto.a"
test -s "${OUTPUT_DIR}/libssl.a"
test -s "${OUTPUT_DIR}/asteroid-runtime.o"

# Generate short-lived test-only CA/leaf certificates. The leaf has a SAN
# for asteroid.test and a deliberately mismatched CN to test SAN-only policy.
openssl req -x509 -newkey rsa:2048 -nodes \
  -keyout "${CERT_DIR}/root.key" -out "${CERT_DIR}/root.pem" \
  -days 3650 -subj "/CN=ASTEROID Test Root" \
  -addext "basicConstraints=critical,CA:TRUE,pathlen:1" \
  -addext "keyUsage=critical,keyCertSign,cRLSign" \
  -addext "subjectKeyIdentifier=hash" \
  -addext "authorityKeyIdentifier=keyid:always" >/dev/null 2>&1

openssl req -newkey rsa:2048 -nodes \
  -keyout "${CERT_DIR}/leaf.key" -out "${CERT_DIR}/leaf.csr" \
  -subj "/CN=wrong.example" >/dev/null 2>&1

cat > "${CERT_DIR}/leaf.ext" <<'EOF'
basicConstraints=critical,CA:FALSE
keyUsage=critical,digitalSignature,keyEncipherment
extendedKeyUsage=serverAuth
subjectAltName=DNS:asteroid.test
subjectKeyIdentifier=hash
authorityKeyIdentifier=keyid,issuer
EOF

openssl x509 -req -in "${CERT_DIR}/leaf.csr" \
  -CA "${CERT_DIR}/root.pem" -CAkey "${CERT_DIR}/root.key" \
  -CAcreateserial -out "${CERT_DIR}/leaf.pem" -days 3650 \
  -extfile "${CERT_DIR}/leaf.ext" >/dev/null 2>&1
openssl x509 -in "${CERT_DIR}/root.pem" -outform DER -out "${CERT_DIR}/root.der"
openssl x509 -in "${CERT_DIR}/leaf.pem" -outform DER -out "${CERT_DIR}/leaf.der"

# Generate an empty root-signed CRL; the verifier requires revocation checks.
: > "${CERT_DIR}/index.txt"
printf '1000\\n' > "${CERT_DIR}/serial"
printf '1000\\n' > "${CERT_DIR}/crlnumber"
cat > "${CERT_DIR}/ca.cnf" <<EOF
[ ca ]
default_ca = CA_default
[ CA_default ]
database = ${CERT_DIR}/index.txt
serial = ${CERT_DIR}/serial
crlnumber = ${CERT_DIR}/crlnumber
private_key = ${CERT_DIR}/root.key
certificate = ${CERT_DIR}/root.pem
default_md = sha256
default_crl_days = 30
policy = policy_anything
[ policy_anything ]
commonName = supplied
EOF
openssl ca -gencrl -config "${CERT_DIR}/ca.cnf" \
  -out "${CERT_DIR}/root.crl.pem" >/dev/null 2>&1
openssl crl -in "${CERT_DIR}/root.crl.pem" -outform DER \
  -out "${CERT_DIR}/root.crl.der"
rm -f "${CERT_DIR}/root.key" "${CERT_DIR}/leaf.key" \
      "${CERT_DIR}/leaf.csr" "${CERT_DIR}/root.srl"

VALID_TIME="$(($(date -u +%s) + 60))"
EXPIRED_TIME="$((VALID_TIME + 4000 * 86400))"
python3 - "${CERT_DIR}/root.der" "${CERT_DIR}/leaf.der" \
  "${HEADER_DIR}/openssl_test_certs.h" "${VALID_TIME}" "${EXPIRED_TIME}" \
  "${CERT_DIR}/root.crl.der" <<'PY'
import pathlib
import sys

root = pathlib.Path(sys.argv[1]).read_bytes()
leaf = pathlib.Path(sys.argv[2]).read_bytes()
crl = pathlib.Path(sys.argv[6]).read_bytes()
valid_time = int(sys.argv[4])
expired_time = int(sys.argv[5])

def emit_array(name, data):
    rows = []
    for offset in range(0, len(data), 12):
        rows.append("    " + ", ".join(f"0x{b:02X}" for b in data[offset:offset + 12]))
    return (
        f"static const unsigned char {name}[] = {{\n" +
        ",\n".join(rows) +
        "\n};\n"
    )

header = """#ifndef ASTEROID_OPENSSL_TEST_CERTS_H
#define ASTEROID_OPENSSL_TEST_CERTS_H
"""
header += emit_array("ASTEROID_TEST_ROOT_DER", root)
header += emit_array("ASTEROID_TEST_LEAF_DER", leaf)
header += emit_array("ASTEROID_TEST_ROOT_CRL_DER", crl)
header += f"#define ASTEROID_TEST_ROOT_DER_LEN {len(root)}U\n"
header += f"#define ASTEROID_TEST_LEAF_DER_LEN {len(leaf)}U\n"
header += f"#define ASTEROID_TEST_ROOT_CRL_DER_LEN {len(crl)}U\n"
header += f"#define ASTEROID_TEST_VALID_TIME {valid_time}LL\n"
header += f"#define ASTEROID_TEST_EXPIRED_TIME {expired_time}LL\n"
header += "#endif\n"
pathlib.Path(sys.argv[3]).write_text(header)
PY

x86_64-linux-gnu-gcc -c -Os -std=gnu11 -Wall -Wextra -Werror \
  -ffreestanding -fno-stack-protector -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 -fno-pic -fno-pie -fno-builtin \
  -m64 -march=x86-64 -mno-red-zone -mno-mmx -mno-sse -mno-sse2 \
  -mcmodel=small -I"${WORKSPACE}/user/include" \
  "${WORKSPACE}/user/lib/random.c" -o "${WORKSPACE}/build/openssl-user-random.o"

x86_64-linux-gnu-gcc -c -m64 -march=x86-64 \
  "${WORKSPACE}/tests/user/openssl-start.S" \
  -o "${WORKSPACE}/build/openssl-start.o"

x86_64-linux-gnu-gcc -c -Os -std=gnu11 -Wall -Wextra -Werror \
  -Wno-deprecated-declarations -ffreestanding -fno-stack-protector -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 \
  -fno-pic -fno-pie -fno-builtin -fno-tree-vectorize \
  -m64 -march=x86-64 -mno-red-zone -mno-mmx -mno-avx -mno-avx2 \
  -mno-avx512f -mcmodel=small \
  -I"${WORKSPACE}/user/include" -I"${OPENSSL_SOURCE}/include" \
  "${WORKSPACE}/user/lib/roughtime.c" \
  -o "${WORKSPACE}/build/roughtime.o"

x86_64-linux-gnu-gcc -c -Os -std=gnu11 -Wall -Wextra -Werror \
  -ffreestanding -fno-stack-protector -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 -fno-pic -fno-pie -fno-builtin \
  -fno-tree-vectorize -m64 -march=x86-64 -mno-red-zone -mno-mmx \
  -mno-avx -mno-avx2 -mno-avx512f -mcmodel=small \
  -I"${WORKSPACE}/user/include" \
  "${WORKSPACE}/user/lib/trusted_time.c" \
  -o "${WORKSPACE}/build/trusted-time.o"

x86_64-linux-gnu-gcc -c -Os -std=gnu11 -Wall -Wextra -Werror \
  -Wno-deprecated-declarations -ffreestanding -fno-stack-protector \
  -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 -fno-pic -fno-pie -fno-builtin \
  -fno-tree-vectorize -m64 -march=x86-64 -mno-red-zone -mno-mmx \
  -mno-avx -mno-avx2 -mno-avx512f -mcmodel=small \
  -I"${WORKSPACE}/user/include" -I"${OPENSSL_SOURCE}/include" \
  "${WORKSPACE}/user/lib/x509_verify.c" \
  -o "${WORKSPACE}/build/x509-verify.o"

x86_64-linux-gnu-gcc -c -Os -std=gnu11 -Wall -Wextra -Werror \
  -Wno-deprecated-declarations -ffreestanding -fno-stack-protector \
  -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 -fno-pic -fno-pie -fno-builtin \
  -fno-tree-vectorize -m64 -march=x86-64 -mno-red-zone -mno-mmx \
  -mno-avx -mno-avx2 -mno-avx512f -mcmodel=small \
  -I"${WORKSPACE}/user/include" -I"${OPENSSL_SOURCE}/include" \
  "${WORKSPACE}/user/lib/roughtime_tcp.c" \
  -o "${WORKSPACE}/build/roughtime-tcp.o"

x86_64-linux-gnu-gcc -c -Os -std=gnu11 -Wall -Wextra -Werror \
  -ffreestanding -fno-stack-protector -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 \
  -fno-pic -fno-pie -fno-builtin -fno-tree-vectorize \
  -m64 -march=x86-64 -mno-red-zone -mno-mmx -mno-avx -mno-avx2 \
  -mno-avx512f -mcmodel=small -I"${WORKSPACE}/user/include" \
  "${WORKSPACE}/user/lib/stream.c" -o "${WORKSPACE}/build/stream.o"

x86_64-linux-gnu-gcc -c -Os -std=gnu11 -Wall -Wextra -Werror \
  -Wno-deprecated-declarations -ffreestanding -fno-stack-protector -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 \
  -fno-pic -fno-pie -fno-builtin -fno-tree-vectorize \
  -m64 -march=x86-64 -mno-red-zone -mno-mmx -mno-avx -mno-avx2 \
  -mno-avx512f -mcmodel=small \
  -I"${WORKSPACE}/user/include" -I"${OPENSSL_SOURCE}/include" \
  "${WORKSPACE}/user/lib/openssl_rand.c" \
  -o "${WORKSPACE}/build/openssl-rand-adapter.o"

x86_64-linux-gnu-gcc -c -Os -std=gnu11 -Wall -Wextra -Werror \
  -Wno-deprecated-declarations -ffreestanding -fno-stack-protector \
  -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 -fno-pic -fno-pie -fno-builtin \
  -fno-tree-vectorize -m64 -march=x86-64 -mno-red-zone -mno-mmx \
  -mno-avx -mno-avx2 -mno-avx512f -mcmodel=small \
  -I"${WORKSPACE}/user/include" -I"${OPENSSL_SOURCE}/include" \
  "${WORKSPACE}/user/lib/tls_stream.c" \
  -o "${WORKSPACE}/build/tls-stream.o"

x86_64-linux-gnu-gcc -c -O1 -std=gnu11 -Wall -Wextra -Werror \
  -Wno-deprecated-declarations -ffreestanding -fno-stack-protector -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 \
  -fno-pic -fno-pie -fno-builtin -fno-tree-vectorize \
  -m64 -march=x86-64 -mno-red-zone -mno-mmx -mno-avx -mno-avx2 \
  -mno-avx512f -mcmodel=small \
  -I"${WORKSPACE}/user/include" \
  -I"${OPENSSL_SOURCE}/include" \
  -I"${HEADER_DIR}" \
  "${WORKSPACE}/tests/user/openssl_smoke.c" \
  -o "${WORKSPACE}/build/openssl-smoke.o"

x86_64-linux-gnu-ld -nostdlib -static -z max-page-size=0x1000 \
  -T "${WORKSPACE}/tests/user/openssl-smoke.ld" \
  -o "${ROOTFS_BIN}/openssl-smoke.elf" \
  "${WORKSPACE}/build/openssl-start.o" \
  "${WORKSPACE}/build/openssl-smoke.o" \
  "${WORKSPACE}/build/openssl-user-random.o" \
  "${WORKSPACE}/build/openssl-rand-adapter.o" \
  "${WORKSPACE}/build/roughtime.o" \
  "${WORKSPACE}/build/trusted-time.o" \
  "${WORKSPACE}/build/x509-verify.o" \
  "${WORKSPACE}/build/roughtime-tcp.o" \
  "${WORKSPACE}/build/stream.o" \
  "${WORKSPACE}/build/tls-stream.o" \
  "${OUTPUT_DIR}/asteroid-runtime.o" \
  --start-group "${OUTPUT_DIR}/libssl.a" "${OUTPUT_DIR}/libcrypto.a" --end-group

nm -u "${ROOTFS_BIN}/openssl-smoke.elf" \
  > "${WORKSPACE}/build/openssl-smoke-unresolved-symbols.txt"
if [[ -s "${WORKSPACE}/build/openssl-smoke-unresolved-symbols.txt" ]]; then
  cat "${WORKSPACE}/build/openssl-smoke-unresolved-symbols.txt"
  echo "Ring 3 OpenSSL executable has unresolved external symbols." >&2
  exit 1
fi

if readelf -l "${ROOTFS_BIN}/openssl-smoke.elf" | grep -E 'LOAD.*RWE'; then
  echo "OpenSSL Ring 3 ELF contains a writable-executable load segment." >&2
  exit 1
fi
if objdump -d "${ROOTFS_BIN}/openssl-smoke.elf" \
  | grep -Eiq ':[[:space:]]+v[a-z0-9]+[[:space:]]|%(ymm|zmm)[0-9]'; then
  echo "OpenSSL Ring 3 ELF contains AVX instructions unsupported by ASTEROID." >&2
  exit 1
fi

ELF_SIZE="$(stat -c '%s' "${ROOTFS_BIN}/openssl-smoke.elf")"
if (( ELF_SIZE > 32 * 1024 * 1024 )); then
  echo "OpenSSL Ring 3 ELF exceeds the VFS direct-mapping limit." >&2
  exit 1
fi

echo "ASTEROID OpenSSL Ring 3 smoke ELF built: ${ELF_SIZE} bytes"
