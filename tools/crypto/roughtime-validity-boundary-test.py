#!/usr/bin/env python3
"""Exercise the production Roughtime verifier with genuinely signed boundary packets."""
import ctypes
import importlib.util
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PEER_PATH = ROOT / "tools/crypto/roughtime-test-peer.py"
SPEC = importlib.util.spec_from_file_location("roughtime_peer", PEER_PATH)
PEER_MODULE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(PEER_MODULE)

class Sample(ctypes.Structure):
    _fields_ = [
        ("midpoint_utc_seconds", ctypes.c_uint64),
        ("radius_seconds", ctypes.c_uint32),
        ("server_count", ctypes.c_uint32),
        ("server_key_id", ctypes.c_uint8 * 32),
    ]

def main():
    with tempfile.TemporaryDirectory(prefix="orbitron-roughtime-boundary-") as temp:
        temp_path = Path(temp)
        library = temp_path / "libroughtime_test.so"
        subprocess.run([
            "cc", "-shared", "-fPIC", "-std=c11", "-Wall", "-Wextra", "-Werror",
            "-I", str(ROOT / "user/include"),
            str(ROOT / "user/lib/roughtime.c"), "-lcrypto", "-o", str(library)
        ], check=True)
        verifier = ctypes.CDLL(str(library))
        byte_pointer = ctypes.POINTER(ctypes.c_uint8)
        verifier.asteroid_roughtime_build_request.argtypes = [
            byte_pointer, byte_pointer, byte_pointer, ctypes.c_size_t,
            ctypes.POINTER(ctypes.c_size_t)
        ]
        verifier.asteroid_roughtime_build_request.restype = ctypes.c_int32
        verifier.asteroid_roughtime_verify_response.argtypes = [
            byte_pointer, ctypes.c_size_t, byte_pointer, ctypes.c_size_t,
            byte_pointer, byte_pointer, ctypes.c_uint32, ctypes.POINTER(Sample)
        ]
        verifier.asteroid_roughtime_verify_response.restype = ctypes.c_int32

        peer = PEER_MODULE.Peer(0, 18101, temp_path)
        nonce = (ctypes.c_uint8 * 32)(*range(32))
        pinned = (ctypes.c_uint8 * 32)(*peer.root_public)
        request = (ctypes.c_uint8 * 1036)()
        request_length = ctypes.c_size_t()
        assert verifier.asteroid_roughtime_build_request(
            nonce, pinned, request, len(request), ctypes.byref(request_length)
        ) == 0
        request_bytes = bytes(request[:request_length.value])

        cases = [
            ("inside-validity", 9990, 10010, True),
            ("earliest-before-mint", 10000, 10010, False),
            ("latest-after-maxt", 9990, 10000, False),
            ("midpoint-inside-earliest-crosses-mint", 9996, 10010, False),
            ("midpoint-inside-latest-crosses-maxt", 9990, 10004, False),
        ]
        for name, mint, maxt, accepted in cases:
            midpoint, radius = 10000, 5
            response_bytes = peer.response(
                request_bytes, midpoint=midpoint, radius=radius,
                mint=mint, maxt=maxt
            )
            response = (ctypes.c_uint8 * len(response_bytes)).from_buffer_copy(response_bytes)
            sample = Sample()
            result = verifier.asteroid_roughtime_verify_response(
                request, request_length.value, response, len(response_bytes),
                nonce, pinned, 30, ctypes.byref(sample)
            )
            if (result == 0) != accepted:
                raise SystemExit(f"{name}: expected accepted={accepted}, verifier returned {result}")
            print(f"ROUGHTIME_SIGNED_BOUNDARY_{name.upper().replace('-', '_')}_OK")
        print("ROUGHTIME_SIGNED_DELEGATED_VALIDITY_BOUNDARIES_OK")

        # Deterministic mutation campaign against the production parser/verifier.
        # The goal is crash-safety and bounded-input handling, not acceptance.
        import random
        rng = random.Random(0x0B17_2027)
        mutations = 512
        for iteration in range(mutations):
            mutated = bytearray(peer.response(request_bytes, midpoint=10000, radius=5,
                                              mint=9990, maxt=10010))
            edits = 1 + (iteration % 4)
            for _ in range(edits):
                position = rng.randrange(len(mutated))
                mutated[position] ^= 1 << rng.randrange(8)
            if iteration % 8 == 0:
                mutated = mutated[:rng.randrange(0, len(mutated) + 1)]
            elif iteration % 8 == 1:
                mutated.extend(rng.randbytes(rng.randrange(1, 17)))
            packet = (ctypes.c_uint8 * max(1, len(mutated)))()
            if mutated:
                ctypes.memmove(packet, bytes(mutated), len(mutated))
            sample = Sample()
            verifier.asteroid_roughtime_verify_response(
                request, request_length.value, packet, len(mutated),
                nonce, pinned, 30, ctypes.byref(sample)
            )
        print(f"ROUGHTIME_MUTATION_CRASH_SAFETY_{mutations}_CASES_OK")

if __name__ == "__main__":
    main()
