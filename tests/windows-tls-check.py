#!/usr/bin/env python3
"""Check Machina TLS client behavior against the local test server.

Portable: the same script runs on Windows CI and on Linux or
macOS for a local logic check. Start the server first:

    make tls-test-server

Then run:

    python tests/windows-tls-check.py

Three cases must hold, or this script exits nonzero:

1. Ungranted: one blank line, nothing sent.
2. Granted without the test CA: one blank line and a tls:
   refusal on stderr. The self-signed certificate is rejected.
3. Granted with --tls-ca tls-test-cert.pem: pong from Machina.

Each case output is written to a log file for CI artifacts.
"""

import argparse
import os
import subprocess
import sys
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
    if failed:
        print(f"TLS check FAILED: {', '.join(failed)}")
        return 1
    print("TLS check PASS: ungranted blank, no-CA rejected, "
          "with-CA pong.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
