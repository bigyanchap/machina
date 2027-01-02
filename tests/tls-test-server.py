#!/usr/bin/env python3
"""Local TLS test server for examples/tls.machina.

Run with: make tls-test-server

On Windows that needs Python and OpenSSL on PATH; without
make, run: python tests\\tls-test-server.py

It makes a fresh self-signed test certificate for localhost,
with the CA marks macOS requires before it will accept the
certificate as a --tls-ca anchor, then listens on localhost
port 18443 and answers every connection on its own. No human
typing at the server: a Machina TLS read waits at most
5 seconds, so a person typing a reply is too slow and the
read times out with a blank line. This server replies at once.

The certificate and key are throwaway test files. Delete
tls-test-cert.pem and tls-test-key.pem after the test.
Never commit them; .gitignore covers *.pem.
"""

import select
import socket
import ssl
import subprocess
import sys

CERT = "tls-test-cert.pem"
KEY = "tls-test-key.pem"
PORT = 18443


def make_certificate():
    print("Making a test certificate for localhost...")
    made = subprocess.run(
        ["openssl", "req", "-x509", "-newkey", "rsa:2048",
         "-keyout", KEY, "-out", CERT, "-days", "2", "-nodes",
         "-subj", "/CN=localhost",
         "-addext", "subjectAltName=IP:127.0.0.1,DNS:localhost",
         "-addext", "basicConstraints=critical,CA:TRUE",
         "-addext",
         "keyUsage=critical,keyCertSign,digitalSignature,keyEncipherment",
         "-addext", "extendedKeyUsage=serverAuth"],
        capture_output=True, text=True)
    if made.returncode != 0:
        print("Could not make the test certificate.")
        print(made.stderr.strip())
        return False
    print(f"Certificate ready: {CERT}")
    return True


def listeners():
    socks = []
    for family, address in ((socket.AF_INET, "127.0.0.1"),
                            (socket.AF_INET6, "::1")):
        try:
            sock = socket.socket(family, socket.SOCK_STREAM)
            sock.setsockopt(socket.SOL_SOCKET,
                            socket.SO_REUSEADDR, 1)
            sock.bind((address, PORT))
            sock.listen(5)
            socks.append(sock)
        except OSError:
            continue
    return socks


def main():
    if not make_certificate():
        return 1
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    context.load_cert_chain(CERT, KEY)
    context.minimum_version = ssl.TLSVersion.TLSv1_2
    context.set_alpn_protocols(["http/1.1"])
    socks = listeners()
    if not socks:
        print(f"Could not listen on localhost port {PORT}.")
        print("Is another server already using that port?")
        return 1
    print()
    print(f"TLS test server listening on localhost port {PORT}.")
    print("In another terminal, in this same folder, run:")
    print()
    if sys.platform.startswith("win"):
        print("  .\\machina.exe run --allow-effects 65 "
              "--allow-net tls:localhost:18443 "
              f"--tls-ca {CERT} examples\\tls.machina")
    else:
        print("  ./machina run --allow-effects 65 "
              "--allow-net tls:localhost:18443 "
              f"--tls-ca {CERT} examples/tls.machina")
    print()
    print("Expect: pong from Machina")
    print("Without --tls-ca, Machina must reject the "
          "certificate and print a blank line.")
    print("Press Ctrl+C to stop this server.")
    print(f"After the test, delete {CERT} and {KEY}. "
          "Do not commit them.")
    print()
    try:
        while True:
            print("Waiting for a connection...")
            ready, _, _ = select.select(socks, [], [])
            conn, _ = ready[0].accept()
            conn.settimeout(10)
            try:
                tls = context.wrap_socket(conn, server_side=True)
            except (ssl.SSLError, OSError):
                print("Connection closed before data. "
                      "That is expected when Machina rejects "
                      "the certificate.")
                conn.close()
                continue
            try:
                data = tls.recv(4096)
                if data:
                    text = data.decode("utf-8", "replace").strip()
                    print(f"Received: {text}")
                    tls.sendall(b"pong from Machina\n")
                    print("Sent: pong from Machina")
                else:
                    print("Connection closed with no data.")
            except (ssl.SSLError, OSError):
                print("Connection closed before data.")
            finally:
                try:
                    tls.close()
                except OSError:
                    pass
    except KeyboardInterrupt:
        print()
        print("Server stopped.")
        print(f"Delete {CERT} and {KEY} now. "
              "Do not commit them.")
        return 0


if __name__ == "__main__":
    sys.exit(main())
