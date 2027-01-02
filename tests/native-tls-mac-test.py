#!/usr/bin/env python3
"""Prove native Mac TLS on this MacBook, iteration 46.

Run with: make native-tls-mac-test

It makes a fresh self-signed test certificate naming
127.0.0.1 in a temporary folder, emits native macos-arm64
TLS client and server binaries, and runs five cases:
ungranted blank, self-signed rejected, with CA pong,
server encrypted pong, and plain TCP refused. Each case
prints one PASS line. The temporary folder, certificate,
key, and binaries are deleted at the end, pass or fail.

127.0.0.1 is deliberate: native TLS hosts are IP literals
only, and localhost can resolve to IPv6 first on macOS.
"""

import os
import platform
import select
import shutil
import socket
import ssl
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
HOST = "127.0.0.1"
SERVER_PORT = 18444


def ps(text):
    raw = text.encode()
    return [104, len(raw)] + list(raw)


def push_int(v):
    return [101, 1 if v < 0 else 0, abs(v)]


def client_program(port):
    body = [
        ps(HOST), push_int(port), [963],
        [402, 1], [402, 0],
        [401, 0], ps("ping from Machina\n"), [954],
        [402, 1], [105], [402, 0],
        [401, 0], push_int(4096), [953],
        [402, 1], [402, 2], [402, 0],
        [401, 2], [704], [105], [705],
        [401, 0], [955], [105], [505]]
    header = [2001, 1, 0, 3, 0, 65, len(body)]
    lines = ["1001 3 1 1 0 0 0 0 0", "",
             " ".join(map(str, header))]
    lines += ["  " + " ".join(map(str, ins)) for ins in body]
    lines.append("2999")
    return "\n".join(lines) + "\n"


class TlsEchoServer:
    def __init__(self, cert, key):
        self.ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        self.ctx.load_cert_chain(str(cert), str(key))
        self.ctx.minimum_version = ssl.TLSVersion.TLSv1_2
        self.ctx.set_alpn_protocols(["http/1.1"])
        self.sock = socket.socket()
        self.sock.setsockopt(socket.SOL_SOCKET,
                             socket.SO_REUSEADDR, 1)
        self.sock.bind((HOST, 0))
        self.port = self.sock.getsockname()[1]
        self.sock.listen(5)
        self.sock.settimeout(0.5)
        self.received = []
        self.handshakes = []
        self.stop = False
        self.thread = threading.Thread(target=self.serve,
                                       daemon=True)

    def serve(self):
        while not self.stop:
            try:
                conn, _ = self.sock.accept()
            except OSError:
                continue
            conn.settimeout(5)
            try:
                tls = self.ctx.wrap_socket(conn, server_side=True)
                self.handshakes.append(
                    (tls.version(), tls.selected_alpn_protocol()))
                data = tls.recv(4096)
                if data:
                    self.received.append(data)
                    tls.sendall(data)
                tls.close()
            except Exception:
                try:
                    conn.close()
                except OSError:
                    pass

    def __enter__(self):
        self.thread.start()
        return self

    def __exit__(self, *exc):
        self.stop = True
        self.thread.join(timeout=3)
        self.sock.close()


def run_client(binary, args):
    return subprocess.run([str(binary)] + args,
                          capture_output=True, text=True,
                          timeout=20)


def start_server(binary, cert, key):
    return subprocess.Popen(
        [str(binary), "--allow-effects", "65",
         "--allow-listen", f"tls:{HOST}:{SERVER_PORT}",
         "--tls-cert", str(cert), "--tls-key", str(key)],
        stdout=subprocess.PIPE, stderr=subprocess.PIPE)


def wait_listening(server, seconds=10):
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
    return False, lines


def finish(server, seen):
    try:
        out, err = server.communicate(timeout=15)
    except subprocess.TimeoutExpired:
        server.kill()
        out, err = server.communicate()
    return (out.decode("utf-8", "replace"),
            "\n".join(seen + ([err.decode("utf-8", "replace")]
                               if err else [])))


def main():
    if platform.system() != "Darwin":
        print("FAIL native tls mac test needs a Mac")
        return 1
    failures = 0

    def check(name, ok, detail=""):
        nonlocal failures
        if ok:
            print(f"PASS {name}", flush=True)
        else:
            failures += 1
            print(f"FAIL {name}", flush=True)
            if detail:
                print(detail, flush=True)

    tmp = Path(tempfile.mkdtemp(prefix="machina-native-tls-mac-"))
    try:
        cert = tmp / "cert.pem"
        key = tmp / "key.pem"
        made = subprocess.run(
            ["openssl", "req", "-x509", "-newkey", "rsa:2048",
             "-keyout", str(key), "-out", str(cert),
             "-days", "2", "-nodes", "-subj", "/CN=localhost",
             "-addext", "subjectAltName=IP:127.0.0.1,DNS:localhost",
             "-addext", "basicConstraints=critical,CA:TRUE",
             "-addext",
             "keyUsage=critical,keyCertSign,digitalSignature,keyEncipherment",
             "-addext", "extendedKeyUsage=serverAuth"],
            capture_output=True, text=True, timeout=60)
        if made.returncode != 0:
            print("FAIL could not make the test certificate")
            print(made.stderr.strip())
            return 1
        os.chmod(key, 0o600)

        with TlsEchoServer(cert, key) as echo:
            source = tmp / "tls-client.machina"
            source.write_text(client_program(echo.port))
            sealed = subprocess.run(
                [str(ROOT / "machina"), "seal", str(source)],
                capture_output=True, text=True, timeout=30)
            client = tmp / "tls-client"
            emitted = subprocess.run(
                [str(ROOT / "machina"), "emit-bin", "--target",
                 "macos-arm64", str(source), str(client)],
                capture_output=True, text=True, timeout=30)
            if sealed.returncode != 0 or emitted.returncode != 0:
                print("FAIL could not emit the native TLS client")
                print(sealed.stderr.strip())
                print(emitted.stderr.strip())
                return 1
            grant = ["--allow-effects", "65", "--allow-net",
                     f"tls:{HOST}:{echo.port}"]
            got = run_client(client, ["--allow-effects", "65"])
            check("native tls mac client ungranted blank",
                  got.returncode == 0 and got.stdout == "\n"
                  and echo.received == []
                  and echo.handshakes == [],
                  f"stdout {got.stdout!r} stderr {got.stderr!r}")
            got = run_client(client, grant)
            check("native tls mac client self-signed rejected",
                  got.returncode == 0 and got.stdout == "\n"
                  and "tls:" in got.stderr
                  and echo.received == [],
                  f"stdout {got.stdout!r} stderr {got.stderr!r}")
            got = run_client(client, grant + ["--tls-ca",
                                              str(cert)])
            check("native tls mac client with CA pong",
                  got.returncode == 0
                  and got.stdout == "ping from Machina\n\n"
                  and echo.received == [b"ping from Machina\n"]
                  and len(echo.handshakes) == 1
                  and echo.handshakes[0][1] == "http/1.1"
                  and echo.handshakes[0][0] in
                      ("TLSv1.3", "TLSv1.2"),
                  f"stdout {got.stdout!r} stderr {got.stderr!r} "
                  f"handshakes {echo.handshakes!r}")

        server = tmp / "tls-server"
        emitted = subprocess.run(
            [str(ROOT / "machina"), "emit-bin", "--target",
             "macos-arm64",
             str(ROOT / "examples" / "tls-server.machina"),
             str(server)],
            capture_output=True, text=True, timeout=30)
        if emitted.returncode != 0:
            print("FAIL could not emit the native TLS server")
            print(emitted.stderr.strip())
            return 1

        proc = start_server(server, cert, key)
        ready, seen = wait_listening(proc)
        reply = b""
        error = ""
        if ready:
            try:
                ctx = ssl.create_default_context(cafile=str(cert))
                ctx.minimum_version = ssl.TLSVersion.TLSv1_2
                ctx.set_alpn_protocols(["http/1.1"])
                with socket.create_connection(
                        (HOST, SERVER_PORT), timeout=10) as raw:
                    with ctx.wrap_socket(
                            raw, server_hostname=HOST) as tls:
                        tls.sendall(b"ping from Machina\n")
                        while True:
                            chunk = tls.recv(4096)
                            if not chunk:
                                break
                            reply += chunk
            except Exception as exc:
                error = repr(exc)
        out, err = finish(proc, seen)
        check("native tls mac server encrypted pong",
              ready and b"pong from Machina" in reply
              and "ping from Machina" in out
              and "handshake ok" in err,
              f"ready {ready} reply {reply!r} error {error} "
              f"stdout {out!r} stderr {err!r}")

        proc = start_server(server, cert, key)
        ready, seen = wait_listening(proc)
        reply = b""
        if ready:
            try:
                with socket.create_connection(
                        (HOST, SERVER_PORT), timeout=10) as raw:
                    raw.settimeout(10)
                    raw.sendall(b"ping plain\n")
                    try:
                        reply = raw.recv(4096)
                    except OSError:
                        reply = b""
            except OSError:
                reply = b""
        out, err = finish(proc, seen)
        check("native tls mac server plain refused",
              ready and b"pong" not in reply
              and "ping plain" not in out
              and "tls:" in err,
              f"ready {ready} reply {reply!r} "
              f"stdout {out!r} stderr {err!r}")
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    if failures:
        print(f"{failures} native tls mac case(s) failed")
        return 1
    print("All native tls mac cases passed.")
    print("The test certificate, key, and binaries are deleted.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
