#!/usr/bin/env python3
"""Prove the Machina TLS server example on this machine.

Run with: make tls-server-test

It makes a fresh self-signed test certificate for localhost,
starts examples/tls-server.machina under an exact tls listen
grant with runner --tls-cert and --tls-key, and fetches it
with curl trusting that certificate. Then it starts the
server again and sends plain TCP: the handshake must fail
and no plaintext reply may come back. Last, it runs the
example with no grant: blank output, nothing listening.

The certificate and key are throwaway test files. Delete
tls-test-cert.pem and tls-test-key.pem after the test.
Never commit them; .gitignore covers *.pem.
"""

import os
import socket
import subprocess
import sys
import time

CERT = "tls-test-cert.pem"
KEY = "tls-test-key.pem"
PORT = 18444


def make_certificate():
    print("Making a test certificate for localhost...")
    made = subprocess.run(
        ["openssl", "req", "-x509", "-newkey", "rsa:2048",
         "-keyout", KEY, "-out", CERT, "-days", "2", "-nodes",
         "-subj", "/CN=localhost",
         "-addext", "subjectAltName=DNS:localhost",
         "-addext", "basicConstraints=critical,CA:TRUE",
         "-addext",
         "keyUsage=critical,keyCertSign,digitalSignature",
         "-addext", "extendedKeyUsage=serverAuth"],
        capture_output=True, text=True)
    if made.returncode != 0:
        print("Could not make the test certificate.")
        print(made.stderr.strip())
        return False
    os.chmod(KEY, 0o600)
    print(f"Certificate ready: {CERT}, key mode 600.")
    return True


def start_server():
    return subprocess.Popen(
        ["./machina", "run", "--allow-effects", "65",
         "--allow-listen", f"tls:localhost:{PORT}",
         "--tls-cert", CERT, "--tls-key", KEY,
         "examples/tls-server.machina"],
        stdout=subprocess.PIPE, stderr=subprocess.PIPE,
        text=True)


def main():
    if not make_certificate():
        return 1
    print()
    print("Starting Machina TLS server on localhost "
          f"port {PORT}...")
    print("Fetch command:")
    print(f"  curl --cacert {CERT} https://localhost:{PORT}/")
    server = start_server()
    # A probe connection would consume the one accept, so
    # give the server a moment and let curl connect first.
    time.sleep(0.5)
    if server.poll() is not None:
        out, err = server.communicate()
        print("Server stopped early.")
        print(out)
        print(err)
        return 1
    got = subprocess.run(
        ["curl", "-sS", "--max-time", "5",
         "--cacert", CERT, f"https://localhost:{PORT}/"],
        capture_output=True, text=True)
    out, err = server.communicate(timeout=10)
    print(f"curl said: {got.stdout.strip()}")
    print(f"Server saw: {out.strip().splitlines()[0] if out.strip() else '(nothing)'}")
    if err.strip():
        print("Server stderr:")
        print(err.strip())
    if got.returncode != 0 or "pong from Machina" not in got.stdout:
        print("FAIL: curl did not get the pong.")
        print(f"curl exit code: {got.returncode}")
        print("curl stderr:")
        print(got.stderr.strip() or "(empty)")
        print("Server stderr:")
        print(err.strip() or "(empty)")
        print("Server stdout:")
        print(out.strip() or "(empty)")
        return 1
    print("PASS: encrypted fetch got pong from Machina.")

    print()
    print("Starting again, sending plain TCP...")
    server = start_server()
    time.sleep(0.5)
    reply = b""
    try:
        with socket.create_connection(
                ("127.0.0.1", PORT), timeout=5) as plain:
            plain.sendall(b"GET / HTTP/1.0\r\n\r\n")
            plain.settimeout(5)
            try:
                reply = plain.recv(4096)
            except OSError:
                reply = b""
    except OSError:
        reply = b""
    out, err = server.communicate(timeout=10)
    if err.strip():
        print("Server stderr:")
        print(err.strip())
    if b"pong" in reply or b"HTTP" in reply:
        print("FAIL: plain TCP got a plaintext reply.")
        print("Server stderr:")
        print(err.strip() or "(empty)")
        return 1
    print("PASS: plain TCP refused, no plaintext reply.")

    print()
    print("Running with no grant...")
    got = subprocess.run(
        ["./machina", "run", "--allow-effects", "65",
         "examples/tls-server.machina"],
        capture_output=True, text=True, timeout=10)
    try:
        with socket.create_connection(
                ("127.0.0.1", PORT), timeout=0.5):
            print("FAIL: something is listening ungranted.")
            return 1
    except OSError:
        pass
    if got.stdout != "\n":
        print(f"FAIL: ungranted output was {got.stdout!r}.")
        return 1
    print("PASS: ungranted blank, nothing listening.")
    print()
    print(f"Delete {CERT} and {KEY} now. Do not commit them.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
