#!/usr/bin/env python3
"""Check Machina TLS client and server behavior.

Portable: the same script runs on Windows CI and on Linux or
macOS for a local logic check. Start the server first:

    make tls-test-server

Then run:

    python tests/windows-tls-check.py

Client cases must hold, or this script exits nonzero:

1. Ungranted: one blank line, nothing sent.
2. Granted without the test CA: one blank line and a tls:
   refusal on stderr. The self-signed certificate is rejected.
3. Granted with --tls-ca tls-test-cert.pem: pong from Machina.

Then the server cases, iteration 44, with a fresh throwaway
certificate this script makes and deletes:

4. Encrypted fetch from a verifying client: pong.
5. Plain TCP to the TLS port: refused, no plaintext.
6. No listen grant: blank output, nothing listening.

Then the native PE cases, iteration 47, Windows only. The
script emits examples/tls.machina and
examples/tls-server.machina for windows-x64 with machina.exe
and runs the emitted binaries: client ungranted blank,
self-signed rejected, with CA pong, server encrypted pong,
plain TCP refused, server ungranted blank. Native TLS hosts
are IP literals only, so the client run cases use a sealed
temporary variant of the client program naming 127.0.0.1 on
the same port, and the test certificate names 127.0.0.1
with keyEncipherment in keyUsage. On Linux or macOS the
native cases are skipped, because a PE cannot run there.
Emitted binaries, the temporary program, and pem files are
deleted after, pass or fail.

No workflow change is needed: the same CI step runs this
script, and the server cases ride along.

Each case output is written to a log file for CI artifacts.
"""

import argparse
import os
import shutil
import socket
import ssl
import subprocess
import sys
import tempfile
import threading
import time

CERT = "tls-test-cert.pem"
EXAMPLE = os.path.join("examples", "tls.machina")


def find_machina(given):
    if given:
        return given
    for name in ("machina.exe", "machina",
                 os.path.join(".", "machina.exe"),
                 os.path.join(".", "machina")):
        if os.path.isfile(name):
            return os.path.join(".", name) \
                if os.sep not in name else name
    return os.path.join(".", "machina.exe"
                        if sys.platform.startswith("win")
                        else "machina")


def wait_for_server(log_path, timeout=60):
    """Wait until the certificate exists and the server listens."""
    deadline = time.time() + timeout
    while time.time() < deadline:
        cert_ready = os.path.isfile(CERT) \
            and os.path.getsize(CERT) > 0
        listening = False
        if log_path and os.path.isfile(log_path):
            try:
                with open(log_path, "r", errors="replace") as f:
                    listening = "listening on localhost" in f.read()
            except OSError:
                listening = False
        elif cert_ready:
            # No log to read: certificate made means the server
            # is about to listen; give it a moment in the loop.
            listening = True
        if cert_ready and listening:
            return True
        time.sleep(0.25)
    return False


def run_case(name, command, log_dir):
    print(f"Case {name}: {' '.join(command)}", flush=True)
    try:
        done = subprocess.run(command, capture_output=True,
                              text=True, timeout=30)
        rc, out, err = done.returncode, done.stdout, done.stderr
    except subprocess.TimeoutExpired as e:
        rc = -1
        out = e.stdout.decode() if isinstance(e.stdout, bytes) \
            else (e.stdout or "")
        err = e.stderr.decode() if isinstance(e.stderr, bytes) \
            else (e.stderr or "")
        err += "\ncheck script: case timed out after 30 seconds\n"
    os.makedirs(log_dir, exist_ok=True)
    with open(os.path.join(log_dir, f"{name}.log"), "w") as f:
        f.write(f"command: {' '.join(command)}\n")
        f.write(f"exit code: {rc}\n")
        f.write(f"stdout: {out!r}\n")
        f.write(f"stderr: {err!r}\n")
    print(f"  exit {rc} stdout {out!r} stderr {err!r}",
          flush=True)
    return rc, out, err


SERVER_CERT = "tls-server-cert.pem"
SERVER_KEY = "tls-server-key.pem"
SERVER_EXAMPLE = os.path.join("examples", "tls-server.machina")
SERVER_HOST = "127.0.0.1"
SERVER_PORT = 18444


def write_log(log_dir, name, text):
    os.makedirs(log_dir, exist_ok=True)
    with open(os.path.join(log_dir, f"{name}.log"), "w") as f:
        f.write(text)


def make_server_certificate():
    """Fresh throwaway certificate naming 127.0.0.1, the
    same shape make tls-server-test uses. Deleted after."""
    made = subprocess.run(
        ["openssl", "req", "-x509", "-newkey", "rsa:2048",
         "-keyout", SERVER_KEY, "-out", SERVER_CERT,
         "-days", "2", "-nodes", "-subj", "/CN=localhost",
         "-addext",
         "subjectAltName=IP:127.0.0.1,DNS:localhost",
         "-addext", "basicConstraints=critical,CA:TRUE",
         "-addext",
         "keyUsage=critical,keyCertSign,digitalSignature,keyEncipherment",
         "-addext", "extendedKeyUsage=serverAuth"],
        capture_output=True, text=True)
    if made.returncode != 0:
        print("Could not make the server certificate.")
        print(made.stderr.strip())
        return False
    try:
        os.chmod(SERVER_KEY, 0o600)
    except OSError:
        pass
    return True


def start_machina_server(machina):
    """Start the TLS server example under an exact grant.
    A thread collects stderr lines, because select on a
    pipe does not work on Windows. Readiness is the
    listening line, never a probe connection, because a
    probe would consume the one accept."""
    proc = subprocess.Popen(
        [machina, "run", "--allow-effects", "65",
         "--allow-listen", f"tls:{SERVER_HOST}:{SERVER_PORT}",
         "--tls-cert", SERVER_CERT, "--tls-key", SERVER_KEY,
         SERVER_EXAMPLE],
        stdout=subprocess.PIPE, stderr=subprocess.PIPE,
        text=True)
    lines = []

    def collect():
        for line in proc.stderr:
            lines.append(line.rstrip("\n"))

    thread = threading.Thread(target=collect, daemon=True)
    thread.start()
    return proc, lines, thread


def wait_listening(proc, lines, timeout=10):
    deadline = time.time() + timeout
    while time.time() < deadline:
        if any("listening on" in line for line in lines):
            return True
        if proc.poll() is not None:
            time.sleep(0.2)
            return any("listening on" in line
                       for line in lines)
        time.sleep(0.05)
    return False


def finish_server(proc, lines, thread):
    try:
        out, _ = proc.communicate(timeout=10)
    except subprocess.TimeoutExpired:
        proc.kill()
        out, _ = proc.communicate()
    thread.join(timeout=2)
    return out, "\n".join(lines)


def server_cases(machina, log_dir):
    """Iteration 44: the Machina TLS server on this
    machine. Encrypted fetch pong, plain TCP refused,
    ungranted blank. Returns failed case names."""
    failed = []
    if not make_server_certificate():
        return ["server-certificate"]
    try:
        # Encrypted fetch with a verifying Python client.
        proc, lines, thread = start_machina_server(machina)
        ready = wait_listening(proc, lines)
        reply = ""
        alpn = None
        error = ""
        if ready:
            try:
                context = ssl.SSLContext(
                    ssl.PROTOCOL_TLS_CLIENT)
                context.minimum_version = ssl.TLSVersion.TLSv1_2
                context.load_verify_locations(SERVER_CERT)
                context.set_alpn_protocols(["http/1.1"])
                with socket.create_connection(
                        (SERVER_HOST, SERVER_PORT),
                        timeout=5) as raw:
                    with context.wrap_socket(
                            raw,
                            server_hostname=SERVER_HOST) as tls:
                        alpn = tls.selected_alpn_protocol()
                        tls.sendall(
                            b"GET / HTTP/1.1\r\n"
                            b"Host: 127.0.0.1\r\n\r\n")
                        reply = tls.recv(4096).decode(
                            "utf-8", "replace")
            except (OSError, ssl.SSLError) as e:
                error = str(e)
        out, err = finish_server(proc, lines, thread)
        write_log(log_dir, "server-encrypted",
                  f"ready: {ready}\nreply: {reply!r}\n"
                  f"alpn: {alpn!r}\nerror: {error!r}\n"
                  f"stdout: {out!r}\nstderr:\n{err}\n")
        ok = ready and "pong from Machina" in reply \
            and out.strip().startswith("GET /")
        print(f"{'PASS' if ok else 'FAIL'} server-encrypted "
              f"reply {reply.strip()!r} alpn {alpn!r} "
              f"error {error!r}", flush=True)
        if not ok:
            failed.append("server-encrypted")
            print(f"  server stdout {out!r} stderr {err!r}",
                  flush=True)

        # Plain TCP must fail the handshake, no plaintext.
        proc, lines, thread = start_machina_server(machina)
        ready = wait_listening(proc, lines)
        plain_reply = b""
        if ready:
            try:
                with socket.create_connection(
                        (SERVER_HOST, SERVER_PORT),
                        timeout=5) as plain:
                    plain.sendall(b"GET / HTTP/1.0\r\n\r\n")
                    plain.settimeout(5)
                    try:
                        plain_reply = plain.recv(4096)
                    except OSError:
                        plain_reply = b""
            except OSError:
                plain_reply = b""
        out, err = finish_server(proc, lines, thread)
        write_log(log_dir, "server-plain",
                  f"ready: {ready}\n"
                  f"plain reply: {plain_reply!r}\n"
                  f"stdout: {out!r}\nstderr:\n{err}\n")
        ok = ready and b"pong" not in plain_reply \
            and b"HTTP" not in plain_reply
        print(f"{'PASS' if ok else 'FAIL'} server-plain "
              f"reply {plain_reply!r}", flush=True)
        if not ok:
            failed.append("server-plain")
            print(f"  server stdout {out!r} stderr {err!r}",
                  flush=True)

        # No grant: blank output, nothing listening.
        rc, out, err = run_case(
            "server-ungranted",
            [machina, "run", "--allow-effects", "65",
             SERVER_EXAMPLE], log_dir)
        listening = False
        try:
            with socket.create_connection(
                    (SERVER_HOST, SERVER_PORT), timeout=0.5):
                listening = True
        except OSError:
            listening = False
        ok = rc == 0 and out == "\n" and not listening
        print(f"{'PASS' if ok else 'FAIL'} server-ungranted",
              flush=True)
        if not ok:
            failed.append("server-ungranted")
    finally:
        for path in (SERVER_CERT, SERVER_KEY):
            try:
                os.remove(path)
            except OSError:
                pass
    return failed


NATIVE_CLIENT_EXE = "tls-native-client.exe"
NATIVE_EXAMPLE_EXE = "tls-example-native.exe"
NATIVE_SERVER_EXE = "tls-native-server.exe"


def ps(text):
    raw = text.encode()
    return [104, len(raw)] + list(raw)


def push_int(v):
    return [101, 1 if v < 0 else 0, abs(v)]


def native_client_program(port):
    """Same shape as examples/tls.machina, host 127.0.0.1.
    Native TLS refuses hostnames, so the emitted client
    run cases need the IP literal form."""
    body = [
        ps("127.0.0.1"), push_int(port), [963],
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


def start_native_server(binary):
    proc = subprocess.Popen(
        [binary, "--allow-effects", "65",
         "--allow-listen", f"tls:{SERVER_HOST}:{SERVER_PORT}",
         "--tls-cert", SERVER_CERT, "--tls-key", SERVER_KEY],
        stdout=subprocess.PIPE, stderr=subprocess.PIPE,
        text=True)
    lines = []

    def collect():
        for line in proc.stderr:
            lines.append(line.rstrip("\n"))

    thread = threading.Thread(target=collect, daemon=True)
    thread.start()
    return proc, lines, thread


def native_cases(machina, log_dir):
    """Iteration 47: emitted windows-x64 PE TLS client and
    server. Windows only; skipped elsewhere. Returns
    failed case names."""
    if not sys.platform.startswith("win"):
        print("SKIP native PE cases: not Windows, a PE "
              "cannot run here.", flush=True)
        return []
    failed = []
    tmp = tempfile.mkdtemp(prefix="machina-native-tls-win-")
    source = os.path.join(tmp, "tls-client.machina")
    try:
        # Emit both examples for windows-x64 with machina.exe.
        for name, example, out in (
                ("native-emit-client", EXAMPLE,
                 NATIVE_EXAMPLE_EXE),
                ("native-emit-server", SERVER_EXAMPLE,
                 NATIVE_SERVER_EXE)):
            rc, out_text, err = run_case(
                name,
                [machina, "emit-bin", "--target",
                 "windows-x64", example, out], log_dir)
            ok = rc == 0 and os.path.isfile(out) \
                and os.path.getsize(out) > 0
            print(f"{'PASS' if ok else 'FAIL'} {name}",
                  flush=True)
            if not ok:
                failed.append(name)
        if failed:
            return failed
        # Sealed IP literal client variant for the run cases.
        with open(source, "w") as f:
            f.write(native_client_program(18443))
        rc, out_text, err = run_case(
            "native-seal-client", [machina, "seal", source],
            log_dir)
        rc2, out_text, err = run_case(
            "native-emit-ip-client",
            [machina, "emit-bin", "--target", "windows-x64",
             source, NATIVE_CLIENT_EXE], log_dir)
        if rc != 0 or rc2 != 0 \
                or not os.path.isfile(NATIVE_CLIENT_EXE):
            print("FAIL native-emit-ip-client", flush=True)
            return ["native-emit-ip-client"]
        client = os.path.join(".", NATIVE_CLIENT_EXE)
        base = [client, "--allow-effects", "65"]
        grant = ["--allow-net", "tls:127.0.0.1:18443"]
        cases = [
            ("native-ungranted", base,
             lambda rc, out, err: rc == 0 and out == "\n"),
            ("native-no-ca", base + grant,
             lambda rc, out, err: rc == 0 and out == "\n"
             and "tls:" in err),
            ("native-with-ca",
             base + grant + ["--tls-ca", CERT],
             lambda rc, out, err: rc == 0
             and out.strip() == "pong from Machina"),
        ]
        for name, command, expect in cases:
            rc, out, err = run_case(name, command, log_dir)
            if expect(rc, out, err):
                print(f"PASS {name}", flush=True)
            else:
                print(f"FAIL {name}", flush=True)
                failed.append(name)
        # Native server cases with a fresh certificate whose
        # keyUsage includes keyEncipherment.
        if not make_server_certificate():
            return failed + ["native-server-certificate"]
        try:
            server = os.path.join(".", NATIVE_SERVER_EXE)
            proc, lines, thread = start_native_server(server)
            ready = wait_listening(proc, lines)
            reply = ""
            alpn = None
            error = ""
            if ready:
                try:
                    context = ssl.SSLContext(
                        ssl.PROTOCOL_TLS_CLIENT)
                    context.minimum_version = \
                        ssl.TLSVersion.TLSv1_2
                    context.load_verify_locations(SERVER_CERT)
                    context.set_alpn_protocols(["http/1.1"])
                    with socket.create_connection(
                            (SERVER_HOST, SERVER_PORT),
                            timeout=5) as raw:
                        with context.wrap_socket(
                                raw,
                                server_hostname=SERVER_HOST) \
                                as tls:
                            alpn = \
                                tls.selected_alpn_protocol()
                            tls.sendall(
                                b"GET / HTTP/1.1\r\n"
                                b"Host: 127.0.0.1\r\n\r\n")
                            reply = tls.recv(4096).decode(
                                "utf-8", "replace")
                except (OSError, ssl.SSLError) as e:
                    error = str(e)
            out, err = finish_server(proc, lines, thread)
            write_log(log_dir, "native-server-encrypted",
                      f"ready: {ready}\nreply: {reply!r}\n"
                      f"alpn: {alpn!r}\nerror: {error!r}\n"
                      f"stdout: {out!r}\nstderr:\n{err}\n")
            ok = ready and "pong from Machina" in reply \
                and out.strip().startswith("GET /")
            print(f"{'PASS' if ok else 'FAIL'} "
                  f"native-server-encrypted "
                  f"reply {reply.strip()!r} alpn {alpn!r} "
                  f"error {error!r}", flush=True)
            if not ok:
                failed.append("native-server-encrypted")
                print(f"  server stdout {out!r} "
                      f"stderr {err!r}", flush=True)

            proc, lines, thread = start_native_server(server)
            ready = wait_listening(proc, lines)
            plain_reply = b""
            if ready:
                try:
                    with socket.create_connection(
                            (SERVER_HOST, SERVER_PORT),
                            timeout=5) as plain:
                        plain.sendall(
                            b"GET / HTTP/1.0\r\n\r\n")
                        plain.settimeout(5)
                        try:
                            plain_reply = plain.recv(4096)
                        except OSError:
                            plain_reply = b""
                except OSError:
                    plain_reply = b""
            out, err = finish_server(proc, lines, thread)
            write_log(log_dir, "native-server-plain",
                      f"ready: {ready}\n"
                      f"plain reply: {plain_reply!r}\n"
                      f"stdout: {out!r}\nstderr:\n{err}\n")
            ok = ready and b"pong" not in plain_reply \
                and b"HTTP" not in plain_reply
            print(f"{'PASS' if ok else 'FAIL'} "
                  f"native-server-plain "
                  f"reply {plain_reply!r}", flush=True)
            if not ok:
                failed.append("native-server-plain")
                print(f"  server stdout {out!r} "
                      f"stderr {err!r}", flush=True)

            rc, out, err = run_case(
                "native-server-ungranted",
                [server, "--allow-effects", "65"], log_dir)
            listening = False
            try:
                with socket.create_connection(
                        (SERVER_HOST, SERVER_PORT),
                        timeout=0.5):
                    listening = True
            except OSError:
                listening = False
            ok = rc == 0 and out == "\n" and not listening
            print(f"{'PASS' if ok else 'FAIL'} "
                  f"native-server-ungranted", flush=True)
            if not ok:
                failed.append("native-server-ungranted")
        finally:
            for path in (SERVER_CERT, SERVER_KEY):
                try:
                    os.remove(path)
                except OSError:
                    pass
    finally:
        for path in (NATIVE_CLIENT_EXE, NATIVE_EXAMPLE_EXE,
                     NATIVE_SERVER_EXE):
            try:
                os.remove(path)
            except OSError:
                pass
        shutil.rmtree(tmp, ignore_errors=True)
    return failed


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--machina", default="",
                        help="path to the machina binary")
    parser.add_argument("--server-log", default="",
                        help="tls-test-server log to wait on")
    parser.add_argument("--log-dir", default="tls-check-logs",
                        help="folder for per-case logs")
    args = parser.parse_args()

    machina = find_machina(args.machina)
    if not wait_for_server(args.server_log):
        print("FAIL: test server did not start in time. "
              "Start it first with: make tls-test-server")
        return 1
    print("Test server is listening.", flush=True)

    base = [machina, "run", "--allow-effects", "65"]
    grant = ["--allow-net", "tls:localhost:18443"]
    cases = [
        ("ungranted", base + [EXAMPLE],
         lambda rc, out, err: rc == 0 and out == "\n"),
        ("no-ca", base + grant + [EXAMPLE],
         lambda rc, out, err: rc == 0 and out == "\n"
         and "tls:" in err),
        ("with-ca",
         base + grant + ["--tls-ca", CERT, EXAMPLE],
         lambda rc, out, err: rc == 0
         and out.strip() == "pong from Machina"),
    ]
    failed = []
    for name, command, expect in cases:
        rc, out, err = run_case(name, command, args.log_dir)
        if expect(rc, out, err):
            print(f"PASS {name}", flush=True)
        else:
            print(f"FAIL {name}", flush=True)
            failed.append(name)
    failed += server_cases(machina, args.log_dir)
    failed += native_cases(machina, args.log_dir)
    if failed:
        print(f"TLS check FAILED: {', '.join(failed)}")
        return 1
    print("TLS check PASS: client ungranted blank, no-CA "
          "rejected, with-CA pong; server encrypted pong, "
          "plain refused, ungranted blank; native PE cases "
          "passed on Windows, skipped elsewhere.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
