#!/usr/bin/env python3
import socket
import ssl
import sys

CERT = "build/openssl-smoke-certs/leaf.pem"
KEY = "build/openssl-smoke-certs/leaf.key"
HOST = "0.0.0.0"
PORT = 18443
EXPECTED = b"ASTEROID TLS13 Ring3 BIO"

context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
context.minimum_version = ssl.TLSVersion.TLSv1_3
context.maximum_version = ssl.TLSVersion.TLSv1_3
context.load_cert_chain(CERT, KEY)

with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as listener:
    listener.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    listener.bind((HOST, PORT))
    listener.listen(8)
    print("TLS_PEER_LISTENING", PORT, flush=True)
    successful_sessions = 0
    while successful_sessions < 3:
        connection, address = listener.accept()
        try:
            with context.wrap_socket(connection, server_side=True) as tls:
                print("TLS_PEER_VERSION", tls.version(), flush=True)
                received = bytearray()
                while len(received) < len(EXPECTED):
                    chunk = tls.recv(512)
                    if not chunk:
                        break
                    received.extend(chunk)
                if bytes(received) != EXPECTED:
                    raise RuntimeError("unexpected TLS application payload")
                tls.sendall(received)
                successful_sessions += 1
                print("TLS_PEER_ECHO_OK", received.decode("ascii"),
                      successful_sessions, flush=True)
        except (ssl.SSLError, ConnectionError, OSError) as error:
            print("TLS_PEER_REJECTED_PROBE", type(error).__name__, flush=True)
            continue
print("TLS_PEER_E2E_COMPLETE", successful_sessions, flush=True)
