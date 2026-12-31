#!/usr/bin/env python3
"""Honest Machina benchmarks, iteration 31.

Same workloads in four forms where available:
  machina-native  emit-bin linux-x64 binary, run directly
  machina-interp  the machina tool interpreting the same program
  python          CPython, idiomatic code
  c               cc -O2, straightforward code
  rust            rustc -O, only when rustc is on PATH

Method: every implementation must print the same answer first.
Then each command runs in round-robin order, repeats times, and
the median wall time is reported. Process startup is included,
because that is what a user waits for. Peak memory is the child
ru_maxrss from wait4, in kilobytes, from the median-time run's
repeat set maximum. Sizes are exact file bytes.

Workloads: loop sum, recursive fib, string building, map
insert and lookup, array sort of pseudo-random values. The
native array sort is insertion sort today, so the sort workload
is kept at 20000 values and the result says so plainly.

This script is not part of make test. Run: make bench
or python3 tests/bench.py [--repeats N]
"""

import argparse
import os
import platform
import shutil
import statistics
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BIN = ROOT / "machina"


def push_int(v):
    return [101, 1 if v < 0 else 0, abs(v)]


def push_str(s):
    return [104, len(s)] + [ord(ch) for ch in s]


def program(body, locals_=0, effects=1, functions=()):
    """Entry function 1 plus optional extra function bodies.
    Each extra function is (id, params, locals, ret, effects,
    body)."""
    lines = [f"1001 3 1 {1 + len(functions)} 0 0 0 0 0", ""]
    header = [2001, 1, 0, locals_, 0, effects, len(body)]
    lines.append(" ".join(map(str, header)))
    lines += ["  " + " ".join(map(str, ins)) for ins in body]
    lines.append("2999")
    for fid, params, loc, ret, eff, fbody in functions:
        header = [2001, fid, len(params)] + list(params) + \
            [loc, ret, eff, len(fbody)]
        lines.append(" ".join(map(str, header)))
        lines += ["  " + " ".join(map(str, ins)) for ins in fbody]
        lines.append("2999")
    return "\n".join(lines) + "\n"


def loop_program(n):
    # locals: 0 i, 1 sum
    body = [
        push_int(1), [402, 0], push_int(0), [402, 1],
        [401, 0], push_int(n), [304], [502, 17],
        [401, 1], [401, 0], [201], [402, 1],
        [401, 0], push_int(1), [201], [402, 0],
        [501, 4],
        [401, 1], [701], [705], [505],
    ]
    return program(body, locals_=2)


def fib_program(n):
    entry = [push_int(n), [503, 2, 1], [701], [705], [505]]
    fib = [
        [401, 0], push_int(2), [303], [502, 6],
        [401, 0], [504],
        [401, 0], push_int(1), [202], [503, 2, 1],
        [401, 0], push_int(2), [202], [503, 2, 1],
        [201], [504],
    ]
    return program(entry, functions=[(2, [1], 0, 1, 0, fib)])


def string_program(count):
    # locals: 0 builder, 1 i. Append a 10 byte piece count times,
    # finish, print the length.
    body = [
        push_int(1024), [610], [402, 0],
        push_int(0), [402, 1],
        [401, 1], push_int(count), [303], [502, 19],
        [401, 0], push_str("abcdefghij"), [611], [105],
        [402, 0],
        [401, 1], push_int(1), [201], [402, 1],
        [501, 5],
        [401, 0], [614], [605], [701], [705], [105], [505],
    ]
    return program(body, locals_=2)


def map_program(count):
    # locals: 0 map, 1 i, 2 sum. Insert k<i> -> i, then look
    # every key up and sum the values.
    body = [
        push_int(1024), [630], [402, 0],
        push_int(0), [402, 1],
        # insert loop at 6
        [401, 1], push_int(count), [303], [502, 24],
        [401, 0], push_str("k"), [401, 1], [609], [607],
        [401, 1], [631], [105], [105], [402, 0],
        [401, 1], push_int(1), [201], [402, 1],
        [501, 5],
        push_int(0), [402, 1], push_int(0), [402, 2],
        # lookup loop at 28
        [401, 1], push_int(count), [303], [502, 49],
        [401, 0], push_str("k"), [401, 1], [609], [607],
        [632], [105],
        [401, 2], [201], [402, 2],
        [105], [402, 0],
        [401, 1], push_int(1), [201], [402, 1],
        [501, 28],
        [401, 2], [701], [705], [404, 0], [505],
    ]
    return program(body, locals_=3)


def sort_program(count):
    # locals: 0 array, 1 i, 2 state. Fill with LCG values,
    # sort, print first and last.
    body = [
        push_int(0), [601], [402, 0],
        push_int(0), [402, 1],
        push_int(123456789), [402, 2],
        # fill loop at 9
        [401, 1], push_int(count), [303], [502, 30],
        [401, 2], push_int(1103515245), [203],
        push_int(12345), [201],
        push_int(2147483648), [205], [402, 2],
        [401, 0], [401, 2], push_int(1000000), [205],
        [615], [402, 0],
        [401, 1], push_int(1), [201], [402, 1],
        [501, 7],
        [401, 0], [617], [402, 0],
        [401, 0], push_int(0), [602], [701], [705], [402, 0],
        [401, 0], push_int(count - 1), [602], [701], [705],
        [105], [505],
    ]
    return program(body, locals_=3)


WORKLOADS = [
    ("loop sum 1..10,000,000", loop_program(10_000_000)),
    ("fib(27) recursive", fib_program(27)),
    ("string build 200,000 pieces", string_program(200_000)),
    ("map 20,000 insert+lookup", map_program(20_000)),
    ("sort 20,000 values", sort_program(20_000)),
]

PYTHON_SRC = {
    "loop sum 1..10,000,000": """
s = 0
for i in range(1, 10000001):
    s += i
print(s)
""",
    "fib(27) recursive": """
import sys
sys.setrecursionlimit(10000)
def fib(n):
    return n if n < 2 else fib(n - 1) + fib(n - 2)
print(fib(27))
""",
    "string build 200,000 pieces": """
parts = []
for _ in range(200000):
    parts.append("abcdefghij")
print(len("".join(parts)))
""",
    "map 20,000 insert+lookup": """
m = {}
for i in range(20000):
    m["k" + str(i)] = i
s = 0
for i in range(20000):
    s += m["k" + str(i)]
print(s)
""",
    "sort 20,000 values": """
state = 123456789
a = []
for _ in range(20000):
    state = (state * 1103515245 + 12345) % 2147483648
    a.append(state % 1000000)
a.sort()
print(a[0])
print(a[-1])
""",
}

C_SRC = {
    "loop sum 1..10,000,000": """
#include <stdio.h>
int main(void) {
    long long s = 0;
    for (long long i = 1; i <= 10000000LL; i++) s += i;
    printf("%lld\\n", s);
    return 0;
}
""",
    "fib(27) recursive": """
#include <stdio.h>
static long long fib(long long n) {
    return n < 2 ? n : fib(n - 1) + fib(n - 2);
}
int main(void) { printf("%lld\\n", fib(27)); return 0; }
""",
    "string build 200,000 pieces": """
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(void) {
    size_t cap = 1024, len = 0;
    char *buf = malloc(cap);
    for (int i = 0; i < 200000; i++) {
        if (len + 10 > cap) { cap *= 2; buf = realloc(buf, cap); }
        memcpy(buf + len, "abcdefghij", 10);
        len += 10;
    }
    printf("%zu\\n", len);
    free(buf);
    return 0;
}
""",
    "map 20,000 insert+lookup": """
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* Hand-written open-addressing hash table, string keys.
   C has no standard map, so this is the honest comparison. */
typedef struct { char *key; long long value; } Entry;
static Entry table[65536];
static unsigned long hash(const char *s) {
    unsigned long h = 1469598103934665603UL;
    while (*s) { h ^= (unsigned char)*s++; h *= 1099511628211UL; }
    return h;
}
static void put(const char *key, long long value) {
    size_t i = hash(key) & 65535;
    while (table[i].key && strcmp(table[i].key, key)) i = (i + 1) & 65535;
    if (!table[i].key) table[i].key = strdup(key);
    table[i].value = value;
}
static long long get(const char *key) {
    size_t i = hash(key) & 65535;
    while (strcmp(table[i].key, key)) i = (i + 1) & 65535;
    return table[i].value;
}
int main(void) {
    char key[32];
    for (int i = 0; i < 20000; i++) {
        snprintf(key, sizeof key, "k%d", i);
        put(key, i);
    }
    long long s = 0;
    for (int i = 0; i < 20000; i++) {
        snprintf(key, sizeof key, "k%d", i);
        s += get(key);
    }
    printf("%lld\\n", s);
    return 0;
}
""",
    "sort 20,000 values": """
#include <stdio.h>
#include <stdlib.h>
static int cmp(const void *a, const void *b) {
    long long x = *(const long long *)a, y = *(const long long *)b;
    return (x > y) - (x < y);
}
int main(void) {
    static long long a[20000];
    long long state = 123456789;
    for (int i = 0; i < 20000; i++) {
        state = (state * 1103515245LL + 12345) % 2147483648LL;
        a[i] = state % 1000000;
    }
    qsort(a, 20000, sizeof a[0], cmp);
    printf("%lld\\n%lld\\n", a[0], a[19999]);
    return 0;
}
""",
}

RUST_SRC = {
    "loop sum 1..10,000,000": """
fn main() {
    let mut s: i64 = 0;
    for i in 1..=10_000_000i64 { s += i; }
    println!("{}", s);
}
""",
    "fib(27) recursive": """
fn fib(n: i64) -> i64 { if n < 2 { n } else { fib(n - 1) + fib(n - 2) } }
fn main() { println!("{}", fib(27)); }
""",
    "string build 200,000 pieces": """
fn main() {
    let mut s = String::new();
    for _ in 0..200_000 { s.push_str("abcdefghij"); }
    println!("{}", s.len());
}
""",
    "map 20,000 insert+lookup": """
use std::collections::HashMap;
fn main() {
    let mut m: HashMap<String, i64> = HashMap::new();
    for i in 0..20_000i64 { m.insert(format!("k{}", i), i); }
    let mut s: i64 = 0;
    for i in 0..20_000i64 { s += m[&format!("k{}", i)]; }
    println!("{}", s);
}
""",
    "sort 20,000 values": """
fn main() {
    let mut state: i64 = 123456789;
    let mut a: Vec<i64> = Vec::new();
    for _ in 0..20_000 {
        state = (state * 1103515245 + 12345) % 2147483648;
        a.push(state % 1000000);
    }
    a.sort();
    println!("{}", a[0]);
    println!("{}", a[a.len() - 1]);
}
""",
}


LAUNCHER_SRC = """
#include <stdio.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
int main(int argc, char **argv) {
    pid_t pid = fork();
    if (pid == 0) {
        execv(argv[1], &argv[1]);
        _exit(127);
    }
    int status;
    struct rusage ru;
    wait4(pid, &status, 0, &ru);
    printf("\\n__PEAK_KB__ %ld\\n", ru.ru_maxrss);
    fflush(stdout);
    return WIFEXITED(status) ? WEXITSTATUS(status) : 1;
}
"""


def run_timed(argv, launcher):
    """Run once through the tiny launcher so peak memory belongs
    to the measured child alone, not to this Python process.
    Returns (seconds, peak_kb, stdout)."""
    start = time.perf_counter()
    got = subprocess.run([launcher] + argv, capture_output=True,
                         text=True)
    elapsed = time.perf_counter() - start
    if got.returncode != 0:
        raise RuntimeError(f"command failed: {argv} {got.stderr}")
    out, marker, peak = got.stdout.rpartition("__PEAK_KB__ ")
    return elapsed, int(peak.strip()), out.rstrip("\n") + "\n"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--repeats", type=int, default=5)
    args = parser.parse_args()
    if not BIN.exists():
        print("build first: make machina", file=sys.stderr)
        return 1
    native_ok = platform.system() == "Linux" and \
        platform.machine() in ("x86_64", "AMD64")
    rustc = shutil.which("rustc")
    cc = shutil.which("cc") or shutil.which("clang")
    print(f"host: {platform.system()} {platform.machine()}, "
          f"python {platform.python_version()}, "
          f"cc: {cc or 'none'}, rustc: {rustc or 'not available'}")
    print(f"method: same answer checked, {args.repeats} runs "
          "round-robin, median wall time, startup included, "
          "peak child memory from wait4")
    if not rustc:
        print("rust: rustc is not installed on this machine, "
              "so no Rust numbers are claimed")
    if not native_ok:
        print("machina-native: skipped, emit-bin linux-x64 "
              "binaries do not run on this host")

    with tempfile.TemporaryDirectory() as tmp_name:
        tmp = Path(tmp_name)
        launcher_src = tmp / "launcher.c"
        launcher_src.write_text(LAUNCHER_SRC)
        launcher = tmp / "launcher"
        if cc:
            subprocess.run([cc, "-O2", "-o", str(launcher),
                            str(launcher_src)],
                           check=True, capture_output=True)
        else:
            print("memory: no C compiler for the launcher, "
                  "peak memory unavailable")
            return 1
        for name, source in WORKLOADS:
            slug = "".join(ch if ch.isalnum() else "-"
                           for ch in name).strip("-")
            mpath = tmp / f"{slug}.machina"
            mpath.write_text(source)
            subprocess.run([str(BIN), "seal", str(mpath)],
                           check=True, capture_output=True)
            commands = {}
            sizes = {}
            if native_ok:
                npath = tmp / f"{slug}.native"
                subprocess.run(
                    [str(BIN), "emit-bin", "--target", "linux-x64",
                     str(mpath), str(npath)],
                    check=True, capture_output=True)
                npath.chmod(0o755)
                commands["machina-native"] = [str(npath)]
                sizes["machina-native"] = npath.stat().st_size
            commands["machina-interp"] = [
                str(BIN), "run", "--max-steps", "2000000000",
                str(mpath)]
            sizes["machina-interp"] = BIN.stat().st_size
            ppath = tmp / f"{slug}.py"
            ppath.write_text(PYTHON_SRC[name])
            commands["python"] = [sys.executable, str(ppath)]
            if cc:
                cpath = tmp / f"{slug}.c"
                cpath.write_text(C_SRC[name])
                cbin = tmp / f"{slug}.cbin"
                subprocess.run([cc, "-O2", "-o", str(cbin),
                                str(cpath)],
                               check=True, capture_output=True)
                commands["c -O2"] = [str(cbin)]
                sizes["c -O2"] = cbin.stat().st_size
            if rustc:
                rpath = tmp / f"{slug}.rs"
                rpath.write_text(RUST_SRC[name])
                rbin = tmp / f"{slug}.rbin"
                subprocess.run([rustc, "-O", "-o", str(rbin),
                                str(rpath)],
                               check=True, capture_output=True)
                commands["rust -O"] = [str(rbin)]
                sizes["rust -O"] = rbin.stat().st_size

            # Correctness first: one answer from everyone.
            answers = {}
            for label, argv in commands.items():
                _, _, out = run_timed(argv, str(launcher))
                answers[label] = out
            distinct = set(answers.values())
            if len(distinct) != 1:
                print(f"\n{name}: ANSWERS DIFFER {answers}")
                return 1
            answer = distinct.pop().strip().replace("\n", ", ")

            times = {label: [] for label in commands}
            peaks = {label: 0 for label in commands}
            for _ in range(args.repeats):
                for label, argv in commands.items():
                    elapsed, peak, _ = run_timed(argv, str(launcher))
                    times[label].append(elapsed)
                    peaks[label] = max(peaks[label], peak)
            print(f"\n{name}  (answer {answer})")
            for label in commands:
                median = statistics.median(times[label])
                size = sizes.get(label)
                size_text = f"{size:>9,} B" if size else "        -"
                print(f"  {label:<15} {median * 1000:9.1f} ms  "
                      f"peak {peaks[label] / 1024:7.1f} MB  "
                      f"binary {size_text}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
