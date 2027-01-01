#!/usr/bin/env python3
"""Deterministic RFC 10049 Roughtime TCP peers for ASTEROID QEMU tests only."""
import hashlib
import socketserver
import struct
import subprocess
import tempfile
import threading
import time
from pathlib import Path

MAGIC = b"ROUGHTIM"
PKCS8_PREFIX = bytes.fromhex("302e020100300506032b657004220420")
RESPONSE_CONTEXT = b"Roughtime v1 response signature\0"
DELEGATION_CONTEXT = b"Roughtime v1 delegation signature\0"

def u32(value):
    return struct.pack("<I", value)

def u64(value):
    return struct.pack("<Q", value)

def map_message(items):
    count = len(items)
    header = bytearray(count * 8)
    struct.pack_into("<I", header, 0, count)
    values = bytearray()
    for index, (tag, value) in enumerate(items):
        if index:
            struct.pack_into("<I", header, 4 + (index - 1) * 4, len(values))
        struct.pack_into("<I", header, 4 + (count - 1) * 4 + index * 4, tag)
        values.extend(value)
    return bytes(header + values)

def read_exact(sock, length):
    data = bytearray()
    while len(data) < length:
        chunk = sock.recv(length - len(data))
        if not chunk:
            raise ConnectionError("short Roughtime request")
        data.extend(chunk)
    return bytes(data)

class Peer:
    def __init__(self, index, port, directory):
        self.port = port
        self.count = 0
        self.root_pem = self._make_key(directory, f"root-{index}", bytes([0x31 + index]) * 32)
        self.delegated_pem = self._make_key(directory, f"delegated-{index}", bytes([0x61 + index]) * 32)
        public_der = subprocess.check_output([
            "openssl", "pkey", "-in", str(self.root_pem),
            "-pubout", "-outform", "DER"
        ])
        self.root_public = public_der[-32:]

    @staticmethod
    def _make_key(directory, name, seed):
        der = directory / f"{name}.der"
        pem = directory / f"{name}.pem"
        der.write_bytes(PKCS8_PREFIX + seed)
        subprocess.run(["openssl", "pkey", "-inform", "DER", "-in", str(der),
                        "-out", str(pem)], check=True, stdout=subprocess.DEVNULL,
                       stderr=subprocess.PIPE)
        der.unlink()
        return pem

    @staticmethod
    def _sign(key, context, value):
        with tempfile.NamedTemporaryFile() as message_file:
            message_file.write(context + value)
            message_file.flush()
            result = subprocess.run([
                "openssl", "pkeyutl", "-sign", "-rawin", "-inkey", str(key),
                "-in", message_file.name
            ], stdout=subprocess.PIPE, stderr=subprocess.PIPE, check=True)
        if len(result.stdout) != 64:
            raise ValueError("unexpected Ed25519 signature length")
        return result.stdout

    def response(self, request, midpoint=None, radius=3, mint=None, maxt=None):
        if len(request) != 1036 or request[:8] != MAGIC:
            raise ValueError("invalid request frame")
        if request[56:88] != hashlib.sha512(b"\xff" + self.root_public).digest()[:32]:
            raise ValueError("request selected a different pinned server")
        nonce = request[88:120]
        midpoint = int(time.time()) if midpoint is None else midpoint
        mint = max(1, midpoint - 3600) if mint is None else mint
        maxt = midpoint + 3600 if maxt is None else maxt
        root_hash = hashlib.sha512(b"\x00" + request).digest()[:32]
        srep = map_message([
            (0x00524556, u32(1)),
            (0x49444152, u32(radius)),
            (0x5044494D, u64(midpoint)),
            (0x53524556, u32(1)),
            (0x544F4F52, root_hash),
        ])
        response_signature = self._sign(self.delegated_pem, RESPONSE_CONTEXT, srep)
        delegated_der = subprocess.check_output([
            "openssl", "pkey", "-in", str(self.delegated_pem),
            "-pubout", "-outform", "DER"
        ])
        delegated_public = delegated_der[-32:]
        dele = map_message([
            (0x4B425550, delegated_public),
            (0x544E494D, u64(mint)),
            (0x5458414D, u64(maxt)),
        ])
        delegation_signature = self._sign(self.root_pem, DELEGATION_CONTEXT, dele)
        cert = map_message([
            (0x00474953, delegation_signature),
            (0x454C4544, dele),
        ])
        top = map_message([
            (0x00474953, response_signature),
            (0x434E4F4E, nonce),
            (0x45505954, u32(1)),
            (0x48544150, b""),
            (0x50455253, srep),
            (0x54524543, cert),
            (0x58444E49, u32(0)),
        ])
        if len(top) + 12 > 512:
            raise ValueError("Roughtime response exceeds request size")
        return MAGIC + u32(len(top)) + top

    def handle_connection(self, request, client_address):
        print(f"RT_PEER_ACCEPT {self.port} {client_address[0]}", flush=True)
        with request:
            try:
                header = read_exact(request, 12)
                if header[:8] != MAGIC:
                    return
                body_length = struct.unpack("<I", header[8:12])[0]
                if body_length > 1024:
                    return
                packet = header + read_exact(request, body_length)
                reply = self.response(packet)
                request.sendall(reply)
                request.shutdown(1)
                self.count += 1
                print(f"RT_PEER_COUNT {self.port} {self.count}", flush=True)
            except (ConnectionError, OSError, ValueError, subprocess.CalledProcessError) as error:
                print(f"RT_PEER_REJECT {self.port} {error}", flush=True)

class PeerHandler(socketserver.BaseRequestHandler):
    def handle(self):
        self.server.peer.handle_connection(self.request, self.client_address)

class ThreadedServer(socketserver.ThreadingTCPServer):
    allow_reuse_address = True
    daemon_threads = True

def main():
    with tempfile.TemporaryDirectory(prefix="asteroid-roughtime-peer-") as temp:
        directory = Path(temp)
        peers = [Peer(i, 18101 + i, directory) for i in range(3)]
        servers = []
        threads = []
        for peer in peers:
            server = ThreadedServer(("0.0.0.0", peer.port), PeerHandler)
            server.peer = peer
            servers.append(server)
            thread = threading.Thread(target=server.serve_forever, daemon=True)
            thread.start()
            threads.append(thread)
            print(f"RT_PEER_READY {peer.port}", flush=True)
        try:
            for thread in threads:
                thread.join()
        finally:
            for server in servers:
                server.shutdown()
                server.server_close()

if __name__ == "__main__":
    main()
