#!/usr/bin/env python3
"""Prove the Machina TLS server example on this machine.

Run with: make tls-server-test

It makes a fresh self-signed test certificate naming
127.0.0.1 and localhost, starts examples/tls-server.machina
under an exact tls listen grant on 127.0.0.1 with runner
--tls-cert and --tls-key, waits for the server listening
line on stderr, and fetches it with curl trusting that
certificate, retrying for up to 5 seconds. Then it starts
the server again and sends plain TCP: the handshake must
fail and no plaintext reply may come back. Last, it runs
the example with no grant: blank output, nothing listening.

127.0.0.1 is deliberate: localhost can resolve to IPv6
first on macOS while another tool tries IPv4, and that
ambiguity hid a real failure on 2027-01-01. The numeric
address makes bind and connect name the same family.

The certificate and key are throwaway test files. Delete
tls-test-cert.pem and tls-test-key.pem after the test.
Never commit them; .gitignore covers *.pem.
"""

import os
import select
import socket
import subprocess
import sys
import time

CERT = "tls-test-cert.pem"
KEY = "tls-test-key.pem"
HOST = "127.0.0.1"
PORT = 18444


def make_certificate():
    print("Making a test certificate for 127.0.0.1...")
    made = subprocess.run(
        ["openssl", "req", "-x509", "-newkey", "rsa:2048",
         "-keyout", KEY, "-out", CERT, "-days", "2", "-nodes",
         "-subj", "/CN=localhost",
         "-addext",
         "subjectAltName=IP:127.0.0.1,DNS:localhost",
         "-addext", "basicConstraints=critical,CA:TRUE",
         "-addext",
         "keyUsage=critical,keyCertSign,digitalSignature,keyEncipherment",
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
         "--allow-listen", f"tls:{HOST}:{PORT}",
         "--tls-cert", CERT, "--tls-key", KEY,
         "examples/tls-server.machina"],
        stdout=subprocess.PIPE, stderr=subprocess.PIPE)


def wait_listening(server, seconds=5):
    """Read server stderr until the listening line, the
    process exits, or the deadline passes. Returns
    (ready, stderr_lines_seen). A probe connection would
    consume the one accept, so readiness comes from the
    server own stage logging, never a probe. Raw os.read
    on the fd, so no buffered bytes are lost before
    communicate reads the rest."""
    lines = []
    pending = b""
    deadline = time.time() + seconds
    fd = server.stderr.fileno()
    while time.time() < deadline:
        if server.poll() is not None:
            rest = server.stderr.read() or b""
            pending += rest
            lines.extend(pending.decode(
                "utf-8", "replace").splitlines())
            return False, lines
        wait = max(0.0, min(0.2, deadline - time.time()))
        ready, _, _ = select.select([fd], [], [], wait)
        if not ready:
            continue
        chunk = os.read(fd, 4096)
        if not chunk:
            continue
        pending += chunk
        while b"\n" in pending:
            raw, pending = pending.split(b"\n", 1)
            line = raw.decode("utf-8", "replace")
            lines.append(line)
            if "listening on" in line:
                return True, lines
    if pending:
        lines.append(pending.decode("utf-8", "replace"))
    return False, lines


def finish(server, seen):
    try:
        out, err = server.communicate(timeout=10)
    except subprocess.TimeoutExpired:
        server.kill()
        out, err = server.communicate()
    return (out.decode("utf-8", "replace"),
            "\n".join(seen +
                      ([err.decode("utf-8", "replace")]
                       if err else [])))


def report_failure(server, seen, note):
    print(f"FAIL: {note}")
    print(f"server poll: {server.poll()}")
    out, err = finish(server, seen)
    print("Server stderr:")
    print(err.strip() or "(empty)")
    print("Server stdout:")
    print(out.strip() or "(empty)")


def main():
    if not make_certificate():
        return 1
    print()
    print(f"Starting Machina TLS server on {HOST} "
          f"port {PORT}...")
    print("Fetch command:")
    print(f"  curl --cacert {CERT} https://{HOST}:{PORT}/")
    server = start_server()
    ready, seen = wait_listening(server)
    for line in seen:
        print(f"server: {line}")
    print(f"server poll after wait: {server.poll()}")
    if not ready:
        report_failure(server, [],
                       "server never reached listening")
        return 1
    got = None
    deadline = time.time() + 5
    while True:
        got = subprocess.run(
            ["curl", "-sS", "--max-time", "5",
             "--cacert", CERT, f"https://{HOST}:{PORT}/"],
            capture_output=True, text=True)
        if got.returncode != 7 or time.time() >= deadline:
            break
        if server.poll() is not None:
            break
        time.sleep(0.25)
    print(f"curl said: {got.stdout.strip()}")
    if got.returncode != 0 or "pong from Machina" not in got.stdout:
        print(f"curl exit code: {got.returncode}")
        print("curl stderr:")
        print(got.stderr.strip() or "(empty)")
        report_failure(server, seen,
                       "curl did not get the pong")
        return 1
    out, err = finish(server, seen)
    print(f"Server saw: {out.strip().splitlines()[0] if out.strip() else '(nothing)'}")
    if err.strip():
        print("Server stderr:")
        print(err.strip())
    print("PASS: encrypted fetch got pong from Machina.")

    print()
    print("Starting again, sending plain TCP...")
    server = start_server()
    ready, seen = wait_listening(server)
    for line in seen:
        print(f"server: {line}")
    if not ready:
        report_failure(server, [],
                       "server never reached listening")
        return 1
    reply = b""
    try:
        with socket.create_connection(
                (HOST, PORT), timeout=5) as plain:
            plain.sendall(b"GET / HTTP/1.0\r\n\r\n")
            plain.settimeout(5)
            try:
                reply = plain.recv(4096)
            except OSError:
                reply = b""
    except OSError:
        reply = b""
    out, err = finish(server, seen)
    if err.strip():
        print("Server stderr:")
        print(err.strip())
    if b"pong" in reply or b"HTTP" in reply:
        print("FAIL: plain TCP got a plaintext reply.")
        return 1
    print("PASS: plain TCP refused, no plaintext reply.")

    print()
    print("Running with no grant...")
    got = subprocess.run(
        ["./machina", "run", "--allow-effects", "65",
         "examples/tls-server.machina"],
        capture_output=True, text=True, timeout=10)
    print("ungranted stderr:")
    print(got.stderr.strip() or "(empty)")
    try:
        with socket.create_connection(
                (HOST, PORT), timeout=0.5):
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
