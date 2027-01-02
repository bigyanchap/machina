#!/usr/bin/env python3
"""Machina test suite.

Covers the shipped examples, checker rejections, runtime errors,
seal tampering, and 100 generated demo programs whose outputs are
verified against Python. Run from the repo root: make test
"""
import os
import pathlib
import random
import shutil
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
BIN = pathlib.Path(os.environ.get("MACHINA_BIN", ROOT / "machina"))
PASSED = 0
FAILED = []


def run(args, env=None):
    return subprocess.run([str(BIN)] + args, capture_output=True,
                          text=True, errors="replace", env=env)


def check(name, condition, detail=""):
    global PASSED
    if condition:
        PASSED += 1
    else:
        FAILED.append(f"{name}: {detail}")


def program(body, locals_=0, effects=1, ret=0, params=(),
            shapes=()):
    """One entry function. body is a list of instruction token lists.
    shapes is a list of (shape id, field types)."""
    header = [2001, 1, len(params)] + list(params) + \
        [locals_, ret, effects, len(body)]
    lines = [f"1001 3 1 1 {len(shapes)} 0 0 0 0", ""]
    for shape_id, field_types in shapes:
        lines.append(" ".join(map(str, [3001, shape_id,
                                        len(field_types)]
                                      + list(field_types))))
    lines.append(" ".join(map(str, header)))
    lines += ["  " + " ".join(map(str, ins)) for ins in body]
    lines.append("2999")
    return "\n".join(lines) + "\n"


def push_int(v):
    return [101, 1 if v < 0 else 0, abs(v)]


def seal_and_run(tmp, name, text):
    path = tmp / f"{name}.machina"
    path.write_text(text)
    sealed = run(["seal", str(path)])
    if sealed.returncode != 0:
        return sealed, None
    return sealed, run(["run", str(path)])


def expect_seal_reject(tmp, name, text, code):
    path = tmp / f"{name}.machina"
    path.write_text(text)
    result = run(["seal", str(path)])
    check(name, result.returncode != 0 and code in result.stderr,
          f"expected {code}, got rc={result.returncode} {result.stderr!r}")


def main():
    if not BIN.exists():
        print("machina binary missing; run make first")
        return 1

    # Shipped examples: exact expected output.
    expected = {
        "hello": "Hello from Machina\n",
        "fib": "6765\n",
        "loop": "5000050000\n",
        "array": "150\n",
        "types": "7\ntrue\n7\n",
        "ownership": "ownedowned\n24\n",
        "records": "30\nBigyan 2026\n",
        "maps": "3\n2\n10\n",
        "data": "3\napple\napple,banana,cherry\ntruegreen\n"
                "true42\nfalsenot found\n7\n",
        "contracts": "84\n",
        "power": "machina numbers\nMACHINA\n6\nmachina\n"
                 "true\n42\ntrue\n2.5\n3.14159265358979\n"
                 "ababab\n1 two 1\n0.841470984807897\n"
                 "1.4142135623731\n1024\ntrue\ntrue\nfalse\n"
                 "true\n3\ntrue\ntrue\n2\n",
        "stats": "mean 5\nmedian 4.5\nstddev 2\nmode 4\n"
                 "percentile75 5.5\ncorrelation 1\n"
                 "intercept 0\nslope 2\nint sum 14\n"
                 "int mean 2.8\n",
        "calculus": "derivative sin at 1 0.540302305863103\n"
                    "integral sin 0 to pi 2.00000000000108\n"
                    "gradient x 5.99999999994575\n"
                    "gradient y 7.99999999989508\n"
                    "root sin 3.14159265358979\n"
                    "minimum 2\n",
    }
    for name, want in expected.items():
        path = ROOT / "examples" / f"{name}.machina"
        checked = run(["check", str(path)])
        check(f"example {name} checks", checked.returncode == 0,
              checked.stderr)
        got = run(["run", str(path)])
        check(f"example {name} output", got.stdout == want,
              f"got {got.stdout!r} want {want!r}")

    # Effects example: deterministic random in range, same twice.
    eff = ROOT / "examples" / "effects.machina"
    first = run(["run", str(eff)]).stdout.strip()
    second = run(["run", str(eff)]).stdout.strip()
    check("effects deterministic", first == second and first.isdigit()
          and 0 <= int(first) < 100, f"{first!r} vs {second!r}")

    # Explain: the human trust surface. Plain summary first, then
    # readable pseudocode folded by rule. No opcode names, no bare
    # effect mask in the readable form.
    got = run(["explain", str(ROOT / "examples" / "fib.machina")])
    check("explain fib summary and pseudocode",
          got.returncode == 0
          and "What this program does, in plain words" in got.stdout
          and "Seal: matches. Checker: passed." in got.stdout
          and "- print to the console" in got.stdout
          and "- use the network" in got.stdout
          and "if arg0 < 2:" in got.stdout
          and "return function2(arg0 - 1) + function2(arg0 - 2)"
              in got.stdout
          and "PUSH_INT" not in got.stdout
          and "effects 1" not in got.stdout,
          got.stdout + got.stderr)
    got = run(["explain", str(ROOT / "examples" / "files.machina")])
    check("explain files in words",
          got.returncode == 0
          and "read and write files inside the allowed folder only"
              in got.stdout
          and "- use the network" in got.stdout
          and '"note.txt"' in got.stdout
          and 'local0 = open file "note.txt" for writing' in got.stdout
          and "effects 17" not in got.stdout,
          got.stdout + got.stderr)
    got = run(["explain", str(ROOT / "examples" / "loop.machina")])
    check("explain loop as while",
          got.returncode == 0
          and "while local0 <= 100000:" in got.stdout,
          got.stdout + got.stderr)
    got = run(["explain", str(ROOT / "examples" / "contracts.machina")])
    check("explain contracts in words",
          got.returncode == 0
          and "Contracts: 2 check(s)" in got.stdout
          and "require_in_range(arg0, 0, 100)" in got.stdout
          and "blame this function" in got.stdout,
          got.stdout + got.stderr)
    got = run(["explain", "--raw",
               str(ROOT / "examples" / "fib.machina")])
    check("explain raw keeps disassembly",
          got.returncode == 0 and "PUSH_INT 20" in got.stdout
          and "can: print to the console" in got.stdout,
          got.stdout + got.stderr)
    explain_ok = 0
    example_files = sorted((ROOT / "examples").glob("*.machina"))
    for example in example_files:
        got = run(["explain", str(example)])
        if (got.returncode == 0
                and "What this program does, in plain words"
                in got.stdout
                and "unknown value" not in got.stdout):
            explain_ok += 1
    check("explain all examples",
          explain_ok == len(example_files) == 28,
          f"{explain_ok}/{len(example_files)} explained")

    with tempfile.TemporaryDirectory() as td:
        tmp = pathlib.Path(td)

        # Letters are not Machina.
        path = tmp / "letters.machina"
        path.write_text("1001 3 1 1 0 0 0 0 0 hello\n")
        result = run(["check", str(path)])
        check("letters rejected", result.returncode != 0
              and "E001" in result.stderr, result.stderr)

        # Tampering after sealing breaks the checksum.
        text = program([push_int(42), [701], [705], [505]])
        sealed, got = seal_and_run(tmp, "answer", text)
        check("sealed program runs", got is not None and got.stdout == "42\n",
              sealed.stderr)
        path = tmp / "answer.machina"
        path.write_text(path.read_text().replace("42", "43"))
        result = run(["check", str(path)])
        check("tamper detected", result.returncode != 0
              and "E100" in result.stderr, result.stderr)
        result = run(["explain", str(path)])
        check("explain refuses tampered program",
              result.returncode != 0 and "E100" in result.stderr
              and "What this program does" not in result.stdout,
              result.stdout + result.stderr)

        # Checker rejections. Seal refuses anything the checker rejects.
        expect_seal_reject(tmp, "type error", program([
            push_int(1), [104, 1, 65], [201], [105], [505]]), "E140")
        expect_seal_reject(tmp, "undeclared effect", program([
            push_int(1), [701], [505]], effects=0), "E120")
        expect_seal_reject(tmp, "stack underflow", program([
            [201], [505]]), "E111")
        expect_seal_reject(tmp, "unassigned local", program([
            [401, 0], [105], [505]], locals_=1), "E151")
        expect_seal_reject(tmp, "bad jump", program([
            [501, 99], [505]]), "E160")
        expect_seal_reject(tmp, "bad bool", program([
            [103, 2], [105], [505]]), "E133")
        expect_seal_reject(tmp, "unknown opcode", program([
            [999], [505]]), "E022")
        expect_seal_reject(tmp, "wrong return type", program([
            [103, 1], [504]], ret=1), "E181")
        expect_seal_reject(tmp, "local type change", program([
            push_int(1), [402, 0], [103, 1], [402, 0], [505]],
            locals_=1), "E152")
        expect_seal_reject(tmp, "stack merge mismatch", program([
            [103, 1], [502, 3], push_int(1), [505]]), "E101")

        # Runtime errors in programs the checker rightly accepts.
        expect_seal_reject(tmp, "literal division by zero", program([
            push_int(1), push_int(0), [204], [701], [505]]), "E251")
        _, got = seal_and_run(tmp, "divzero", program([
            push_int(1), [706], [706], [202], [204], [701], [505]],
            effects=5))
        check("division by zero", got is not None
              and got.returncode != 0 and "R002" in got.stderr,
              got.stderr if got else "no run")
        _, got = seal_and_run(tmp, "overflow", program([
            push_int(9223372036854775807), push_int(1), [201],
            [701], [505]]))
        check("integer overflow", got.returncode != 0
              and "R003" in got.stderr, got.stderr)
        _, got = seal_and_run(tmp, "oob", program([
            push_int(3), [601], push_int(9), [602], [107], [105], [701], [505]]))
        check("array out of bounds", got.returncode != 0
              and "R006" in got.stderr, got.stderr)

        # Unreachable code warns but still checks.
        path = tmp / "unreachable.machina"
        path.write_text(program([[505], push_int(1), [105], [505]]))
        run(["seal", str(path)])
        result = run(["check", str(path)])
        check("unreachable warning", result.returncode == 0
              and "unreachable" in result.stderr, result.stderr)

        # Ownership: owned strings and arrays have exactly one owner.
        expect_seal_reject(tmp, "dup owned", program([
            [104, 1, 65], [106], [105], [105], [505]]), "E210")
        expect_seal_reject(tmp, "clone copy type", program([
            push_int(1), [108], [105], [105], [505]]), "E211")
        expect_seal_reject(tmp, "use after move", program([
            push_int(2), [601], [402, 0], [401, 0], [105],
            [401, 0], [105], [505]], locals_=1), "E214")
        expect_seal_reject(tmp, "owned leak at halt", program([
            push_int(2), [601], [402, 0], [505]], locals_=1), "E212")
        expect_seal_reject(tmp, "ownership merge disagreement", program([
            push_int(2), [601], [402, 0],
            [103, 1], [502, 7], [404, 0], [501, 9],
            push_int(0), [105], [404, 0], [505]], locals_=1), "E213")
        _, got = seal_and_run(tmp, "clone works", program([
            [104, 2, 104, 105], [108], [704], [105], [704], [105],
            [705], [505]]))
        check("clone prints twice", got is not None
              and got.stdout == "hihi\n", got.stdout if got else "no run")
        _, got = seal_and_run(tmp, "move into call drops", program([
            push_int(1), [601], [105], [505]]))
        check("pop drops owned", got is not None
              and got.returncode == 0, got.stderr if got else "no run")

        # Allocation budget and stats.
        path = tmp / "clone works.machina"
        got = run(["run", "--max-allocs", "1", str(path)])
        check("alloc budget traps", got.returncode != 0
              and "R011" in got.stderr, got.stderr)
        got = run(["run", "--stats", str(path)])
        check("stats reported", got.returncode == 0
              and "2 allocations" in got.stderr, got.stderr)

        # Pack strips dead functions; the packed program still runs.
        dead = tmp / "dead.machina"
        dead.write_text(
            "1001 3 1 2 0 0 0 0 0\n\n"
            "2001 1 0 0 0 1 4\n"
            "  101 0 7\n  701\n  705\n  505\n2999\n\n"
            "2001 2 0 0 0 0 3\n"
            "  101 0 99\n  105\n  504\n2999\n")
        run(["seal", str(dead)])
        dead_packed = tmp / "dead.machbin"
        result = run(["pack", str(dead), str(dead_packed)])
        check("pack strips dead function", result.returncode == 0
              and "1 of 2 functions" in result.stdout, result.stdout)
        got = run(["run", str(dead_packed)])
        check("stripped packed runs", got.stdout == "7\n", got.stdout)

        # String building and records.
        _, got = seal_and_run(tmp, "concat", program([
            [104, 3, 66, 105, 103], [104, 3, 121, 97, 110], [607],
            [704], [105], [705], [505]]))
        check("string concat", got is not None
              and got.stdout == "Bigyan\n", got.stdout if got else "no run")
        _, got = seal_and_run(tmp, "int to string", program([
            push_int(-42), [609], [704], [105], [705], [505]]))
        check("int to string", got is not None
              and got.stdout == "-42\n", got.stdout if got else "no run")

        def shaped(body, shape_line="3001 1 2 4 1", locals_=1):
            header = [2001, 1, 0, locals_, 0, 1, len(body)]
            lines = ["1001 3 1 1 1 0 0 0 0", "", shape_line, "",
                     " ".join(map(str, header))]
            lines += ["  " + " ".join(map(str, ins)) for ins in body]
            lines.append("2999")
            return "\n".join(lines) + "\n"

        _, got = seal_and_run(tmp, "record split", shaped([
            [104, 2, 104, 105], push_int(7), [620, 1], [402, 0],
            [401, 0], [621, 1], [701], [705], [402, 0],
            [401, 0], [623], [105], [704], [105], [705], [505]]))
        check("record get and split", got is not None
              and got.stdout == "7\nhi\n", got.stdout if got else "no run")
        expect_seal_reject(tmp, "record get owned field", shaped([
            [104, 1, 65], push_int(1), [620, 1], [621, 0],
            [105], [105], [505]]), "E226")
        expect_seal_reject(tmp, "record field type mismatch", shaped([
            push_int(1), push_int(2), [620, 1], [105], [505]]), "E223")
        expect_seal_reject(tmp, "record leak", shaped([
            [104, 1, 65], push_int(1), [620, 1], [402, 0], [505]]),
            "E212")
        expect_seal_reject(tmp, "dup record", shaped([
            [104, 1, 65], push_int(1), [620, 1], [106],
            [105], [105], [505]]), "E210")
        _, got = seal_and_run(tmp, "record clone set", shaped([
            [104, 1, 65], push_int(1), [620, 1], [108],
            push_int(9), [622, 1], [621, 1], [701], [705],
            [402, 0], [105], [404, 0], [505]]))
        check("record clone and set", got is not None
              and got.stdout == "9\n", got.stdout if got else "no run")

        # Builder: one allocation builds what concat builds in many.
        builder_body = [push_int(1024), [610], push_int(0), [402, 1]]
        builder_body += [
            [401, 1], push_int(1000), [303], [502, 16],
            [104, 1, 120], [611], [105],
            [401, 1], push_int(1), [201], [402, 1], [501, 4],
            [614], [605], [107], [105], [701], [705], [505]]
        _, got = seal_and_run(tmp, "builder loop",
                              program(builder_body, locals_=2))
        check("builder builds 1000 chars", got is not None
              and got.stdout == "1000\n", got.stdout if got else "no run")
        got = run(["run", "--stats", str(tmp / "builder loop.machina")])
        check("builder reuses capacity", "allocations" in got.stderr
              and int(got.stderr.split("steps, ")[1].split(" ")[0]) < 1100,
              got.stderr)

        # Input and files behind effect grants.
        got = subprocess.run(
            [str(BIN), "run", "--allow-effects", "3",
             str(ROOT / "examples" / "echo.machina")],
            input="hello machina\n", capture_output=True, text=True)
        check("echo example with input grant",
              got.stdout == "hello machina\n", got.stdout + got.stderr)
        got = subprocess.run(
            [str(BIN), "run", str(ROOT / "examples" / "echo.machina")],
            input="hello\n", capture_output=True, text=True)
        check("input refused without grant",
              got.returncode != 0 and "E200" in got.stderr, got.stderr)
        sandbox = tmp / "sandbox"
        sandbox.mkdir()
        got = run(["run", "--allow-effects", "17", "--allow-dir",
                   str(sandbox), str(ROOT / "examples" / "files.machina")])
        check("files example roundtrip",
              got.stdout == "written by numbers\n"
              and (sandbox / "note.txt").read_text()
              == "written by numbers", got.stdout + got.stderr)
        got = run(["run", str(ROOT / "examples" / "files.machina")])
        check("files refused without grant",
              got.returncode != 0 and "E200" in got.stderr, got.stderr)

        def file_program(path_cps):
            return program([
                [104, len(path_cps)] + path_cps, push_int(1), [710],
                [703], [705], [713], [105], [505]], effects=17)

        path = tmp / "escape.machina"
        path.write_text(file_program([46, 46, 47, 101, 118, 105, 108]))
        run(["seal", str(path)])
        got = run(["run", "--allow-effects", "17", "--allow-dir",
                   str(sandbox), str(path)])
        check("path escape refused", got.stdout == "false\n"
              and not (tmp / "evil").exists(), got.stdout + got.stderr)
        path.write_text(file_program([47, 116, 109, 112, 47, 120]))
        run(["seal", str(path)])
        got = run(["run", "--allow-effects", "17", "--allow-dir",
                   str(sandbox), str(path)])
        check("absolute path refused", got.stdout == "false\n",
              got.stdout + got.stderr)
        # A dangling symlink inside the sandbox pointing out
        # of it: writing through it would create the target
        # outside, so it refuses and creates nothing.
        try:
            (sandbox / "dangle").symlink_to(tmp / "dangle-target")
            have_dangle = True
        except OSError:
            have_dangle = False
        if have_dangle:
            path.write_text(file_program(
                [ord(ch) for ch in "dangle"]))
            run(["seal", str(path)])
            got = run(["run", "--allow-effects", "17",
                       "--allow-dir", str(sandbox), str(path)])
            check("dangling symlink escape refused",
                  got.stdout == "false\n"
                  and not (tmp / "dangle-target").exists(),
                  got.stdout + got.stderr)
        expect_seal_reject(tmp, "pop linear file", program([
            [104, 1, 120], push_int(1), [710], [105], [105], [505]],
            effects=17), "E228")
        expect_seal_reject(tmp, "clone linear file", program([
            [104, 1, 120], push_int(1), [710], [105], [108],
            [713], [105], [713], [105], [505]], effects=17), "E229")
        expect_seal_reject(tmp, "file op without declared effect",
                           program([[104, 1, 120], push_int(1), [710],
                                    [105], [713], [105], [505]],
                                   effects=1), "E120")
        path = tmp / "readint.machina"
        path.write_text(program([
            [709], [703], [705], [701], [705], [505]], effects=3))
        run(["seal", str(path)])
        got = subprocess.run(
            [str(BIN), "run", "--allow-effects", "3", str(path)],
            input="42\n", capture_output=True, text=True)
        check("read int", got.stdout == "true\n42\n",
              got.stdout + got.stderr)

        # Maps and richer arrays.
        _, got = seal_and_run(tmp, "map replace remove miss", program([
            push_int(4), [630], [402, 0],
            [401, 0], [104, 1, 97], push_int(1), [631], [703], [705],
            [105], [402, 0],
            [401, 0], [104, 1, 97], push_int(9), [631], [703], [705],
            [105], [402, 0],
            [401, 0], [104, 1, 98], [632], [703], [705], [105],
            [105], [402, 0],
            [401, 0], [104, 1, 97], [633], [703], [705], [105],
            [402, 0],
            [401, 0], [634], [701], [705], [402, 0], [404, 0],
            [505]], locals_=1))
        check("map replace remove miss", got is not None
              and got.stdout == "false\ntrue\nfalse\ntrue\n0\n",
              got.stdout if got else "no run")
        body = [push_int(0), [601]]
        for v in (5, 3, 8, 1):
            body += [push_int(v), [615]]
        body += [[617], push_int(0), [602], [701], [705],
                 [616], [703], [705], [701], [705], [105], [505]]
        _, got = seal_and_run(tmp, "array push sort pop", program(body))
        check("array push sort pop", got is not None
              and got.stdout == "1\ntrue\n8\n", got.stdout if got else "no")
        _, got = seal_and_run(tmp, "float array", program([
            push_int(0), [640],
            [102, 0, 15, 1], [644],
            [102, 0, 25, 1], [644],
            push_int(0), [641], [702], [705],
            push_int(1), [641], [702], [705],
            [105], [505]]))
        check("float array push get", got is not None
              and got.stdout == "1.5\n2.5\n", got.stdout if got else "no")
        expect_seal_reject(tmp, "map put wrong types", program([
            push_int(4), [630], push_int(1), push_int(2), [631],
            [105], [105], [505]]), "E238")

        # Refinement and contracts.
        expect_seal_reject(tmp, "literal outside refined range", program([
            push_int(150), [813, 0, 0, 0, 100], [701], [505]]), "E253")
        expect_seal_reject(tmp, "folded value outside refined range",
                           program([
            push_int(60), push_int(60), [201], [813, 0, 0, 0, 100],
            [701], [505]]), "E253")
        expect_seal_reject(tmp, "provably false assert", program([
            push_int(1), push_int(2), [305], [810], [505]]), "E252")
        _, got = seal_and_run(tmp, "proven assert and refine", program([
            push_int(42), [813, 0, 0, 0, 100],
            push_int(42), [301], [810],
            push_int(7), [814, 0, 0, 0, 100], [703], [705],
            [701], [705], [505]]))
        check("proven assert and refine", got is not None
              and got.stdout == "true\n7\n", got.stdout if got else "no")
        _, got = seal_and_run(tmp, "runtime refine trap", program([
            [706], [706], [202], push_int(5), [201],
            [813, 0, 0, 0, 0], [701], [505]], effects=5))
        check("runtime refine trap", got is not None
              and got.returncode != 0 and "R023" in got.stderr,
              got.stderr if got else "no run")
        _, got = seal_and_run(tmp, "runtime require trap", program([
            [706], [706], [202], push_int(0), [305], [811], [505]],
            effects=5))
        check("runtime require trap", got is not None
              and got.returncode != 0 and "R021" in got.stderr,
              got.stderr if got else "no run")

        # Native ARM64 assembly, no C. Assembles for macOS ARM64
        # when clang is present; running it needs a Mac.
        asm_path = tmp / "fib.s"
        got = run(["emit-asm",
                   str(ROOT / "examples" / "fib.machina"),
                   str(asm_path)])
        asm_text = asm_path.read_text() if asm_path.exists() else ""
        check("emit-asm fib", got.returncode == 0
              and "_main:" in asm_text and "svc #0x80" in asm_text
              and "#include" not in asm_text, got.stderr)
        clang = shutil.which("clang")
        if clang:
            got = subprocess.run(
                [clang, "-target", "arm64-apple-darwin", "-c",
                 str(asm_path), "-o", str(tmp / "fib.o")],
                capture_output=True, text=True)
            check("emit-asm assembles for macOS ARM64",
                  got.returncode == 0, got.stderr)
        linux_asm = tmp / "fib-linux.s"
        got = run(["emit-asm", "--target", "linux-arm64",
                   str(ROOT / "examples" / "fib.machina"),
                   str(linux_asm)])
        linux_text = (linux_asm.read_text()
                      if linux_asm.exists() else "")
        check("emit-asm linux target", got.returncode == 0
              and "_start:" in linux_text
              and "svc #0\n" in linux_text, got.stderr)
        if clang:
            got = subprocess.run(
                [clang, "-target", "aarch64-linux-gnu", "-c",
                 str(linux_asm), "-o", str(tmp / "fib-linux.o")],
                capture_output=True, text=True)
            check("emit-asm assembles for Linux ARM64",
                  got.returncode == 0, got.stderr)
        got = run(["emit-asm",
                   str(ROOT / "examples" / "maps.machina"),
                   str(tmp / "maps.s")])
        check("emit-asm refuses unsupported by name",
              got.returncode != 0 and "E300" in got.stderr
              and "MAP_NEW" in got.stderr, got.stderr)

        # Direct numeric machine code: emit-bin writes a complete
        # ELF64 AArch64 executable. No assembly letters, no
        # assembler, no linker. Native run is not verified here:
        # no qemu-aarch64 on this machine. What is verified: ELF
        # structure, branch and ADR targets landing where they
        # must, and instruction words matching clang's assembler
        # word for word for every form the encoder emits.
        import struct as _struct
        bin_words = set()
        for name in ("hello", "fib", "loop", "contracts", "squares",
                     "records", "maps"):
            out_bin = tmp / f"{name}.bin"
            got = run(["emit-bin",
                       str(ROOT / "examples" / f"{name}.machina"),
                       str(out_bin)])
            data = out_bin.read_bytes() if out_bin.exists() else b""
            ok = got.returncode == 0 and len(data) > 120
            if ok:
                ok = data[:4] == b"\x7fELF" and data[4] == 2 \
                    and data[5] == 1
                machine = _struct.unpack_from("<H", data, 18)[0]
                entry = _struct.unpack_from("<Q", data, 24)[0]
                phoff = _struct.unpack_from("<Q", data, 32)[0]
                p_type, p_flags = _struct.unpack_from(
                    "<II", data, phoff)
                p_offset, p_vaddr = _struct.unpack_from(
                    "<QQ", data, phoff + 8)
                p_filesz = _struct.unpack_from(
                    "<Q", data, phoff + 32)[0]
                ok = ok and machine == 183 and p_type == 1 \
                    and p_flags == 5 \
                    and p_vaddr <= entry < p_vaddr + p_filesz \
                    and p_filesz == len(data) \
                    and entry - p_vaddr + p_offset == 120
                code = data[120:]
                for i in range(0, len(code) - 3, 4):
                    bin_words.add(
                        _struct.unpack_from("<I", code, i)[0])
            check(f"emit-bin {name} ELF structure", ok,
                  got.stderr)
        # Entry zeroes the call depth counter (movz x24, #0),
        # then branch-links into the code, landing on the depth
        # check and then a function prologue (stp x29, x30,
        # [sp, #-16]!). Fib is scalar, so its entry calls the
        # function directly; heap programs call the allocator
        # init first.
        hello_data = (tmp / "fib.bin").read_bytes()
        first = _struct.unpack_from("<I", hello_data, 120)[0]
        bl_word = _struct.unpack_from("<I", hello_data, 124)[0]
        bl_off = bl_word & 0x3FFFFFF
        if bl_off & 0x2000000:
            bl_off -= 0x4000000
        target_at = 124 + bl_off * 4 + 12
        target_word = _struct.unpack_from(
            "<I", hello_data, target_at)[0] \
            if 0 <= target_at < len(hello_data) - 3 else 0
        check("emit-bin entry branches to a prologue",
              first == 0xD2800018
              and (bl_word & 0xFC000000) == 0x94000000
              and target_word == 0xA9BF7BFD,
              f"first={first:08x} target={target_word:08x}")
        # An ADR in hello must point at the greeting bytes.
        hello_data = (tmp / "hello.bin").read_bytes()
        adr_ok = False
        for i in range(120, len(hello_data) - 3, 4):
            w = _struct.unpack_from("<I", hello_data, i)[0]
            if (w & 0x9F000000) == 0x10000000:
                imm = (((w >> 5) & 0x7FFFF) << 2) | ((w >> 29) & 3)
                if imm & 0x100000:
                    imm -= 0x200000
                at = i + imm
                if hello_data[at:at + 18] == b"Hello from Machina":
                    adr_ok = True
        check("emit-bin ADR points at string data", adr_ok)
        # A crafted program covering the remaining encoder forms.
        cover = program([
            push_int(5), [402, 0], [404, 0],
            push_int(4660), [106], [201], [701], [705],
            push_int(305419896), [105],
            [102, 0, 35, 1], [102, 0, 15, 1], [201], [802],
            [701], [705],
            [102, 0, 35, 1], [102, 0, 15, 1], [202], [802],
            [701], [705],
            [102, 0, 35, 1], [102, 0, 2, 0], [203], [802],
            [701], [705],
            [102, 0, 35, 1], [102, 0, 2, 0], [204], [802],
            [701], [705],
            [102, 0, 35, 1], [206], [802], [701], [705],
            push_int(7), [801], [802], [701], [705],
            [103, 1], [103, 0], [307], [309], [703], [705],
            [103, 1], [103, 0], [308], [703], [705],
            push_int(17), push_int(5), [204], [701], [705],
            push_int(17), push_int(5), [205], [701], [705],
            push_int(7), [206], [701], [705],
            push_int(3), push_int(4), [203], [701], [705],
            push_int(10), push_int(3), [202], [701], [705],
            push_int(42), [813, 0, 0, 0, 100], [701], [705],
            push_int(42), [814, 0, 0, 0, 100], [703], [105], [705],
            [103, 1], [810],
            [104, 2, 72, 105], [704], [105], [705],
            push_int(1), push_int(2), [107], [202], [701], [705],
            push_int(1), push_int(2), [301], [703], [705],
            push_int(1), push_int(2), [302], [703], [705],
            push_int(1), push_int(2), [304], [703], [705],
            push_int(1), push_int(2), [305], [703], [705],
            push_int(1), push_int(2), [306], [703], [705],
            [102, 0, 35, 1], [102, 0, 15, 1], [303], [703], [705],
            [102, 0, 35, 1], [102, 0, 15, 1], [301], [703], [705],
            [505],
        ], locals_=1)
        cover_path = tmp / "cover.machina"
        cover_path.write_text(cover)
        sealed = run(["seal", str(cover_path)])
        got = run(["emit-bin", str(cover_path),
                   str(tmp / "cover.bin")])
        cover_data = (tmp / "cover.bin").read_bytes() \
            if (tmp / "cover.bin").exists() else b""
        for i in range(120, len(cover_data) - 3, 4):
            bin_words.add(_struct.unpack_from(
                "<I", cover_data, i)[0])
        check("emit-bin coverage program",
              sealed.returncode == 0 and got.returncode == 0,
              sealed.stderr + got.stderr)
        if clang:
            # Every instruction form the encoder emits, assembled
            # by clang. Each word must appear verbatim in some
            # emitted binary above. Branch and ADR forms carry
            # offsets, so they are verified by decoding instead.
            snippet = [
                "movz x9, #4660", "movk x9, #4660, lsl #16",
                "mov x2, x1", "mov x0, #0", "mov x1, #4",
                "mov x8, #64", "mov x8, #93", "svc #0", "ret",
                "stp x29, x30, [sp, #-16]!",
                "stp x19, x20, [sp, #-16]!",
                "ldp x21, x22, [sp], #16",
                "ldp x29, x30, [sp], #16",
                "add x20, x20, #1", "sub x20, x20, #1",
                "sub sp, sp, #48", "add x1, sp, #47",
                "cmp x0, #0", "cmp x11, x10",
                "adds x11, x11, x10", "subs x11, x11, x10",
                "and x11, x11, x10", "orr x11, x11, x10",
                "and x11, x11, #1", "eor x10, x10, #1",
                "ldr x10, [x19, x9, lsl #3]",
                "str x10, [x19, x9, lsl #3]",
                "ldr x9, [x21, #0]", "str x9, [x21, #0]",
                "str xzr, [x21, #0]",
                "mul x12, x11, x10", "smulh x13, x11, x10",
                "asr x14, x12, #63", "sdiv x11, x11, x10",
                "udiv x5, x0, x4", "msub x6, x5, x4, x0",
                "neg x10, x10", "cset x11, lt", "cset x13, ge",
                "cset x14, le", "strb w6, [x1]",
                # Heap runtime forms, from hello with its heap
                # string: allocator state in x22, mmap, free list.
                "ldr x1, [x22, #24]", "str x1, [x22, #24]",
                "ldrb w4, [x1, x3]", "strb w4, [x0, x3]",
                "add x9, x9, #15", "lsr x9, x9, #4",
                "lsl x9, x9, #4", "and x2, x2, #63",
                "mov x4, #-1", "mov x8, #222",
                "cmp x12, #4095", "add x12, x0, #4095",
                "sub x1, x0, #16", "ldr x3, [x1]",
                "str x2, [x1, #8]", "mov x2, #3", "mov x3, #34",
                "strb wzr, [x2]", "ldr x2, [x0, #16]",
                # Record and map forms: keyed hash, slot search,
                # shape metadata walk, getrandom seed.
                "eor x0, x0, x3", "mul x0, x0, x4",
                "and x0, x0, x2", "ldrb w5, [x2, x3]",
                "mov x8, #278", "mov x3, sp",
                "cmp x10, #256", "ldr x2, [x0, #16]",
                "str x11, [x0, #32]", "cmp x3, #1",
                "lsl x2, x1, #4", "lsr x1, x0, #33",
                "fmov d0, x11", "fmov x11, d0",
                "fadd d0, d0, d1", "fsub d0, d0, d1",
                "fmul d0, d0, d1", "fdiv d0, d0, d1",
                "fneg d0, d0", "scvtf d0, x10", "fcvtzs x10, d0",
            ]
            asm = tmp / "enc-check.s"
            asm.write_text(".text\n.globl _start\n_start:\n"
                           + "\n".join(snippet) + "\n")
            got = subprocess.run(
                [clang, "-target", "aarch64-linux-gnu", "-c",
                 str(asm), "-o", str(tmp / "enc-check.o")],
                capture_output=True, text=True)
            words = []
            if got.returncode == 0:
                obj = (tmp / "enc-check.o").read_bytes()
                shoff = _struct.unpack_from("<Q", obj, 40)[0]
                shentsize, shnum, shstrndx = \
                    _struct.unpack_from("<HHH", obj, 58)
                secs = []
                for i in range(shnum):
                    off = shoff + i * shentsize
                    name = _struct.unpack_from("<I", obj, off)[0]
                    offset, size = _struct.unpack_from(
                        "<QQ", obj, off + 24)
                    secs.append((name, offset, size))
                str_off = secs[shstrndx][1]
                for name, offset, size in secs:
                    end = obj.index(b"\0", str_off + name)
                    if obj[str_off + name:end] == b".text":
                        words = list(_struct.unpack_from(
                            f"<{size // 4}I", obj, offset))
            missing = [s for s, w in zip(snippet, words)
                       if w not in bin_words]
            check("emit-bin words match clang assembler",
                  got.returncode == 0 and len(words) == len(snippet)
                  and not missing,
                  f"missing {missing} {got.stderr}")
        got = run(["emit-bin", str(ROOT / "examples" / "types.machina"),
                   str(tmp / "types.bin")])
        types_data = (tmp / "types.bin").read_bytes() \
            if (tmp / "types.bin").exists() else b""
        check("emit-bin types with PRINT_FLOAT",
              got.returncode == 0 and types_data[:4] == b"\x7fELF",
              got.stderr)
        # PE32+ for Windows x64, written by Machina: hand-written
        # headers, sections, and a kernel32 import table. Native
        # run is not verified here (no Windows, no wine); what is
        # verified is the full PE structure, import names, entry
        # and RIP-relative targets decoded from the bytes, and
        # instruction encodings against clang's assembler.
        win_texts = []
        win_ok_all = True
        for name in ("hello", "fib", "loop", "contracts",
                     "squares", "records", "maps"):
            out_exe = tmp / f"{name}.exe"
            got = run(["emit-bin", "--target", "windows-x64",
                       str(ROOT / "examples" / f"{name}.machina"),
                       str(out_exe)])
            data = out_exe.read_bytes() if out_exe.exists() else b""
            ok = got.returncode == 0 and len(data) >= 2048
            if ok:
                pe = _struct.unpack_from("<I", data, 0x3C)[0]
                machine, nsect = _struct.unpack_from(
                    "<HH", data, pe + 4)
                opt_size = _struct.unpack_from(
                    "<H", data, pe + 20)[0]
                opt = pe + 24
                magic = _struct.unpack_from("<H", data, opt)[0]
                entry_rva = _struct.unpack_from(
                    "<I", data, opt + 16)[0]
                image_base = _struct.unpack_from(
                    "<Q", data, opt + 24)[0]
                sect_align, file_align = _struct.unpack_from(
                    "<II", data, opt + 32)
                size_image = _struct.unpack_from(
                    "<I", data, opt + 56)[0]
                subsystem, dll_chars = _struct.unpack_from(
                    "<HH", data, opt + 68)
                imp_rva, imp_size = _struct.unpack_from(
                    "<II", data, opt + 112 + 8)
                reloc_rva, reloc_size = _struct.unpack_from(
                    "<II", data, opt + 112 + 40)
                sects = []
                for i in range(nsect):
                    s = opt + opt_size + i * 40
                    sname = data[s:s + 8].split(b"\0")[0]
                    vsize, rva, raw_size, raw_off = \
                        _struct.unpack_from("<IIII", data, s + 8)
                    chars = _struct.unpack_from(
                        "<I", data, s + 36)[0]
                    sects.append((sname, vsize, rva, raw_size,
                                  raw_off, chars))

                def rva_off(rva):
                    for _, vsize, srva, raw_size, raw_off, _ in sects:
                        if srva <= rva < srva + max(vsize, raw_size):
                            return raw_off + (rva - srva)
                    return None

                def cstr_at(rva):
                    off = rva_off(rva)
                    if off is None:
                        return None
                    end = data.index(b"\0", off)
                    return data[off:end].decode()

                text = sects[0] if sects else None
                ok = data[:2] == b"MZ" \
                    and data[pe:pe + 4] == b"PE\0\0" \
                    and machine == 0x8664 and nsect == 3 \
                    and opt_size == 240 and magic == 0x20B \
                    and image_base == 0x140000000 \
                    and sect_align == 0x1000 \
                    and file_align == 0x200 \
                    and subsystem == 3 \
                    and dll_chars & 0x40 and dll_chars & 0x100 \
                    and [s[0] for s in sects] == \
                        [b".text", b".rdata", b".reloc"] \
                    and text is not None \
                    and text[2] <= entry_rva < text[2] + text[1] \
                    and text[5] & 0x20000000 \
                    and not text[5] & 0x80000000 \
                    and size_image == sects[2][2] + 0x1000 \
                    and len(data) == sects[2][4] + 0x200
                if ok:
                    win_texts.append(
                        data[text[4]:text[4] + text[1]])
                    # Import directory: kernel32 descriptor, plus
                    # a bcrypt descriptor for map programs, then
                    # the null descriptor.
                    doff = rva_off(imp_rva)
                    ilt_rva, _, _, dll_rva, iat_rva = \
                        _struct.unpack_from("<IIIII", data, doff)
                    names = []
                    iat_slots = []
                    for i in range(5):
                        ilt_entry = _struct.unpack_from(
                            "<Q", data,
                            rva_off(ilt_rva) + i * 8)[0]
                        iat_entry = _struct.unpack_from(
                            "<Q", data,
                            rva_off(iat_rva) + i * 8)[0]
                        names.append(cstr_at(ilt_entry + 2))
                        iat_slots.append(iat_rva + i * 8)
                        ok = ok and ilt_entry == iat_entry \
                            and not ilt_entry >> 63
                    ok = ok and cstr_at(dll_rva) == "kernel32.dll" \
                        and names == ["GetStdHandle", "WriteFile",
                                      "ExitProcess",
                                      "VirtualAlloc",
                                      "VirtualFree"]
                    if name == "maps":
                        b_ilt, _, _, b_dll, b_iat = \
                            _struct.unpack_from(
                                "<IIIII", data, doff + 20)
                        b_ilt_entry = _struct.unpack_from(
                            "<Q", data, rva_off(b_ilt))[0]
                        b_iat_entry = _struct.unpack_from(
                            "<Q", data, rva_off(b_iat))[0]
                        iat_slots.append(b_iat)
                        ok = ok and imp_size == 60 \
                            and cstr_at(b_dll) == "bcrypt.dll" \
                            and cstr_at(b_ilt_entry + 2) == \
                                "BCryptGenRandom" \
                            and b_ilt_entry == b_iat_entry \
                            and b_iat == iat_rva + 48 \
                            and data[doff + 40:doff + 60] == \
                                b"\0" * 20
                    else:
                        ok = ok and imp_size == 40 \
                            and data[doff + 20:doff + 40] == \
                                b"\0" * 20
                    # Relocation block: present, zero fixups.
                    roff = rva_off(reloc_rva)
                    page_rva, block_size = _struct.unpack_from(
                        "<II", data, roff)
                    first_entry = _struct.unpack_from(
                        "<H", data, roff + 8)[0]
                    ok = ok and reloc_size == 10 \
                        and block_size == 10 \
                        and page_rva == text[2] \
                        and first_entry == 0
                    # Entry is a call into .text; every call
                    # through the IAT lands on an import slot.
                    code = win_texts[-1]
                    # Entry zeroes the call depth counter
                    # (xor r15, r15), then calls into .text.
                    ok = ok and code[:3] == b"\x4d\x31\xff" \
                        and code[3] == 0xE8
                    call_disp = _struct.unpack_from(
                        "<i", code, 4)[0]
                    ok = ok and 0 <= 8 + call_disp < len(code)
                    iat_calls = 0
                    for i in range(len(code) - 5):
                        if code[i] == 0xFF and code[i + 1] == 0x15:
                            disp = _struct.unpack_from(
                                "<i", code, i + 2)[0]
                            target = text[2] + i + 6 + disp
                            if target in iat_slots:
                                iat_calls += 1
                    ok = ok and iat_calls >= 3
                    if name == "hello":
                        # A RIP-relative lea must point at the
                        # greeting inside .rdata.
                        lea_ok = False
                        for i in range(len(code) - 6):
                            if code[i] == 0x48 \
                                    and code[i + 1] == 0x8D \
                                    and code[i + 2] & 0xC7 == 0x05:
                                disp = _struct.unpack_from(
                                    "<i", code, i + 3)[0]
                                target = text[2] + i + 7 + disp
                                if cstr_at(target) == \
                                        "Hello from Machina":
                                    lea_ok = True
                        ok = ok and lea_ok
            win_ok_all = win_ok_all and ok
            check(f"emit-bin {name} PE32+ structure", ok,
                  got.stderr)
        # The coverage program through the Windows encoder too.
        got = run(["emit-bin", "--target", "windows-x64",
                   str(cover_path), str(tmp / "cover.exe")])
        cover_exe = (tmp / "cover.exe").read_bytes() \
            if (tmp / "cover.exe").exists() else b""
        if len(cover_exe) > 0x200:
            pe = _struct.unpack_from("<I", cover_exe, 0x3C)[0]
            opt = pe + 24
            s = opt + 240
            vsize, rva, raw_size, raw_off = \
                _struct.unpack_from("<IIII", cover_exe, s + 8)
            win_texts.append(cover_exe[raw_off:raw_off + vsize])
        check("emit-bin windows coverage program",
              got.returncode == 0 and win_ok_all, got.stderr)
        if clang:
            # Instruction forms assembled by clang for the Windows
            # target, one at a time; each encoding must appear
            # verbatim in an emitted Windows binary. Relative
            # branches and RIP-relative forms carry offsets, so
            # they are verified by decoding above instead.
            forms = [
                "push rbp", "mov rbp, rsp", "push rbx",
                "push r12", "push r13", "pop r13", "pop rbp",
                "sub rsp, 112", "add rsp, 128", "mov r13, rsp",
                "lea rbx, [rsp+8]", "xor r12, r12",
                "mov rax, 20", "mov rax, 4660",
                "mov rax, 305419896",
                "movabs rcx, -9223372036854775808",
                "mov qword ptr [rbx+r12*8], rax",
                "mov rax, qword ptr [rbx+r12*8]",
                "mov rcx, qword ptr [rbx+r12*8]",
                "add r12, 1", "sub r12, 1", "mov rcx, rax",
                "and rsp, -16", "sub rsp, 32",
                "add rax, rcx", "sub rax, rcx",
                "imul rax, rcx", "cqo", "idiv rcx", "neg rax",
                "cmp rax, rcx", "cmp rax, 0", "cmp rcx, -1",
                "setl al", "movzx eax, al",
                "and rax, rcx", "or rax, rcx", "and rax, 1",
                "xor rax, 1", "test rax, rax",
                "movq xmm0, rax", "movq xmm1, rcx",
                "addsd xmm0, xmm1", "subsd xmm0, xmm1",
                "mulsd xmm0, xmm1", "divsd xmm0, xmm1",
                "movq rax, xmm0", "cvtsi2sd xmm0, rax",
                "cvttsd2si rax, xmm0", "comisd xmm0, xmm1",
                "xor edx, edx", "div r8", "add dl, 48",
                "mov byte ptr [rsi], dl",
                "mov byte ptr [rsi], 45",
                "lea rsi, [rsp+72]", "lea rdx, [rsp+72]",
                "sub rdx, rsi", "mov rcx, rsi",
                "mov r8d, -11", "mov r8d, -12", "mov ecx, r8d",
                "mov qword ptr [rsp+32], 0", "lea r9, [rsp+56]",
                "mov r8, qword ptr [rsp+48]",
                "mov rdx, qword ptr [rsp+40]",
                "mov qword ptr [rsp+40], rcx",
                "movzx eax, byte ptr [rcx+rdx]",
                "setge dl", "movzx edx, dl", "setle al",
                "cmp r9, 0", "xor r9d, r9d", "mov r9d, 1",
                # Heap runtime forms, from hello with its heap
                # string: allocator state in r14, VirtualAlloc.
                "push r14", "pop r14",
                "mov rax, qword ptr [r14+24]",
                "mov qword ptr [r14+24], rax",
                "shl rcx, 4", "shr rcx, 4",
                "lea rax, [rax+16]",
                "movzx eax, byte ptr [rdx+r9]",
                "mov byte ptr [rcx+r9], al",
                "test rdx, 1",
                # Record and map forms: keyed hash, shape walk,
                # BCryptGenRandom seed call arguments.
                "imul rax, r11", "mov rax, qword ptr [r14+32]",
                "xor rax, rdx", "shr rdx, 33", "rdtsc",
                "xor rcx, rcx", "lea rdx, [r14+32]",
                "mov r8, 8", "mov r9, 2", "cmp r8, 256",
                "mov qword ptr [rax+32], rcx",
                "mov r9, qword ptr [rcx+16]",
                "ret",
            ]
            missing = []
            for form in forms:
                asm = tmp / "win-form.s"
                asm.write_text(".intel_syntax noprefix\n.text\n"
                               ".globl f\nf:\n " + form + "\n")
                got = subprocess.run(
                    [clang, "-target", "x86_64-windows-msvc",
                     "-c", str(asm), "-o", str(tmp / "win-form.obj")],
                    capture_output=True, text=True)
                encoded = b""
                if got.returncode == 0:
                    obj = (tmp / "win-form.obj").read_bytes()
                    # COFF: 20 byte header, then section table.
                    for i in range(
                            _struct.unpack_from("<H", obj, 2)[0]):
                        s = 20 + i * 40
                        if obj[s:s + 5] == b".text":
                            raw_size, raw_off = \
                                _struct.unpack_from(
                                    "<II", obj, s + 16)
                            encoded = obj[raw_off:
                                          raw_off + raw_size]
                if not encoded or not any(
                        encoded in text for text in win_texts):
                    missing.append(form)
            check("emit-bin windows encodings match clang",
                  not missing, f"missing {missing}")
        got = run(["emit-bin", "--target", "plan9-x64",
                   str(ROOT / "examples" / "hello.machina"),
                   str(tmp / "hello-plan9.bin")])
        check("emit-bin refuses unknown target by name",
              got.returncode != 0 and "E302" in got.stderr
              and "plan9-x64" in got.stderr, got.stderr)

        # Mach-O for macOS ARM64 with an ad-hoc code signature,
        # all written by Machina: no assembler, no linker, no
        # codesign tool. Native run is not verified here (no Mac);
        # what is verified is the full structure and that every
        # page hash in the CodeDirectory recomputes correctly.
        import hashlib as _hashlib
        mac_words = set()
        for name in ("hello", "fib", "loop", "contracts",
                     "squares", "records", "maps"):
            out_mac = tmp / f"{name}-mac.bin"
            got = run(["emit-bin", "--target", "macos-arm64",
                       str(ROOT / "examples" / f"{name}.machina"),
                       str(out_mac)])
            data = out_mac.read_bytes() if out_mac.exists() else b""
            ok = got.returncode == 0 and len(data) > 16384
            detail = got.stderr
            if ok:
                magic, cputype, subtype, filetype, ncmds, \
                    sizeofcmds, flags = _struct.unpack_from(
                        "<7I", data, 0)
                ok = magic == 0xFEEDFACF \
                    and cputype == 0x0100000C and subtype == 0 \
                    and filetype == 2 and ncmds == 7 \
                    and 32 + sizeofcmds == 376
                cmds = {}
                off = 32
                for _ in range(ncmds):
                    cmd, cmdsize = _struct.unpack_from(
                        "<II", data, off)
                    cmds.setdefault(cmd, []).append(off)
                    off += cmdsize
                ok = ok and off == 376 \
                    and len(cmds.get(0x19, [])) == 2 \
                    and 0xE in cmds and 0x1B in cmds \
                    and 0x32 in cmds and 0x80000028 in cmds \
                    and 0x1D in cmds
                # __TEXT segment and its __text section.
                text_off = cmds[0x19][0]
                segname = data[text_off + 8:text_off + 24]
                vmaddr, vmsize, fileoff, filesize = \
                    _struct.unpack_from("<4Q", data, text_off + 24)
                maxprot, initprot, nsects = _struct.unpack_from(
                    "<3I", data, text_off + 56)
                sect = text_off + 72
                sectname = data[sect:sect + 16]
                sect_addr, sect_size = _struct.unpack_from(
                    "<2Q", data, sect + 32)
                sect_offset = _struct.unpack_from(
                    "<I", data, sect + 48)[0]
                ok = ok and segname.rstrip(b"\0") == b"__TEXT" \
                    and vmaddr == 0x100000000 and fileoff == 0 \
                    and filesize == vmsize \
                    and filesize % 16384 == 0 \
                    and (maxprot, initprot, nsects) == (5, 5, 1) \
                    and sectname.rstrip(b"\0") == b"__text" \
                    and sect_offset == 376 \
                    and sect_addr == vmaddr + sect_offset \
                    and sect_offset + sect_size <= filesize
                # __LINKEDIT holds only the signature.
                link_off = cmds[0x19][1]
                link_name = data[link_off + 8:link_off + 24]
                link_vmaddr, link_vmsize, link_fileoff, \
                    link_filesize = _struct.unpack_from(
                        "<4Q", data, link_off + 24)
                ok = ok and link_name.rstrip(b"\0") == b"__LINKEDIT" \
                    and link_fileoff == filesize \
                    and link_vmaddr == vmaddr + filesize \
                    and link_fileoff + link_filesize == len(data)
                # LC_MAIN entry points into __text.
                main_off = cmds[0x80000028][0]
                entryoff = _struct.unpack_from(
                    "<Q", data, main_off + 8)[0]
                ok = ok and entryoff == sect_offset
                for i in range(sect_offset,
                               sect_offset + sect_size - 3, 4):
                    mac_words.add(_struct.unpack_from(
                        "<I", data, i)[0])
                # LC_CODE_SIGNATURE and the superblob.
                sig_off_cmd = cmds[0x1D][0]
                sig_off, sig_size = _struct.unpack_from(
                    "<2I", data, sig_off_cmd + 8)
                ok = ok and sig_off == link_fileoff \
                    and sig_size == link_filesize \
                    and sig_off + sig_size == len(data)
                super_magic, super_len, super_count, slot_type, \
                    cd_rel = _struct.unpack_from(
                        ">5I", data, sig_off)
                ok = ok and super_magic == 0xFADE0CC0 \
                    and super_len == sig_size and super_count == 1 \
                    and slot_type == 0 and cd_rel == 20
                cd = sig_off + cd_rel
                cd_magic, cd_len, cd_version, cd_flags, \
                    hash_off, ident_off, n_special, n_code, \
                    code_limit = _struct.unpack_from(
                        ">9I", data, cd)
                hash_size, hash_type, platform, page_log2 = \
                    data[cd + 36:cd + 40]
                exec_base, exec_limit, exec_flags = \
                    _struct.unpack_from(">3Q", data, cd + 64)
                ident = data[cd + ident_off:
                             data.index(b"\0", cd + ident_off)]
                ok = ok and cd_magic == 0xFADE0C02 \
                    and cd + cd_len == len(data) \
                    and cd_version == 0x20400 \
                    and cd_flags & 0x2 \
                    and ident == b"machina" \
                    and n_special == 0 \
                    and code_limit == sig_off \
                    and hash_size == 32 and hash_type == 2 \
                    and platform == 0 and page_log2 == 14 \
                    and n_code == code_limit // 16384 \
                    and exec_base == 0 \
                    and exec_limit == filesize \
                    and exec_flags & 0x1
                # Every page hash recomputes from the file bytes.
                for pg in range(n_code):
                    want = data[cd + hash_off + pg * 32:
                                cd + hash_off + (pg + 1) * 32]
                    got_hash = _hashlib.sha256(
                        data[pg * 16384:(pg + 1) * 16384]).digest()
                    ok = ok and want == got_hash
                detail = (f"len={len(data)} sig={sig_off}+{sig_size} "
                          f"code_limit={code_limit} "
                          f"slots={n_code}")
            check(f"emit-bin {name} Mach-O signed structure", ok,
                  detail)
        # macOS syscall forms match clang's assembler too: number
        # in x16, svc #0x80.
        if clang:
            mac_snippet = ["mov x16, #4", "mov x16, #1",
                           "svc #0x80", "mov x16, #197",
                           "mov x3, #4098", "mov x16, #500",
                           "mov x16, #20"]
            asm = tmp / "mac-enc-check.s"
            asm.write_text(".text\n.globl _main\n_main:\n"
                           + "\n".join(mac_snippet) + "\n")
            got = subprocess.run(
                [clang, "-target", "arm64-apple-darwin", "-c",
                 str(asm), "-o", str(tmp / "mac-enc-check.o")],
                capture_output=True, text=True)
            words = []
            if got.returncode == 0:
                obj = (tmp / "mac-enc-check.o").read_bytes()
                ncmds = _struct.unpack_from("<I", obj, 16)[0]
                off = 32
                for _ in range(ncmds):
                    cmd, cmdsize = _struct.unpack_from(
                        "<II", obj, off)
                    if cmd == 0x19:
                        nsects = _struct.unpack_from(
                            "<I", obj, off + 64)[0]
                        for si in range(nsects):
                            sect = off + 72 + si * 80
                            if obj[sect:sect + 16].rstrip(
                                    b"\0") == b"__text":
                                size = _struct.unpack_from(
                                    "<Q", obj, sect + 40)[0]
                                offset = _struct.unpack_from(
                                    "<I", obj, sect + 48)[0]
                                words = list(_struct.unpack_from(
                                    f"<{size // 4}I", obj, offset))
                    off += cmdsize
            missing = [t for t, w in zip(mac_snippet, words)
                       if w not in mac_words]
            check("emit-bin macos syscall words match clang",
                  got.returncode == 0
                  and len(words) == len(mac_snippet)
                  and not missing,
                  f"missing {missing} {got.stderr}")


        # Native heap types: strings, arrays, records, and maps
        # compile to all
        # three emit-bin targets with an allocator in emitted
        # code. Native run is not verified here (no qemu-aarch64,
        # no wine, no Mac); what is verified is emission, format
        # structure, trap messages in the bytes, the new Windows
        # imports, refusals by name for what stays interpreter
        # only, and the interpreter output pinned exactly.
        def push_str(s):
            return [104, len(s)] + [ord(ch) for ch in s]
        heap_body = [
            push_int(2), [610], push_str("hi"), [611], [105],
            push_int(42), [612], push_int(33), [613], [614],
            [704], [705], [105],
            push_str("ab"), push_str("cd"), [607],
            push_int(101), [608],
            [402, 1], [401, 1], [605], [701], [705],
            push_int(0), [606], [701], [705],
            push_str("abcde"), [301], [703], [705],
            push_int(-7), [609], [704], [705], [105],
            push_str("x"), [402, 1], push_str("yy"), [402, 1],
            [401, 1], [704], [705], [105],
            push_int(0), [601], push_int(3), [615],
            push_int(1), [615], push_int(2), [615], [617],
            [402, 0],
            [401, 0], [604], [701], [705],
            push_int(0), [602], [701], [705],
            push_int(0), push_int(9), [603],
            [616], [703], [701], [705], [105],
            push_int(2), [601], push_int(0), push_int(5), [603],
            [108], [402, 0], [105],
            [401, 0], push_int(0), [602], [701], [705], [105],
            push_int(0), [640], [102, 0, 15, 1], [644],
            [102, 0, 25, 1], [644], [643], [701], [705],
            push_int(0), [102, 0, 5, 1], [642],
            [645], [703], [802], [701], [705], [105],
            push_int(1), [640], [108], [402, 3], [105], [404, 3],
            push_str("zz"), [108], [704], [705], [105],
            [704], [705], [105],
            [505],
        ]
        heap_path = tmp / "heap-cover.machina"
        heap_path.write_text(program(heap_body, locals_=4))
        sealed = run(["seal", str(heap_path)])
        got = run(["run", str(heap_path)])
        check("heap coverage interpreter output",
              sealed.returncode == 0
              and got.stdout == "hi42!\n5\n97\ntrue\n-7\nyy\n"
                                "3\n1\ntrue3\n5\n2\ntrue2\n"
                                "zz\nzz\n",
              got.stdout + got.stderr)
        # Iteration 31: only reachable trap messages are
        # emitted. The heap program reaches array, string,
        # builder, and allocation traps, never record or map.
        trap_texts = [b"R005: array length", b"R006: array index",
                      b"R007: string index",
                      b"R011: allocation budget",
                      b"R012: bad codepoint",
                      b"R013: builder capacity",
                      b"R016: allocation failed"]
        trap_absent = [b"R014: record nesting",
                       b"R015: map capacity"]
        for name in ("ownership", "array", "records", "maps"):
            for target, magic in (("linux-arm64", b"\x7fELF"),
                                  ("macos-arm64", None),
                                  ("windows-x64", b"MZ")):
                out = tmp / f"{name}-{target}.bin"
                got = run(["emit-bin", "--target", target,
                           str(ROOT / "examples" / f"{name}.machina"),
                           str(out)])
                data = out.read_bytes() if out.exists() else b""
                ok = got.returncode == 0 and len(data) > 1000
                if magic is not None:
                    ok = ok and data[:len(magic)] == magic
                else:
                    ok = ok and data[:4] == bytes(
                        [0xCF, 0xFA, 0xED, 0xFE])
                check(f"emit-bin heap {name} {target}", ok,
                      got.stderr)
        for target in ("linux-arm64", "macos-arm64", "windows-x64"):
            out = tmp / f"heap-cover-{target}.bin"
            got = run(["emit-bin", "--target", target,
                       str(heap_path), str(out)])
            data = out.read_bytes() if out.exists() else b""
            ok = got.returncode == 0 and all(
                text in data for text in trap_texts) and all(
                text not in data for text in trap_absent)
            if target == "windows-x64":
                ok = ok and b"VirtualAlloc" in data \
                    and b"VirtualFree" in data \
                    and b"kernel32.dll" in data
            check(f"emit-bin heap coverage {target}", ok,
                  got.stderr)
        # Crafted nested program: a record holding a record, a
        # map, and an array. Map growth, replace, remove,
        # tombstone reuse, clone, record set dropping old owned
        # fields, split, store over held, drop local, and pop.
        nested_body = []
        def nput(key, value, show=False):
            nested_body.extend([[401, 2], push_str(key),
                                push_int(value), [631]])
            if show:
                nested_body.extend([[703], [705]])
            else:
                nested_body.append([105])
            nested_body.extend([[105], [402, 2]])
        def nget(key):
            nested_body.extend([[401, 2], push_str(key), [632],
                                [703], [705], [701], [705],
                                [105], [402, 2]])
        nested_body.extend([push_int(2), [630], [402, 2]])
        for i in range(20):
            nput(f"k{i}", i)
        nput("k3", 33, show=True)
        nget("k3")
        nested_body.extend([[401, 2], push_str("k3"), [633],
                            [703], [705], [105], [402, 2]])
        nget("k3")
        nput("k3", 44)
        nget("k3")
        nested_body.extend([[401, 2], [634], [701], [705],
                            [402, 2]])
        nested_body.extend([
            push_int(41), push_str("in"), [620, 1], [401, 2],
            push_int(0), [601], push_int(3), [615],
            push_int(5), [615], push_int(42), [620, 2], [402, 0],
            [401, 0], push_int(43), [622, 3],
            [108], [402, 1], [402, 0],
            [401, 1], [621, 3], [701], [705], [402, 1],
            [401, 0], push_int(0), [630], [622, 1], [402, 0],
            [401, 0], push_int(43), push_str("new"), [620, 1],
            [622, 0], [402, 0],
            [401, 1], [623], [701], [705], [604], [701], [705],
            [105], [634], [701], [705], [105], [623], [704],
            [705], [105], [701], [705],
            push_int(1), push_str("x"), [620, 1], push_int(0),
            [630], push_int(0), [601], push_int(99), [620, 2],
            [402, 0], [404, 0],
            push_int(2), push_str("y"), [620, 1], [105], [505],
        ])
        nested_path = tmp / "nested-cover.machina"
        nested_path.write_text(program(
            nested_body, locals_=3,
            shapes=[(1, [1, 4]), (2, [101, 8, 5, 1])]))
        sealed = run(["seal", str(nested_path)])
        got = run(["run", str(nested_path)])
        check("nested record map interpreter output",
              sealed.returncode == 0
              and got.stdout == "true\ntrue\n33\ntrue\nfalse\n0\n"
                                "true\n44\n20\n43\n43\n2\n20\n"
                                "in\n41\n",
              got.stdout + got.stderr)
        nested_trap_texts = [b"R005: array length",
                             b"R011: allocation budget",
                             b"R014: record nesting",
                             b"R015: map capacity",
                             b"R016: allocation failed"]
        nested_trap_absent = [b"R007: string index",
                              b"R012: bad codepoint",
                              b"R013: builder capacity"]
        for target in ("linux-arm64", "macos-arm64", "windows-x64"):
            out = tmp / f"nested-cover-{target}.bin"
            got = run(["emit-bin", "--target", target,
                       str(nested_path), str(out)])
            data = out.read_bytes() if out.exists() else b""
            ok = got.returncode == 0 and all(
                text in data for text in nested_trap_texts) \
                and all(text not in data
                        for text in nested_trap_absent)
            if target == "windows-x64":
                ok = ok and b"BCryptGenRandom" in data \
                    and b"bcrypt.dll" in data
            check(f"emit-bin nested record map {target}", ok,
                  got.stderr)
        # Types, with PRINT_FLOAT, emits on every target now
        # (iteration 20). Window opcodes are the remaining
        # per-target refusal, covered in the window section.
        for target in ("linux-arm64", "macos-arm64", "windows-x64"):
            out = tmp / f"types-{target}.bin"
            got = run(["emit-bin", "--target", target,
                       str(ROOT / "examples" / "types.machina"),
                       str(out)])
            check(f"emit-bin types {target}",
                  got.returncode == 0 and out.exists(), got.stderr)
        # Native input, files, clock, and random (iteration 16).
        # A crafted program covers every host instruction, a
        # record holding a file dropped by DROP_LOCAL, append
        # mode, and confinement refusals. The interpreter output
        # is pinned exactly. Native emission is verified by
        # format, imports, and syscall words; native run stays
        # unverified here, as everywhere in this suite.
        io_body = []
        io_body += [[706], push_int(0), [306], [703], [705]]
        io_body += [push_int(100), [707], [106], push_int(0),
                    [306], [107], push_int(100), [303], [307],
                    [703], [705]]
        io_body += [[709], [703], [705], [701], [705]]
        io_body += [[708], [703], [705], [704], [705], [105]]
        io_body += [push_str("io.txt"), push_int(1), [710],
                    [703], [705], [402, 0]]
        io_body += [[401, 0], push_str("native io"), [712],
                    [703], [705], [105], [402, 0]]
        io_body += [[401, 0], [620, 1], [402, 1], [404, 1]]
        io_body += [push_str("io.txt"), push_int(0), [710],
                    [703], [705], [402, 0]]
        io_body += [[401, 0], [711], [703], [705], [704], [705],
                    [105], [402, 0]]
        io_body += [[401, 0], [713], [703], [705]]
        io_body += [push_str("io.txt"), push_int(2), [710],
                    [703], [705], [402, 0]]
        io_body += [[401, 0], push_str("!"), [712], [703], [705],
                    [105], [402, 0]]
        io_body += [[401, 0], [713], [703], [705]]
        io_body += [push_str("io.txt"), push_int(0), [710],
                    [703], [705], [402, 0]]
        io_body += [[401, 0], [711], [703], [705], [704], [705],
                    [105], [402, 0]]
        io_body += [[401, 0], [713], [703], [705]]
        for refused, mode in (("../evil", 1), ("/tmp/x", 1),
                              (".", 1), ("nope.txt", 0)):
            io_body += [push_str(refused), push_int(mode), [710],
                        [703], [705], [713], [703], [705]]
        io_body += [[505]]
        io_path = tmp / "io-cover.machina"
        io_path.write_text(program(io_body, locals_=2, effects=31,
                                   shapes=[(1, [7])]))
        sealed = run(["seal", str(io_path)])
        io_sandbox = tmp / "io-sandbox"
        io_sandbox.mkdir()
        got = subprocess.run(
            [str(BIN), "run", "--allow-effects", "31",
             "--allow-dir", str(io_sandbox), str(io_path)],
            input="42\nhello io\n", capture_output=True, text=True)
        check("io coverage interpreter output",
              sealed.returncode == 0
              and got.stdout == "true\ntrue\ntrue\n42\ntrue\n"
                                "hello io\ntrue\ntrue\ntrue\n"
                                "true\nnative io\ntrue\ntrue\n"
                                "true\ntrue\ntrue\ntrue\n"
                                "native io!\ntrue\nfalse\ntrue\n"
                                "false\ntrue\nfalse\ntrue\n"
                                "false\ntrue\n"
              and (io_sandbox / "io.txt").read_text()
                  == "native io!"
              and not (tmp / "evil").exists(),
              got.stdout + got.stderr)
        # Random bound trap, pinned in the interpreter, and the
        # R008 message present in native bytes.
        path = tmp / "random-bound.machina"
        path.write_text(program(
            [push_int(0), [707], [701], [705], [505]], effects=9))
        run(["seal", str(path)])
        got = run(["run", str(path)])
        check("random bound trap",
              got.returncode != 0 and "R008" in got.stderr,
              got.stderr)
        # Echo, files, and effects emit for every target.
        io_binaries = {}
        for name in ("echo", "files", "effects"):
            for target, magic in (("linux-arm64", b"\x7fELF"),
                                  ("macos-arm64", None),
                                  ("windows-x64", b"MZ")):
                out = tmp / f"io-{name}-{target}.bin"
                got = run(["emit-bin", "--target", target,
                           str(ROOT / "examples"
                               / f"{name}.machina"), str(out)])
                data = out.read_bytes() if out.exists() else b""
                io_binaries[(name, target)] = data
                ok = got.returncode == 0 and len(data) > 1000
                if magic is not None:
                    ok = ok and data[:len(magic)] == magic
                else:
                    ok = ok and data[:4] == bytes(
                        [0xCF, 0xFA, 0xED, 0xFE])
                check(f"emit-bin io {name} {target}", ok,
                      got.stderr)
        for target in ("linux-arm64", "macos-arm64",
                       "windows-x64"):
            out = tmp / f"io-cover-{target}.bin"
            got = run(["emit-bin", "--target", target,
                       str(io_path), str(out)])
            data = out.read_bytes() if out.exists() else b""
            io_binaries[("cover", target)] = data
            check(f"emit-bin io coverage {target}",
                  got.returncode == 0
                  and b"R008: RANDOM_INT bound" in data,
                  got.stderr)
        # Confinement is in the emitted ARM64 code: the openat
        # syscall number word, plus read, write, and close.
        def arm_word(w):
            return _struct.pack("<I", w)
        linux_files = io_binaries[("files", "linux-arm64")]
        mac_files = io_binaries[("files", "macos-arm64")]
        check("linux files binary walks with openat",
              arm_word(0xD2800708) in linux_files
              and arm_word(0xD28007E8) in linux_files
              and arm_word(0xD2800808) in linux_files
              and arm_word(0xD2800728) in linux_files)
        check("macos files binary walks with openat",
              arm_word(0xD28039F0) in mac_files
              and arm_word(0xD2800070) in mac_files
              and arm_word(0xD2800090) in mac_files
              and arm_word(0xD28000D0) in mac_files)
        # Windows imports grow only with the features used.
        def pe_imports(data):
            pe = _struct.unpack_from("<I", data, 0x3C)[0]
            opt = pe + 24
            imp_rva = _struct.unpack_from(
                "<I", data, opt + 112 + 8)[0]
            sections = []
            for i in range(3):
                s = opt + 240 + i * 40
                vsize, rva, raw_size, raw_off = \
                    _struct.unpack_from("<IIII", data, s + 8)
                sections.append((rva, raw_size, raw_off))
            def to_off(rva):
                for base, raw_size, raw_off in sections:
                    if base <= rva < base + raw_size:
                        return raw_off + (rva - base)
                return None
            def cstr(rva):
                off = to_off(rva)
                end = data.index(b"\0", off)
                return data[off:end].decode()
            result = {}
            desc = to_off(imp_rva)
            while True:
                ilt, _stamp, _fwd, dll_rva, _iat = \
                    _struct.unpack_from("<IIIII", data, desc)
                if ilt == 0 and dll_rva == 0:
                    break
                names = []
                entry = to_off(ilt)
                while True:
                    value = _struct.unpack_from(
                        "<Q", data, entry)[0]
                    if value == 0:
                        break
                    names.append(cstr(value + 2))
                    entry += 8
                result[cstr(dll_rva)] = names
                desc += 20
            return result
        hello_exe = tmp / "io-hello-windows.exe"
        run(["emit-bin", "--target", "windows-x64",
             str(ROOT / "examples" / "hello.machina"),
             str(hello_exe)])
        base_names = ["GetStdHandle", "WriteFile", "ExitProcess",
                      "VirtualAlloc", "VirtualFree"]
        check("windows hello imports stay the base five",
              pe_imports(hello_exe.read_bytes())
              == {"kernel32.dll": base_names})
        echo_imports = pe_imports(
            io_binaries[("echo", "windows-x64")])
        check("windows echo imports ReadFile only",
              echo_imports.get("kernel32.dll")
              == base_names + ["ReadFile"]
              and "bcrypt.dll" not in echo_imports,
              str(echo_imports))
        files_imports = pe_imports(
            io_binaries[("files", "windows-x64")])
        check("windows files imports confinement surface",
              files_imports.get("kernel32.dll")
              == base_names + ["ReadFile", "CloseHandle",
                               "CreateFileW",
                               "GetFinalPathNameByHandleW",
                               "GetCurrentDirectoryW"]
              and "bcrypt.dll" not in files_imports,
              str(files_imports))
        effects_imports = pe_imports(
            io_binaries[("effects", "windows-x64")])
        check("windows effects imports random only",
              effects_imports.get("kernel32.dll")
              == base_names
              and effects_imports.get("bcrypt.dll")
              == ["BCryptGenRandom"],
              str(effects_imports))
        cover_imports = pe_imports(
            io_binaries[("cover", "windows-x64")])
        check("windows io coverage imports full surface",
              cover_imports.get("kernel32.dll")
              == base_names + ["ReadFile", "CloseHandle",
                               "CreateFileW",
                               "GetFinalPathNameByHandleW",
                               "GetCurrentDirectoryW",
                               "GetTickCount64"]
              and cover_imports.get("bcrypt.dll")
              == ["BCryptGenRandom"],
              str(cover_imports))
        # New instruction forms against clang assemblers.
        if clang:
            arm_snippet = [
                "mrs x0, cntvct_el0", "mrs x1, cntfrq_el0",
                "udiv x2, x0, x1", "msub x3, x2, x1, x0",
                "mov x0, #-100", "mov x0, #-2",
                "mov x8, #56", "mov x16, #463",
                "mov x8, #63", "mov x16, #3",
                "ldrb w3, [x0, x1]", "strb w3, [x0, x1]",
                "cmp x3, #10", "and x4, x3, #31",
                "eor x0, x0, x22",
            ]
            asm = tmp / "io-enc-check.s"
            asm.write_text(".text\n.globl _start\n_start:\n"
                           + "\n".join(arm_snippet) + "\n")
            got = subprocess.run(
                [clang, "-target", "aarch64-linux-gnu", "-c",
                 str(asm), "-o", str(tmp / "io-enc-check.o")],
                capture_output=True, text=True)
            words = []
            if got.returncode == 0:
                obj = (tmp / "io-enc-check.o").read_bytes()
                shoff = _struct.unpack_from("<Q", obj, 40)[0]
                shentsize, shnum, shstrndx = \
                    _struct.unpack_from("<HHH", obj, 58)
                secs = []
                for i in range(shnum):
                    off = shoff + i * shentsize
                    name = _struct.unpack_from("<I", obj, off)[0]
                    offset, size = _struct.unpack_from(
                        "<QQ", obj, off + 24)
                    secs.append((name, offset, size))
                str_off = secs[shstrndx][1]
                for name, offset, size in secs:
                    end = obj.index(b"\0", str_off + name)
                    if obj[str_off + name:end] == b".text":
                        words = list(_struct.unpack_from(
                            f"<{size // 4}I", obj, offset))
            io_words = set()
            for key in (("cover", "linux-arm64"),
                        ("cover", "macos-arm64"),
                        ("effects", "macos-arm64"),
                        ("files", "linux-arm64"),
                        ("files", "macos-arm64")):
                data = io_binaries[key]
                for i in range(0, len(data) - 3, 4):
                    io_words.add(_struct.unpack_from(
                        "<I", data, i)[0])
            missing = [t for t, w in zip(arm_snippet, words)
                       if w not in io_words]
            check("emit-bin io ARM64 forms match clang",
                  got.returncode == 0
                  and len(words) == len(arm_snippet)
                  and not missing,
                  f"missing {missing} {got.stderr}")
            win_forms = [
                "movzx r8d, word ptr [rax+rcx*2]",
                "mov word ptr [rcx+rdx*2], r8w",
                "div rcx", "neg rax", "rdtsc",
                "mov rcx, -10", "cmp rcx, -1",
                "mov qword ptr [rsp+40], rax",
                "mov qword ptr [rsp+48], rax",
            ]
            cover_exe = io_binaries[("cover", "windows-x64")]
            pe = _struct.unpack_from("<I", cover_exe, 0x3C)[0]
            s = pe + 24 + 240
            vsize, rva, raw_size, raw_off = \
                _struct.unpack_from("<IIII", cover_exe, s + 8)
            cover_text = cover_exe[raw_off:raw_off + vsize]
            missing = []
            for form in win_forms:
                asm = tmp / "io-win-form.s"
                asm.write_text(".intel_syntax noprefix\n.text\n"
                               ".globl f\nf:\n " + form + "\n")
                got = subprocess.run(
                    [clang, "-target", "x86_64-windows-msvc",
                     "-c", str(asm),
                     "-o", str(tmp / "io-win-form.obj")],
                    capture_output=True, text=True)
                encoded = b""
                if got.returncode == 0:
                    obj = (tmp / "io-win-form.obj").read_bytes()
                    for i in range(
                            _struct.unpack_from("<H", obj, 2)[0]):
                        s2 = 20 + i * 40
                        if obj[s2:s2 + 5] == b".text":
                            raw_size2, raw_off2 = \
                                _struct.unpack_from(
                                    "<II", obj, s2 + 16)
                            encoded = obj[raw_off2:
                                          raw_off2 + raw_size2]
                if not encoded or encoded not in cover_text:
                    missing.append(form)
            check("emit-bin io windows forms match clang",
                  not missing, f"missing {missing}")

        # Bounds and capacity traps, pinned in the interpreter.
        trap_cases = [
            ("array index trap",
             [push_int(1), [601], push_int(5), [602], [105], [105], [505]],
             "R006"),
            ("string index trap",
             [push_str("ab"), push_int(9), [606], [105], [105], [505]], "R007"),
            ("array length trap",
             [push_int(-1), [601], [105], [505]], "R005"),
            ("builder capacity trap",
             [push_int(-1), [610], [105], [505]], "R013"),
            ("bad codepoint trap",
             [push_str("a"), push_int(0xD800), [608], [105], [505]],
             "R012"),
            ("map capacity trap",
             [push_int(-1), [630], [105], [505]], "R015"),
        ]
        for label, body, code in trap_cases:
            path = tmp / (label.replace(" ", "-") + ".machina")
            path.write_text(program(body))
            run(["seal", str(path)])
            got = run(["run", str(path)])
            check(label, got.returncode != 0
                  and code in got.stderr, got.stderr)
            got = run(["emit-bin", str(path),
                       str(tmp / "trap-case.bin")])
            check(label + " emits native",
                  got.returncode == 0, got.stderr)
        # Verify parity: heap, records, maps, files, input, clock,
        # random, and float printing all pass.
        got = run(["verify", str(heap_path)])
        check("verify heap native parity PASS",
              "native parity    PASS" in got.stdout, got.stdout)
        for name in ("records", "maps"):
            got = run(["verify",
                       str(ROOT / "examples" / f"{name}.machina")])
            check(f"verify {name} native parity PASS",
                  "native parity    PASS" in got.stdout, got.stdout)
        for name in ("files", "echo", "effects"):
            got = run(["verify",
                       str(ROOT / "examples" / f"{name}.machina")])
            check(f"verify {name} native parity PASS",
                  "native parity    PASS" in got.stdout, got.stdout)
        got = run(["verify",
                   str(ROOT / "examples" / "types.machina")])
        check("verify types native parity PASS",
              "native parity    PASS" in got.stdout, got.stdout)

        # Guardrails, from Rangular: one verify gate, nearest
        # valid number on a wrong opcode.
        got = run(["verify", str(ROOT / "examples" / "fib.machina")])
        check("verify gate PASS", got.returncode == 0
              and "verify: PASS" in got.stdout
              and "native parity    PASS" in got.stdout, got.stdout)
        got = run(["verify", str(ROOT / "examples" / "echo.machina")])
        check("verify gate echo native parity PASS",
              got.returncode == 0
              and "native parity    PASS" in got.stdout, got.stdout)
        bad = tmp / "bad-op.machina"
        bad.write_text("1001 3 1 1 0 0 0 0 0\n"
                       "2001 1 0 0 1 0 1\n207\n2999\n")
        got = run(["check", str(bad)])
        check("unknown opcode names nearest valid number",
              got.returncode != 0 and "E022" in got.stderr
              and "nearest valid number is 206" in got.stderr,
              got.stderr)
        tampered = tmp / "tampered.machina"
        text = (ROOT / "examples" / "fib.machina").read_text()
        tampered.write_text(text.replace("6765", "6766")
                            if "6765" in text else text + "1\n")
        got = run(["verify", str(tampered)])
        check("verify gate FAIL on tamper", got.returncode != 0
              and "verify: FAIL" in got.stdout, got.stdout)
        # Regression (iteration 24 fuzz): verify on a file that
        # does not even lex must FAIL cleanly, never crash. The
        # load failure path once freed an uninitialized program.
        garbage = tmp / "garbage.machina"
        garbage.write_bytes(b"1001 3 1 1 0 0 0 0 0\n2001 \x12\x00\xff\n")
        got = run(["verify", str(garbage)])
        check("verify gate FAIL on garbage, no crash",
              got.returncode == 1 and "verify: FAIL" in got.stdout,
              f"rc={got.returncode} {got.stdout!r} {got.stderr!r}")

        # Packed form: roundtrip, tamper, non-canonical rejection.
        fib = ROOT / "examples" / "fib.machina"
        packed = tmp / "fib.machbin"
        result = run(["pack", str(fib), str(packed)])
        check("pack succeeds", result.returncode == 0, result.stderr)
        check("packed is smaller", packed.stat().st_size < fib.stat().st_size,
              f"{packed.stat().st_size} vs {fib.stat().st_size}")
        got = run(["run", str(packed)])
        check("packed runs", got.stdout == "6765\n", got.stdout)
        unpacked = tmp / "fib-unpacked.machina"
        run(["unpack", str(packed), str(unpacked)])
        got = run(["run", str(unpacked)])
        check("unpacked runs", got.stdout == "6765\n", got.stdout)
        raw = bytearray(packed.read_bytes())
        raw[-1] ^= 1
        tampered = tmp / "tampered.machbin"
        tampered.write_bytes(bytes(raw))
        result = run(["check", str(tampered)])
        check("packed tamper detected", result.returncode != 0,
              result.stderr)
        noncanonical = tmp / "noncanonical.machbin"
        noncanonical.write_bytes(b"MCH1" + bytes([0x81, 0x00]))
        result = run(["check", str(noncanonical)])
        check("non-canonical packed rejected",
              result.returncode != 0 and "E007" in result.stderr,
              result.stderr)
        truncated = tmp / "truncated.machbin"
        truncated.write_bytes(b"MCH1" + bytes([0x81]))
        result = run(["check", str(truncated)])
        check("truncated packed rejected",
              result.returncode != 0 and "E005" in result.stderr,
              result.stderr)

        # Effect grants: a program declaring the file effect does not
        # run until the person running it grants that effect.
        _, got = seal_and_run(tmp, "needsfile", program([[505]], effects=16))
        check("ungranted effect refused", got.returncode != 0
              and "E200" in got.stderr, got.stderr)
        got = run(["run", "--allow-effects", "31",
                   str(tmp / "needsfile.machina")])
        check("granted effect runs", got.returncode == 0, got.stderr)


        # Graphics framebuffer (iteration 17). Pixel-exact
        # interpreter checks, hostile clipping, clone and blit,
        # PPM bytes, save confinement, grant refusal, checker
        # rejections, and native emission for every target.
        # Native run stays unverified here, as everywhere.
        def gfx_program(body, effects=49, locals_=0):
            return program(body, locals_=locals_, effects=effects)
        gfx_body = []
        gfx_body += [push_int(8), push_int(6), [901], [703], [705]]
        gfx_body += [push_int(0x102030), [902]]
        gfx_body += [push_int(1), push_int(1), push_int(0xFF0000),
                     [903]]
        gfx_body += [push_int(-2), push_int(-2), push_int(5),
                     push_int(4), push_int(0x00FF00), [904]]
        gfx_body += [push_int(0), push_int(5), push_int(7),
                     push_int(0), push_int(0x0000FF), [905]]
        gfx_body += [push_int(6), push_int(4), push_int(2),
                     push_int(0xFFFF00), [906]]
        # Hostile coordinates clip, never corrupt or hang.
        gfx_body += [push_int(10**12), push_int(-(10**12)),
                     push_int(10**12), push_int(10**12),
                     push_int(0xABCDEF), [904]]
        gfx_body += [push_int(-(10**12)), push_int(0),
                     push_int(10**12), push_int(0),
                     push_int(0x123456), [905]]
        gfx_body += [[908], [701], [705], [909], [701], [705]]
        for gx, gy in ((0, 0), (6, 4), (-1, 0), (8, 0)):
            gfx_body += [push_int(gx), push_int(gy), [907],
                         [701], [705]]
        # Clone is independent: clearing it leaves the original.
        gfx_body += [[108], push_int(0xFFFFFF), [902],
                     push_int(6), push_int(4), [907], [701], [705],
                     [105],
                     push_int(6), push_int(4), [907], [701], [705]]
        # Blit a small red sprite onto the corner.
        gfx_body += [push_int(2), push_int(2), [901], [105],
                     push_int(0xFF0000), [902],
                     push_int(0), push_int(4), [911], [105],
                     push_int(0), push_int(5), [907], [701], [705],
                     push_int(1), push_int(4), [907], [701], [705]]
        gfx_body += [push_str("gfx.ppm"), [910], [703], [705],
                     [105]]
        gfx_body += [push_str("../evil.ppm"), [910], [703], [705],
                     [105]]
        gfx_body += [[105], [505]]
        gfx_path = tmp / "gfx-cover.machina"
        gfx_path.write_text(gfx_program(gfx_body))
        sealed = run(["seal", str(gfx_path)])
        gfx_sandbox = tmp / "gfx-sandbox"
        gfx_sandbox.mkdir()
        got = subprocess.run(
            [str(BIN), "run", "--allow-effects", "49",
             "--allow-dir", str(gfx_sandbox), str(gfx_path)],
            capture_output=True, text=True)
        ppm = (gfx_sandbox / "gfx.ppm").read_bytes() \
            if (gfx_sandbox / "gfx.ppm").exists() else b""
        check("graphics coverage interpreter output",
              sealed.returncode == 0
              and got.stdout == "true\n8\n6\n1193046\n16776960\n"
                                "-1\n-1\n16777215\n16776960\n"
                                "16711680\n16711680\n"
                                "true\nfalse\n"
              and ppm[:11] == b"P6\n8 6\n255\n"
              and len(ppm) == 11 + 8 * 6 * 3
              and ppm[11:14] == bytes([0x12, 0x34, 0x56])
              and not (tmp / "evil.ppm").exists(),
              got.stdout + got.stderr)
        got = run(["run", str(gfx_path)])
        check("graphics grant refused without mask",
              got.returncode != 0 and "E200" in got.stderr,
              got.stderr)
        # Refused size: dummy framebuffer, ok false, save false.
        dummy_body = [push_int(0), push_int(10), [901], [703],
                      [705], [908], [701], [705],
                      push_str("dummy.ppm"), [910], [703], [705],
                      [105], [105], [505]]
        dummy_path = tmp / "gfx-dummy.machina"
        dummy_path.write_text(gfx_program(dummy_body))
        run(["seal", str(dummy_path)])
        got = subprocess.run(
            [str(BIN), "run", "--allow-effects", "49",
             "--allow-dir", str(gfx_sandbox), str(dummy_path)],
            capture_output=True, text=True)
        check("graphics refused size dummy",
              got.stdout == "false\n0\nfalse\n"
              and not (gfx_sandbox / "dummy.ppm").exists(),
              got.stdout + got.stderr)
        # Checker rejections for the owned framebuffer.
        expect_seal_reject(
            tmp, "gfx-dup",
            gfx_program([push_int(2), push_int(2), [901], [105],
                         [106], [105], [105], [505]]), "E210")
        expect_seal_reject(
            tmp, "gfx-held",
            gfx_program([push_int(2), push_int(2), [901], [105],
                         [402, 0], [505]], locals_=1), "E212")
        expect_seal_reject(
            tmp, "gfx-double-use",
            gfx_program([push_int(2), push_int(2), [901], [105],
                         [402, 0], [401, 0], [105], [401, 0],
                         [105], [505]], locals_=1), "E214")
        expect_seal_reject(
            tmp, "gfx-new-type",
            gfx_program([[103, 1], push_int(2), [901], [105],
                         [105], [505]]), "E254")
        expect_seal_reject(
            tmp, "gfx-save-needs-file-effect",
            gfx_program([push_int(2), push_int(2), [901], [105],
                         push_str("x.ppm"), [910], [105], [105],
                         [105], [505]], effects=33), "E120")
        expect_seal_reject(
            tmp, "gfx-needs-graphics-effect",
            gfx_program([push_int(2), push_int(2), [901], [105],
                         [105], [505]], effects=17), "E120")
        # Race example and crafted graphics emit for all targets,
        # verify PASS, and explain names graphics in words.
        for name, source in (("race", ROOT / "examples"
                              / "race.machina"),
                             ("gfx-cover", gfx_path)):
            got = run(["verify", str(source)])
            check(f"verify {name} native parity PASS",
                  got.returncode == 0
                  and "native parity    PASS" in got.stdout,
                  got.stdout + got.stderr)
            for target, magic in (("linux-arm64", b"\x7fELF"),
                                  ("macos-arm64", None),
                                  ("windows-x64", b"MZ")):
                out = tmp / f"gfx-{name}-{target}.bin"
                got = run(["emit-bin", "--target", target,
                           str(source), str(out)])
                data = out.read_bytes() if out.exists() else b""
                ok = got.returncode == 0 and len(data) > 1000
                if magic is not None:
                    ok = ok and data[:len(magic)] == magic
                else:
                    ok = ok and data[:4] == bytes(
                        [0xCF, 0xFA, 0xED, 0xFE])
                check(f"emit-bin graphics {name} {target}", ok,
                      got.stderr)
        got = run(["explain", str(ROOT / "examples"
                                  / "race.machina")])
        check("explain race names graphics",
              got.returncode == 0
              and "draw pictures into a framebuffer" in got.stdout
              and "unknown" not in got.stdout, got.stdout[:400])
        race_sandbox = tmp / "race-sandbox"
        race_sandbox.mkdir()
        got = subprocess.run(
            [str(BIN), "run", "--allow-effects", "49",
             "--allow-dir", str(race_sandbox),
             str(ROOT / "examples" / "race.machina")],
            capture_output=True, text=True)
        race_ppm = race_sandbox / "race.ppm"
        check("race example draws and saves",
              got.stdout == "true\n" and race_ppm.exists()
              and race_ppm.stat().st_size
                  == len(b"P6\n960 540\n255\n") + 960 * 540 * 3,
              got.stdout + got.stderr)


        # Window presentation (iterations 18 and 21). The
        # interpreter opens a real window on macOS through AppKit,
        # on Linux through the X11 wire protocol, and on Windows
        # through user32 and gdi32. No display, or any failure,
        # returns a dummy and ok false. Native emit covers all
        # three targets.
        def win_program(body, effects=33, locals_=0, shapes=()):
            return program(body, locals_=locals_, effects=effects,
                           shapes=shapes)
        # Bad size dummy on every platform: present and poll fail,
        # close succeeds, nothing crashes.
        win_body = []
        win_body += [push_str("T"), push_int(10), push_int(10),
                     [912], [703], [705]]
        win_body += [push_int(64), push_int(64), [901], [703],
                     [705], [913], [703], [705], [402, 0]]
        win_body += [[914], [703], [705], [701], [705],
                     [915], [703], [705], [105], [404, 0], [505]]
        win_path = tmp / "win-dummy.machina"
        win_path.write_text(win_program(win_body, locals_=1))
        run(["seal", str(win_path)])
        got = run(["run", "--allow-effects", "33", str(win_path)])
        check("window dummy behavior",
              got.returncode == 0
              and got.stdout == "false\ntrue\nfalse\nfalse\n"
                                "-1\ntrue\n",
              got.stdout + got.stderr)
        # Normal open: real window on macOS, dummy elsewhere.
        open_body = []
        open_body += [push_str("T"), push_int(320), push_int(200),
                      [912], [703], [705]]
        open_body += [push_int(64), push_int(64), [901], [105],
                      [913], [703], [705], [402, 0]]
        open_body += [[914], [703], [705], [701], [705],
                      [915], [703], [705], [105], [404, 0], [505]]
        open_path = tmp / "win-open.machina"
        open_path.write_text(win_program(open_body, locals_=1))
        run(["seal", str(open_path)])
        # Deterministic on Linux: no DISPLAY means dummy, even
        # when the suite itself runs under a desktop session.
        no_display = {k: v for k, v in os.environ.items()
                      if k != "DISPLAY"}
        got = run(["run", "--allow-effects", "33", str(open_path)],
                  env=no_display)
        want_open = ("true\ntrue\nfalse\n-1\ntrue\n"
                     if sys.platform in ("darwin", "win32") else
                     "false\nfalse\nfalse\n-1\ntrue\n")
        check("window open platform behavior",
              got.returncode == 0 and got.stdout == want_open,
              got.stdout + got.stderr)
        # An unsupported DISPLAY host is a dummy, never a guess.
        if sys.platform.startswith("linux"):
            bad_host = dict(no_display)
            bad_host["DISPLAY"] = "somehost:0"
            got = run(["run", "--allow-effects", "33",
                       str(open_path)], env=bad_host)
            check("window unsupported DISPLAY host dummy",
                  got.returncode == 0
                  and got.stdout
                      == "false\nfalse\nfalse\n-1\ntrue\n",
                  got.stdout + got.stderr)
        # Sleep clamps and returns.
        sleep_body = [push_int(-5), [916], push_int(1), [916],
                      [103, 1], [703], [705], [505]]
        sleep_path = tmp / "win-sleep.machina"
        sleep_path.write_text(win_program(sleep_body))
        run(["seal", str(sleep_path)])
        got = run(["run", "--allow-effects", "33", str(sleep_path)])
        check("window sleep clamps",
              got.returncode == 0 and got.stdout == "true\n",
              got.stdout + got.stderr)
        # Checker rejections for the linear window.
        open_ok = [push_str("T"), push_int(320), push_int(200),
                   [912], [105]]
        expect_seal_reject(
            tmp, "win-clone",
            win_program(open_ok + [[108], [105], [105], [105],
                                   [505]]), "E229")
        expect_seal_reject(
            tmp, "win-pop",
            win_program(open_ok + [[105], [105], [505]]), "E228")
        expect_seal_reject(
            tmp, "win-held",
            win_program(open_ok + [[402, 0], [105], [505]],
                        locals_=1), "E212")
        expect_seal_reject(
            tmp, "win-double-close",
            win_program(open_ok + [[402, 0], [401, 0], [915],
                                   [105], [401, 0], [915], [105],
                                   [105], [505]], locals_=1),
            "E214")
        expect_seal_reject(
            tmp, "win-open-type",
            win_program([push_int(1), push_int(320), push_int(200),
                         [912], [105], [105], [505]]), "E260")
        expect_seal_reject(
            tmp, "win-present-type",
            win_program([push_int(64), push_int(64), [901], [105],
                         push_int(64), push_int(64), [901], [105],
                         [913], [105], [105], [105], [505]]),
            "E261")
        expect_seal_reject(
            tmp, "win-poll-type",
            win_program([push_int(1), [914], [105], [105],
                         [505]]), "E262")
        expect_seal_reject(
            tmp, "win-close-type",
            win_program([push_int(1), [915], [105], [505]]),
            "E263")
        expect_seal_reject(
            tmp, "win-sleep-type",
            win_program([[103, 1], [916], [505]]), "E264")
        expect_seal_reject(
            tmp, "win-needs-graphics-effect",
            win_program(open_ok + [[915], [105], [105], [505]],
                        effects=1), "E120")
        expect_seal_reject(
            tmp, "win-record-clone",
            win_program(open_ok + [[620, 1], [108], [105], [105],
                                   [105], [505]],
                        shapes=((1, (11,)),)), "E229")
        expect_seal_reject(
            tmp, "win-record-pop",
            win_program(open_ok + [[620, 1], [105], [105],
                                   [505]],
                        shapes=((1, (11,)),)), "E228")
        # Window demo: verify reports native parity on all four
        # targets, the Mac binary binds only dlopen and dlsym, the
        # Linux binary is a static X11 ELF with no interpreter,
        # the Windows binary imports user32 and gdi32, explain
        # speaks plainly, headless run prints false and exits
        # cleanly. On macOS the demo would animate until ESC, so
        # it is not run there.
        win_demo = ROOT / "examples" / "window.machina"
        got = run(["verify", str(win_demo)])
        check("verify window native parity pass",
              got.returncode == 0 and "verify: PASS" in got.stdout
              and "native parity    PASS" in got.stdout
              and "linux-arm64, macos-arm64, windows-x64, "
                  "and linux-x64" in got.stdout,
              got.stdout + got.stderr)
        win_mac = tmp / "win-mac.bin"
        got = run(["emit-bin", "--target", "macos-arm64",
                   str(win_demo), str(win_mac)])
        check("emit-bin window macos succeeds",
              got.returncode == 0 and win_mac.exists()
              and "window binding for dlopen and dlsym only"
                  in got.stdout,
              got.stdout + got.stderr)
        win_mac2 = tmp / "win-mac2.bin"
        run(["emit-bin", "--target", "macos-arm64",
             str(win_demo), str(win_mac2)])
        check("emit-bin window macos deterministic",
              win_mac.read_bytes() == win_mac2.read_bytes())
        # Parse the window Mach-O: load commands, __DATA
        # protections, GOT section, dyld bind stream decoded by
        # hand, signature page hashes recomputed.
        import hashlib as _hashlib
        img = win_mac.read_bytes()
        magic, cpu, sub, ftype, ncmds, sizeofcmds, flags, _r = \
            _struct.unpack_from("<8I", img, 0)
        cmds = []
        off = 32
        for _i in range(ncmds):
            cmd, size = _struct.unpack_from("<II", img, off)
            cmds.append((cmd, size, off))
            off += size
        segments = {}
        dyld_info = None
        dylib_path = None
        entryoff = None
        sig_off = sig_size = None
        seg_index = {}
        for cmd, size, coff in cmds:
            if cmd == 0x19:
                name = img[coff + 8:coff + 24].split(b"\0")[0]
                seg_index[name] = len(seg_index)
                vmaddr, vmsize, fileoff, filesize = \
                    _struct.unpack_from("<4Q", img, coff + 24)
                maxp, initp, nsects, sflags = \
                    _struct.unpack_from("<4I", img, coff + 56)
                sects = []
                for s in range(nsects):
                    so = coff + 72 + s * 80
                    sects.append((
                        img[so:so + 16].split(b"\0")[0],
                        _struct.unpack_from("<2Q", img, so + 32),
                        _struct.unpack_from("<5I", img, so + 48)))
                segments[name] = (vmaddr, vmsize, fileoff, filesize,
                                  maxp, initp, sects)
            elif cmd == 0x22:
                dyld_info = _struct.unpack_from("<10I", img,
                                                coff + 8)
            elif cmd == 0xC:
                dylib_path = img[coff + 24:coff + size] \
                    .split(b"\0")[0]
            elif cmd == 0x80000028:
                entryoff = _struct.unpack_from("<Q", img,
                                               coff + 8)[0]
            elif cmd == 0x1D:
                sig_off, sig_size = _struct.unpack_from(
                    "<2I", img, coff + 8)
        text = segments.get(b"__TEXT", (0,) * 7)
        data_seg = segments.get(b"__DATA", (0,) * 7)
        linkedit = segments.get(b"__LINKEDIT", (0,) * 7)
        check("window Mach-O load commands",
              magic == 0xFEEDFACF and ncmds == 10
              and sizeofcmds == 680 and off == 712
              and not flags & 1  # MH_NOUNDEFS cleared: bound
              and [c for c, _s, _o in cmds] ==
                  [0x19, 0x19, 0x19, 0x22, 0xC, 0xE, 0x1B, 0x32,
                   0x80000028, 0x1D]
              and dylib_path == b"/usr/lib/libSystem.B.dylib"
              and entryoff == 712
              and text[4] == 5 and text[5] == 5,
              f"ncmds {ncmds} sizeofcmds {sizeofcmds} "
              f"flags {flags:#x} dylib {dylib_path}")
        got_sect = data_seg[6][0] if data_seg[6] else None
        data_sect = data_seg[6][1] if len(data_seg[6]) > 1 else None
        check("window Mach-O DATA segment and GOT",
              data_seg[2] == text[3] and data_seg[3] == 16384
              and data_seg[4] == 3 and data_seg[5] == 3
              and got_sect is not None
              and got_sect[0] == b"__got"
              and got_sect[1][1] == 16
              and got_sect[2][4] == 6
              and data_sect is not None
              and data_sect[0] == b"__data"
              and data_sect[1][1] == 768
              and img[data_seg[2]:data_seg[2] + 16] == b"\0" * 16,
              f"data {data_seg}")
        # Decode the bind opcode stream exactly as dyld would.
        bind_off, bind_size = dyld_info[2], dyld_info[3]
        stream = img[bind_off:bind_off + bind_size]
        bound = []
        ordinal = seg = offset = typ = None
        pos = 0
        done_seen = False
        symbol = None
        while pos < len(stream):
            byte = stream[pos]
            pos += 1
            opcode, imm = byte & 0xF0, byte & 0x0F
            if opcode == 0x00:
                done_seen = True
                break
            elif opcode == 0x10:
                ordinal = imm
            elif opcode == 0x40:
                end = stream.index(b"\0", pos)
                symbol = stream[pos:end].decode()
                pos = end + 1
            elif opcode == 0x50:
                typ = imm
            elif opcode == 0x70:
                seg = imm
                shift = 0
                offset = 0
                while True:
                    b = stream[pos]
                    pos += 1
                    offset |= (b & 0x7F) << shift
                    shift += 7
                    if not b & 0x80:
                        break
            elif opcode == 0x90:
                bound.append((symbol, ordinal, typ, seg, offset))
                offset += 8
            else:
                bound.append(("bad opcode", opcode))
                break
        check("window Mach-O bind stream binds dlopen and dlsym",
              done_seen and pos == len(stream)
              and bound == [("_dlopen", 1, 1,
                             seg_index[b"__DATA"], 0),
                            ("_dlsym", 1, 1,
                             seg_index[b"__DATA"], 8)]
              and dyld_info[0] == 0 and dyld_info[1] == 0
              and dyld_info[4:] == (0, 0, 0, 0, 0, 0)
              and linkedit[2] <= bind_off
              and bind_off + bind_size <= sig_off
              and sig_off + sig_size == len(img),
              f"bound {bound} dyld {dyld_info}")
        # Signature: codeLimit covers bind data, execSegLimit is
        # __TEXT only, every page hash recomputes.
        cd = sig_off + 20
        cd_len = _struct.unpack_from(">I", img, cd + 4)[0]
        hash_off = _struct.unpack_from(">I", img, cd + 16)[0]
        slots = _struct.unpack_from(">I", img, cd + 28)[0]
        code_limit = _struct.unpack_from(">I", img, cd + 32)[0]
        exec_limit = _struct.unpack_from(">Q", img, cd + 72)[0]
        hashes_ok = all(
            _hashlib.sha256(
                img[pg * 16384:min((pg + 1) * 16384,
                                   code_limit)]).digest()
            == img[cd + hash_off + pg * 32:
                   cd + hash_off + (pg + 1) * 32]
            for pg in range(slots))
        check("window Mach-O signature covers bind data",
              code_limit == sig_off and exec_limit == text[3]
              and slots == (code_limit + 16383) // 16384
              and cd_len == hash_off + slots * 32 and hashes_ok,
              f"codeLimit {code_limit} sig {sig_off} "
              f"execLimit {exec_limit} text {text[3]}")
        check("window Mach-O runtime strings present",
              all(s in img for s in (
                  b"/System/Library/Frameworks/AppKit.framework/"
                  b"AppKit",
                  b"/System/Library/Frameworks/CoreGraphics."
                  b"framework/CoreGraphics",
                  b"/usr/lib/libobjc.A.dylib", b"objc_msgSend",
                  b"objc_allocateClassPair", b"drawRect:",
                  b"windowShouldClose:", b"CGImageCreate",
                  b"MachinaWindowView", b"usleep")))
        # Non-window Mac programs keep the exact old shape: seven
        # load commands, no dylib, no DATA, no dyld info.
        fib_mac = tmp / "fib-mac.bin"
        run(["emit-bin", "--target", "macos-arm64",
             str(ROOT / "examples" / "fib.machina"), str(fib_mac)])
        fib = fib_mac.read_bytes()
        f_ncmds, f_sizeof = _struct.unpack_from("<2I", fib, 16)
        f_cmds = []
        foff = 32
        for _i in range(f_ncmds):
            cmd, size = _struct.unpack_from("<II", fib, foff)
            f_cmds.append(cmd)
            foff += size
        check("non-window Mach-O unchanged shape",
              f_ncmds == 7 and f_sizeof == 344 and foff == 376
              and 0xC not in f_cmds and 0x22 not in f_cmds
              and f_cmds.count(0x19) == 2
              and len(fib) == 16540,
              f"ncmds {f_ncmds} sizeof {f_sizeof} len {len(fib)}")
        # Linux window: static ELF, no PT_INTERP, X11 socket path
        # and atom names in the image, deterministic, size
        # pinned. Native ARM64 run is not claimed here.
        win_linux = tmp / "win-linux.bin"
        got = run(["emit-bin", "--target", "linux-arm64",
                   str(win_demo), str(win_linux)])
        elf = win_linux.read_bytes() if win_linux.exists() else b""
        phoff = _struct.unpack_from("<Q", elf, 32)[0] if elf else 0
        phentsize, phnum = _struct.unpack_from("<HH", elf, 54) \
            if elf else (0, 0)
        ph_types = [_struct.unpack_from(
            "<I", elf, phoff + i * phentsize)[0]
            for i in range(phnum)] if elf else []
        check("emit-bin window linux static X11 ELF",
              got.returncode == 0
              and "X11 window over raw syscalls" in got.stdout
              and elf[:4] == b"\x7fELF" and ph_types == [1]
              and b"/tmp/.X11-unix/X" in elf
              and b"WM_PROTOCOLS" in elf
              and b"WM_DELETE_WINDOW" in elf
              and b"DISPLAY=" in elf
              and len(elf) == 54512,
              got.stdout + got.stderr + f" ph {ph_types} "
              f"len {len(elf)}")
        win_linux2 = tmp / "win-linux2.bin"
        run(["emit-bin", "--target", "linux-arm64",
             str(win_demo), str(win_linux2)])
        check("emit-bin window linux deterministic",
              win_linux.read_bytes() == win_linux2.read_bytes())
        # Windows window: exact import surface. user32 and gdi32
        # appear only for window programs; the kernel32 growth is
        # GetModuleHandleW, Sleep, and MultiByteToWideChar.
        win_exe = tmp / "win-windows.exe"
        got = run(["emit-bin", "--target", "windows-x64",
                   str(win_demo), str(win_exe)])
        win_imports = pe_imports(win_exe.read_bytes()) \
            if win_exe.exists() else {}
        check("emit-bin window windows imports exact",
              got.returncode == 0
              and "kernel32, user32, gdi32" in got.stdout
              and win_imports == {
                  "kernel32.dll": base_names
                      + ["GetModuleHandleW", "Sleep",
                         "MultiByteToWideChar"],
                  "user32.dll": [
                      "RegisterClassExW", "CreateWindowExW",
                      "DefWindowProcW", "PeekMessageW",
                      "TranslateMessage", "DispatchMessageW",
                      "DestroyWindow", "LoadCursorW",
                      "GetClientRect", "ShowWindow",
                      "UpdateWindow", "GetDC", "ReleaseDC",
                      "BeginPaint", "EndPaint",
                      "AdjustWindowRectEx"],
                  "gdi32.dll": ["StretchDIBits"]}
              and win_exe.stat().st_size == 65024
              and "MachinaWindow".encode("utf-16le")
                  in win_exe.read_bytes(),
              got.stdout + got.stderr + str(win_imports))
        win_exe2 = tmp / "win-windows2.exe"
        run(["emit-bin", "--target", "windows-x64",
             str(win_demo), str(win_exe2)])
        check("emit-bin window windows deterministic",
              win_exe.read_bytes() == win_exe2.read_bytes())
        check("emit-bin window macos size pinned",
              len(img) == 82268, f"len {len(img)}")
        got = run(["emit-asm", str(win_demo), str(tmp / "win.s")])
        check("emit-asm window refused by name",
              got.returncode != 0 and "E300" in got.stderr
              and "GFX_WINDOW_OPEN" in got.stderr, got.stderr)
        # A record holding a window, dropped through the record,
        # emits on every target. Sleep alone brings the window
        # runtime too, and on Windows only the Sleep import.
        record_body = open_ok + [[620, 1], [402, 0], [105],
                                 [404, 0], [505]]
        record_path = tmp / "win-record.machina"
        record_path.write_text(win_program(
            record_body, locals_=1, shapes=((1, (11,)),)))
        run(["seal", str(record_path)])
        got = run(["emit-bin", "--target", "macos-arm64",
                   str(record_path), str(tmp / "win-record.bin")])
        check("emit-bin record holding window macos",
              got.returncode == 0, got.stdout + got.stderr)
        for target in ("linux-arm64", "windows-x64"):
            got = run(["emit-bin", "--target", target,
                       str(record_path),
                       str(tmp / "win-record.bin")])
            check(f"emit-bin record holding window {target}",
                  got.returncode == 0, got.stdout + got.stderr)
        got = run(["emit-bin", "--target", "macos-arm64",
                   str(sleep_path), str(tmp / "win-sleep.bin")])
        check("emit-bin sleep only macos",
              got.returncode == 0, got.stdout + got.stderr)
        sleep_exe = tmp / "win-sleep.exe"
        got = run(["emit-bin", "--target", "windows-x64",
                   str(sleep_path), str(sleep_exe)])
        sleep_imports = pe_imports(sleep_exe.read_bytes()) \
            if sleep_exe.exists() else {}
        check("emit-bin sleep only windows imports Sleep",
              got.returncode == 0
              and sleep_imports.get("kernel32.dll")
                  == base_names + ["GetModuleHandleW", "Sleep",
                                   "MultiByteToWideChar"]
              and "user32.dll" in sleep_imports
              and "gdi32.dll" in sleep_imports,
              got.stdout + got.stderr + str(sleep_imports))
        # New ARM64 forms against the clang assembler, verbatim in
        # the emitted window binary. ADRP is checked by decoding:
        # every ADRP in the code must target the __DATA page.
        if clang:
            win_forms = ["blr x16", "scvtf d0, x9", "scvtf d2, x9",
                         "str d0, [sp, #48]", "ldr d0, [sp, #80]",
                         "fcmp d2, #0.0", "sxtb x0, w0",
                         "uxth x0, w0", "and w0, w0, #0xff",
                         "sdiv x0, x0, x1", "ldr x16, [x16, #8]",
                         "mov x0, #-2"]
            asm = tmp / "win-enc-check.s"
            asm.write_text(".text\n.globl _main\n_main:\n"
                           + "\n".join(win_forms) + "\n")
            got = subprocess.run(
                [clang, "-target", "arm64-apple-darwin", "-c",
                 str(asm), "-o", str(tmp / "win-enc-check.o")],
                capture_output=True, text=True)
            words = []
            if got.returncode == 0:
                obj = (tmp / "win-enc-check.o").read_bytes()
                o_ncmds = _struct.unpack_from("<I", obj, 16)[0]
                o_off = 32
                for _i in range(o_ncmds):
                    cmd, size = _struct.unpack_from("<II", obj,
                                                    o_off)
                    if cmd == 0x19:
                        nsects = _struct.unpack_from(
                            "<I", obj, o_off + 64)[0]
                        for s in range(nsects):
                            so = o_off + 72 + s * 80
                            if obj[so:so + 16].split(b"\0")[0] \
                                    == b"__text":
                                sz = _struct.unpack_from(
                                    "<Q", obj, so + 40)[0]
                                offset = _struct.unpack_from(
                                    "<I", obj, so + 48)[0]
                                words = list(_struct.unpack_from(
                                    f"<{sz // 4}I", obj, offset))
                    o_off += size
            img_words = {_struct.unpack_from("<I", img, i)[0]
                         for i in range(712, text[3] - 3, 4)}
            missing = [t for t, w in zip(win_forms, words)
                       if w not in img_words]
            adrp_bad = 0
            adrp_count = 0
            for i in range(712, text[3] - 3, 4):
                w = _struct.unpack_from("<I", img, i)[0]
                if w & 0x9F000000 == 0x90000000:
                    adrp_count += 1
                    imm = (((w >> 5) & 0x7FFFF) << 2) | \
                        ((w >> 29) & 3)
                    if imm & (1 << 20):
                        imm -= 1 << 21
                    if (i & ~0xFFF) + (imm << 12) != text[3]:
                        adrp_bad += 1
            check("emit-bin window ARM64 forms match clang",
                  got.returncode == 0
                  and len(words) == len(win_forms) and not missing
                  and adrp_count > 0 and adrp_bad == 0,
                  f"missing {missing} adrp {adrp_count} "
                  f"bad {adrp_bad} {got.stderr}")
        # New Linux window ARM64 forms against clang, verbatim in
        # the emitted ELF.
        if clang:
            x11_forms = ["ldr w0, [x0, #8]", "ldr w3, [x4, #32]",
                         "str w2, [sp, #16]",
                         "ldrh w1, [sp, #22]",
                         "strh w3, [sp, #34]",
                         "lsr x5, x5, x6"]
            asm = tmp / "x11-enc-check.s"
            asm.write_text(".text\n.globl _start\n_start:\n"
                           + "\n".join(x11_forms) + "\n")
            got = subprocess.run(
                [clang, "-target", "aarch64-linux-gnu", "-c",
                 str(asm), "-o", str(tmp / "x11-enc-check.o")],
                capture_output=True, text=True)
            words = []
            if got.returncode == 0:
                obj = (tmp / "x11-enc-check.o").read_bytes()
                shoff = _struct.unpack_from("<Q", obj, 40)[0]
                shentsize, shnum, shstrndx = \
                    _struct.unpack_from("<HHH", obj, 58)
                secs = []
                for i in range(shnum):
                    off = shoff + i * shentsize
                    name = _struct.unpack_from("<I", obj, off)[0]
                    offset, size = _struct.unpack_from(
                        "<QQ", obj, off + 24)
                    secs.append((name, offset, size))
                str_off = secs[shstrndx][1]
                for name, offset, size in secs:
                    end = obj.index(b"\0", str_off + name)
                    if obj[str_off + name:end] == b".text":
                        words = list(_struct.unpack_from(
                            f"<{size // 4}I", obj, offset))
            elf_words = {_struct.unpack_from("<I", elf, i)[0]
                         for i in range(0, len(elf) - 3, 4)}
            missing = [t for t, w in zip(x11_forms, words)
                       if w not in elf_words]
            check("emit-bin linux window ARM64 forms match clang",
                  got.returncode == 0
                  and len(words) == len(x11_forms)
                  and not missing,
                  f"missing {missing} {got.stderr}")
            # New Windows window x86-64 forms against clang,
            # verbatim in the emitted PE.
            win64_forms = [
                "mov dword ptr [rsp + 320], 80",
                "mov dword ptr [rsp + 324], 3",
                "mov word ptr [rsp + 428], 1",
                "mov word ptr [rsp + 430], 32",
                "mov dword ptr [rsp + 420], r10d",
                "mov r9d, dword ptr [rsp + 480]",
                "mov eax, dword ptr [rsp + 424]",
            ]
            asm = tmp / "win64-enc-check.s"
            asm.write_text(".intel_syntax noprefix\n.text\n"
                           ".globl f\nf:\n"
                           + "\n".join(win64_forms) + "\n")
            got = subprocess.run(
                [clang, "-target", "x86_64-windows-msvc", "-c",
                 str(asm), "-o", str(tmp / "win64-enc-check.obj")],
                capture_output=True, text=True)
            encodings = []
            if got.returncode == 0:
                obj = (tmp / "win64-enc-check.obj").read_bytes()
                # COFF: section table after 20-byte header.
                nsects = _struct.unpack_from("<H", obj, 2)[0]
                opt_size = _struct.unpack_from("<H", obj, 16)[0]
                for i in range(nsects):
                    off = 20 + opt_size + i * 40
                    name = obj[off:off + 8].split(b"\0")[0]
                    raw_size, raw_off = _struct.unpack_from(
                        "<II", obj, off + 16)
                    if name == b".text":
                        code = obj[raw_off:raw_off + raw_size]
                        # Split by known instruction lengths:
                        # parse sequentially using each form's
                        # expected length from the emitter.
                        lengths = [11, 11, 10, 10, 8, 8, 7]
                        pos = 0
                        for ln in lengths:
                            encodings.append(code[pos:pos + ln])
                            pos += ln
            pe = win_exe.read_bytes()
            missing = [t for t, enc in zip(win64_forms, encodings)
                       if enc not in pe]
            check("emit-bin windows window x64 forms match clang",
                  got.returncode == 0
                  and len(encodings) == len(win64_forms)
                  and not missing,
                  f"missing {missing} {got.stderr}")
        got = run(["explain", str(win_demo)])
        check("explain window in words",
              got.returncode == 0
              and "open a window" in got.stdout
              and "Machina Window" in got.stdout
              and "wait 16 milliseconds" in got.stdout
              and "unknown" not in got.stdout,
              got.stdout[:400] + got.stderr)
        got = run(["run", str(win_demo)])
        check("window grant refused without mask",
              got.returncode != 0 and "E200" in got.stderr,
              got.stderr)
        if sys.platform.startswith("linux"):
            got = run(["run", "--allow-effects", "33",
                       str(win_demo)], env=no_display)
            check("window demo headless prints false",
                  got.returncode == 0 and got.stdout == "false\n",
                  got.stdout + got.stderr)
        # Real X11 run under Xvfb when available: open, present,
        # poll, close against a live X server. A fake server that
        # refuses the handshake (the authentication demand path)
        # must give a dummy, never a hang or a crash.
        if sys.platform.startswith("linux"):
            import socket as _socket
            import threading as _threading
            import time as _time
            xvfb = shutil.which("Xvfb")
            if xvfb:
                disp = None
                for cand in (97, 98, 96, 95):
                    if not pathlib.Path(
                            f"/tmp/.X11-unix/X{cand}").exists():
                        disp = cand
                        break
                if disp is not None:
                    server = subprocess.Popen(
                        [xvfb, f":{disp}", "-screen", "0",
                         "800x600x24"],
                        stdout=subprocess.DEVNULL,
                        stderr=subprocess.DEVNULL)
                    try:
                        for _i in range(50):
                            if pathlib.Path(
                                    f"/tmp/.X11-unix/X{disp}") \
                                    .exists():
                                break
                            _time.sleep(0.1)
                        x_env = dict(no_display)
                        x_env["DISPLAY"] = f":{disp}"
                        got = run(["run", "--allow-effects", "33",
                                   str(open_path)], env=x_env)
                        check("window X11 run under Xvfb",
                              got.returncode == 0
                              and got.stdout
                                  == "true\ntrue\nfalse\n"
                                     "-1\ntrue\n",
                              got.stdout + got.stderr)
                    finally:
                        server.terminate()
                        try:
                            server.wait(timeout=5)
                        except subprocess.TimeoutExpired:
                            server.kill()
            # Fake server: read the handshake, answer failure.
            fake_disp = None
            for cand in (94, 93, 92):
                if not pathlib.Path(
                        f"/tmp/.X11-unix/X{cand}").exists():
                    fake_disp = cand
                    break
            if fake_disp is not None:
                pathlib.Path("/tmp/.X11-unix").mkdir(
                    parents=True, exist_ok=True)
                sock_path = f"/tmp/.X11-unix/X{fake_disp}"
                listener = _socket.socket(
                    _socket.AF_UNIX, _socket.SOCK_STREAM)
                listener.bind(sock_path)
                listener.listen(1)
                seen = {}
                def fake_server():
                    conn, _addr = listener.accept()
                    data = b""
                    while len(data) < 12:
                        chunk = conn.recv(12 - len(data))
                        if not chunk:
                            break
                        data += chunk
                    seen["handshake"] = data
                    reason = b"auth required"
                    pad = (4 - len(reason) % 4) % 4
                    conn.sendall(bytes([0, len(reason)])
                                 + _struct.pack("<HHH", 11, 0,
                                                (len(reason)
                                                 + pad) // 4)
                                 + reason + b"\0" * pad)
                    conn.close()
                thread = _threading.Thread(
                    target=fake_server, daemon=True)
                thread.start()
                try:
                    fake_env = dict(no_display)
                    fake_env["DISPLAY"] = f":{fake_disp}"
                    got = run(["run", "--allow-effects", "33",
                               str(open_path)], env=fake_env)
                    thread.join(timeout=5)
                    check("window X11 auth refusal dummy",
                          got.returncode == 0
                          and got.stdout
                              == "false\nfalse\nfalse\n"
                                 "-1\ntrue\n"
                          and seen.get("handshake", b"")[:1]
                              == b"l",
                          got.stdout + got.stderr
                          + str(seen.get("handshake")))
                finally:
                    listener.close()
                    pathlib.Path(sock_path).unlink(
                        missing_ok=True)


        # Audio (iteration 22). Linear type 12, opcodes 920 to
        # 924, effect 128 explicit grant only. No sound device
        # is assumed: an invalid rate is a dummy on every
        # platform, and the demo prints false where no device
        # opens. Native emit covers all three targets; Linux
        # speaks OSS only, which verify must name.
        got = run(["selftest-audio"])
        check("audio tone generator selftest",
              got.returncode == 0 and "PASS" in got.stdout,
              got.stdout + got.stderr)
        def aud_program(body, effects=129, locals_=0, shapes=()):
            return program(body, locals_=locals_, effects=effects,
                           shapes=shapes)
        # Invalid rate dummy: write 0, space 0, tone false,
        # close true, on every platform.
        aud_body = []
        aud_body += [push_int(100), push_int(2), [920], [703],
                     [705], [402, 0]]
        aud_body += [push_int(4), [601], [402, 1]]
        aud_body += [[401, 0], [401, 1], [921], [701], [705],
                     [105], [402, 0]]
        aud_body += [[401, 0], [922], [701], [705], [402, 0]]
        aud_body += [[401, 0], push_int(440), push_int(100),
                     push_int(500), [924], [703], [705],
                     [402, 0]]
        aud_body += [[401, 0], [923], [703], [705],
                     [505]]
        aud_path = tmp / "aud-dummy.machina"
        aud_path.write_text(aud_program(aud_body, locals_=2))
        run(["seal", str(aud_path)])
        got = run(["run", "--allow-effects", "129", str(aud_path)])
        check("audio dummy behavior",
              got.returncode == 0
              and got.stdout == "false\n0\n0\nfalse\ntrue\n",
              got.stdout + got.stderr)
        got = run(["run", str(aud_path)])
        check("audio grant refused without mask",
              got.returncode != 0 and "E200" in got.stderr,
              got.stderr)
        # Checker rejections for the linear audio device.
        open_ok = [push_int(48000), push_int(2), [920], [105]]
        expect_seal_reject(
            tmp, "aud-clone",
            aud_program(open_ok + [[108], [105], [105], [105],
                                   [505]]), "E229")
        expect_seal_reject(
            tmp, "aud-pop",
            aud_program(open_ok + [[105], [105], [505]]), "E228")
        expect_seal_reject(
            tmp, "aud-held",
            aud_program(open_ok + [[402, 0], [505]],
                        locals_=1), "E212")
        expect_seal_reject(
            tmp, "aud-double-close",
            aud_program(open_ok + [[402, 0], [401, 0], [923],
                                   [105], [401, 0], [923], [105],
                                   [105], [505]], locals_=1),
            "E214")
        expect_seal_reject(
            tmp, "aud-open-type",
            aud_program([push_int(48000), [103, 1], [920], [105],
                         [105], [505]]), "E265")
        expect_seal_reject(
            tmp, "aud-write-type",
            aud_program(open_ok + [push_int(1), [921], [105],
                                   [105], [105], [505]]), "E266")
        expect_seal_reject(
            tmp, "aud-space-type",
            aud_program([push_int(1), [922], [105], [105],
                         [505]]), "E267")
        expect_seal_reject(
            tmp, "aud-close-type",
            aud_program([push_int(1), [923], [105], [505]]),
            "E268")
        expect_seal_reject(
            tmp, "aud-tone-type",
            aud_program(open_ok + [push_int(440), push_int(100),
                                   [103, 1], [924], [105],
                                   [105], [505]]), "E269")
        expect_seal_reject(
            tmp, "aud-needs-audio-effect",
            aud_program(open_ok + [[923], [105], [105], [505]],
                        effects=1), "E120")
        expect_seal_reject(
            tmp, "aud-record-clone",
            aud_program(open_ok + [[620, 1], [108], [105], [105],
                                   [105], [505]],
                        shapes=((1, (12,)),)), "E229")
        expect_seal_reject(
            tmp, "aud-record-pop",
            aud_program(open_ok + [[620, 1], [105], [105],
                                   [505]],
                        shapes=((1, (12,)),)), "E228")
        # Demo: verify parity plus the honest ALSA note,
        # explain in words, headless false on Linux, emit-asm
        # refuses by name.
        aud_demo = ROOT / "examples" / "audio.machina"
        got = run(["verify", str(aud_demo)])
        check("verify audio native parity and OSS note",
              got.returncode == 0 and "verify: PASS" in got.stdout
              and "native parity    PASS" in got.stdout
              and "native Linux OSS only" in got.stdout
              and "ALSA through dlopen" in got.stdout,
              got.stdout + got.stderr)
        got = run(["explain", str(aud_demo)])
        check("explain audio in words",
              got.returncode == 0
              and "play audio through the one audio device"
                  in got.stdout
              and "sine tone" in got.stdout
              and "close audio device" in got.stdout
              and "unknown" not in got.stdout,
              got.stdout[:400] + got.stderr)
        if sys.platform.startswith("linux"):
            got = run(["run", "--allow-effects", "129",
                       str(aud_demo)])
            check("audio demo headless prints false",
                  got.returncode == 0 and got.stdout == "false\n",
                  got.stdout + got.stderr)
        got = run(["emit-asm", str(aud_demo),
                   str(tmp / "aud.s")])
        check("emit-asm audio refused by name",
              got.returncode != 0 and "E300" in got.stderr
              and "AUDIO_OPEN" in got.stderr, got.stderr)
        # Native binaries: deterministic, right formats, exact
        # import and bind surface, pinned sizes. Non-audio
        # binaries keep their exact old bytes: fib and hello
        # sizes and hashes are pinned here.
        import hashlib as _hashlib2
        aud_bins = {}
        for target in ("linux-arm64", "macos-arm64",
                       "windows-x64"):
            out = tmp / f"aud-{target}.bin"
            got = run(["emit-bin", "--target", target,
                       str(aud_demo), str(out)])
            out2 = tmp / f"aud2-{target}.bin"
            run(["emit-bin", "--target", target,
                 str(aud_demo), str(out2)])
            data = out.read_bytes() if out.exists() else b""
            aud_bins[target] = data
            check(f"emit-bin audio {target} deterministic",
                  got.returncode == 0 and data
                  and data == out2.read_bytes(),
                  got.stdout + got.stderr)
        elf = aud_bins["linux-arm64"]
        phoff = _struct.unpack_from("<Q", elf, 32)[0]
        phentsize, phnum = _struct.unpack_from("<HH", elf, 54)
        ph_types = [_struct.unpack_from(
            "<I", elf, phoff + i * phentsize)[0]
            for i in range(phnum)]
        check("emit-bin audio linux static OSS ELF",
              elf[:4] == b"\x7fELF" and ph_types == [1]
              and b"/dev/dsp" in elf and len(elf) == 5370,
              f"ph {ph_types} len {len(elf)}")
        mac = aud_bins["macos-arm64"]
        ncmds, sizeofcmds = _struct.unpack_from("<2I", mac, 16)
        check("emit-bin audio macos bind and strings",
              ncmds == 10 and sizeofcmds == 680
              and b"_dlopen" in mac and b"_dlsym" in mac
              and b"AudioToolbox" in mac
              and b"AudioQueueNewOutput" in mac
              and b"AudioQueueEnqueueBuffer" in mac
              and len(mac) == 33020,
              f"ncmds {ncmds} len {len(mac)}")
        aud_imports = pe_imports(aud_bins["windows-x64"])
        check("emit-bin audio windows imports exact",
              aud_imports == {
                  "kernel32.dll": base_names + ["Sleep"],
                  "winmm.dll": ["waveOutOpen",
                                "waveOutPrepareHeader",
                                "waveOutWrite",
                                "waveOutUnprepareHeader",
                                "waveOutReset", "waveOutClose"]}
              and len(aud_bins["windows-x64"]) == 10752,
              str(aud_imports))
        # Pins updated in iteration 31: native runtime helpers
        # are split by feature, so scalar fib and string hello
        # carry only the helpers they use. Mac sizes stay one
        # page plus signature.
        pinned = {
            ("fib", "linux-arm64"): (952,
                "f1c0942416c339fad69bc409a071ac846bf7753586d893e69efd4cf726494822"),
            ("fib", "macos-arm64"): (16540,
                "6b03d3a652206bfc09fe42b1ee638d2d626484205d37458453d079ea779c1aa7"),
            ("fib", "windows-x64"): (2560,
                "a2fcbbca34f67650b29f2f0137881fb3181b816dcb2ca79747aebf64a0ae5ced"),
            ("hello", "linux-arm64"): (1184,
                "cc3f28255fe5ec2101e3a38088a3fc79faed8d6ff79984f198e102e2634dce43"),
            ("hello", "macos-arm64"): (16540,
                "e522bdc9697fb71e6bae7f54fb0f0539ea038ff8a4c0336a8581eb3cdbaeeec4"),
            ("hello", "windows-x64"): (3072,
                "c44dab133937eb0a1c4a09cf606ef0b0181f6be2eb48f017208acb7ad90b5101"),
        }
        for (name, target), (size, digest) in pinned.items():
            out = tmp / f"pin-{name}-{target}.bin"
            run(["emit-bin", "--target", target,
                 str(ROOT / "examples" / f"{name}.machina"),
                 str(out)])
            data = out.read_bytes() if out.exists() else b""
            check(f"non-audio {name} {target} pinned",
                  len(data) == size
                  and _hashlib2.sha256(data).hexdigest() == digest,
                  f"len {len(data)}")
        # A record holding audio, dropped through the record,
        # emits on every target.
        rec_body = open_ok + [[620, 1], [402, 0], [404, 0],
                              [505]]
        rec_path = tmp / "aud-record.machina"
        rec_path.write_text(aud_program(
            rec_body, locals_=1, shapes=((1, (12,)),)))
        run(["seal", str(rec_path)])
        for target in ("linux-arm64", "macos-arm64",
                       "windows-x64"):
            out = tmp / f"aud-record-{target}.bin"
            got = run(["emit-bin", "--target", target,
                       str(rec_path), str(out)])
            check(f"emit-bin record holding audio {target}",
                  got.returncode == 0 and out.exists(),
                  got.stderr)
        # New instruction forms against clang: ARM64 signed
        # halfword load, x64 signed word load and word store.
        if clang:
            aud_arm = ["ldrsh x10, [x8, x9]", "strh w10, [x9]",
                       "strh w10, [x9, #2]"]
            asm = tmp / "aud-enc-check.s"
            asm.write_text(".text\n.globl _start\n_start:\n"
                           + "\n".join(aud_arm) + "\n")
            got = subprocess.run(
                [clang, "-target", "aarch64-linux-gnu", "-c",
                 str(asm), "-o", str(tmp / "aud-enc-check.o")],
                capture_output=True, text=True)
            words = []
            if got.returncode == 0:
                obj = (tmp / "aud-enc-check.o").read_bytes()
                shoff = _struct.unpack_from("<Q", obj, 40)[0]
                shentsize, shnum, shstrndx = \
                    _struct.unpack_from("<HHH", obj, 58)
                secs = []
                for i in range(shnum):
                    off = shoff + i * shentsize
                    name = _struct.unpack_from("<I", obj, off)[0]
                    offset, size = _struct.unpack_from(
                        "<QQ", obj, off + 24)
                    secs.append((name, offset, size))
                str_off = secs[shstrndx][1]
                for name, offset, size in secs:
                    end = obj.index(b"\0", str_off + name)
                    if obj[str_off + name:end] == b".text":
                        words = list(_struct.unpack_from(
                            f"<{size // 4}I", obj, offset))
            aud_words = {_struct.unpack_from("<I", elf, i)[0]
                         for i in range(0, len(elf) - 3, 4)}
            missing = [t for t, w in zip(aud_arm, words)
                       if w not in aud_words]
            check("emit-bin audio ARM64 forms match clang",
                  got.returncode == 0
                  and len(words) == len(aud_arm) and not missing,
                  f"missing {missing} {got.stderr}")
            aud_win = ["movsx rax, word ptr [r10 + r8*2]",
                       "mov word ptr [r9 + r10*2], ax",
                       "mov word ptr [rsp + 258], r8w"]
            pe = aud_bins["windows-x64"]
            pe_off = _struct.unpack_from("<I", pe, 0x3C)[0]
            s_off = pe_off + 24 + 240
            vsize, rva, raw_size, raw_off = \
                _struct.unpack_from("<IIII", pe, s_off + 8)
            pe_text = pe[raw_off:raw_off + vsize]
            missing = []
            for form in aud_win:
                asm = tmp / "aud-win-form.s"
                asm.write_text(".intel_syntax noprefix\n.text\n"
                               ".globl f\nf:\n " + form + "\n")
                got = subprocess.run(
                    [clang, "-target", "x86_64-windows-msvc",
                     "-c", str(asm),
                     "-o", str(tmp / "aud-win-form.obj")],
                    capture_output=True, text=True)
                encoded = b""
                if got.returncode == 0:
                    obj = (tmp / "aud-win-form.obj").read_bytes()
                    for i in range(
                            _struct.unpack_from("<H", obj, 2)[0]):
                        s2 = 20 + i * 40
                        if obj[s2:s2 + 5] == b".text":
                            raw_size2, raw_off2 = \
                                _struct.unpack_from(
                                    "<II", obj, s2 + 16)
                            encoded = obj[raw_off2:
                                          raw_off2 + raw_size2]
                if not encoded or encoded not in pe_text:
                    missing.append(form)
            check("emit-bin audio windows forms match clang",
                  not missing, f"missing {missing}")


        # New graphics instruction forms against clang.
        if clang:
            gfx_arm = ["ldrb w0, [x6]", "ldrb w7, [x6, #1]",
                       "neg x3, x3", "mov x0, #-1",
                       "strb w3, [x6, #2]"]
            asm = tmp / "gfx-enc-check.s"
            asm.write_text(".text\n.globl _start\n_start:\n"
                           + "\n".join(gfx_arm) + "\n")
            got = subprocess.run(
                [clang, "-target", "aarch64-linux-gnu", "-c",
                 str(asm), "-o", str(tmp / "gfx-enc-check.o")],
                capture_output=True, text=True)
            words = []
            if got.returncode == 0:
                obj = (tmp / "gfx-enc-check.o").read_bytes()
                shoff = _struct.unpack_from("<Q", obj, 40)[0]
                shentsize, shnum, shstrndx = \
                    _struct.unpack_from("<HHH", obj, 58)
                secs = []
                for i in range(shnum):
                    off = shoff + i * shentsize
                    name = _struct.unpack_from("<I", obj, off)[0]
                    offset, size = _struct.unpack_from(
                        "<QQ", obj, off + 24)
                    secs.append((name, offset, size))
                str_off = secs[shstrndx][1]
                for name, offset, size in secs:
                    end = obj.index(b"\0", str_off + name)
                    if obj[str_off + name:end] == b".text":
                        words = list(_struct.unpack_from(
                            f"<{size // 4}I", obj, offset))
            race_linux = (tmp / "gfx-gfx-cover-linux-arm64.bin") \
                .read_bytes()
            race_words = {_struct.unpack_from("<I", race_linux, i)[0]
                          for i in range(0, len(race_linux) - 3, 4)}
            missing = [t for t, w in zip(gfx_arm, words)
                       if w not in race_words]
            check("emit-bin graphics ARM64 forms match clang",
                  got.returncode == 0
                  and len(words) == len(gfx_arm) and not missing,
                  f"missing {missing} {got.stderr}")
            gfx_win = ["movzx r11d, byte ptr [rax+2]",
                       "movzx r11d, byte ptr [rax+1]",
                       "neg rax", "cmp rdx, -8192",
                       "cmp rdx, 12288"]
            race_exe = (tmp / "gfx-gfx-cover-windows-x64.bin").read_bytes()
            pe = _struct.unpack_from("<I", race_exe, 0x3C)[0]
            s_off = pe + 24 + 240
            vsize, rva, raw_size, raw_off = \
                _struct.unpack_from("<IIII", race_exe, s_off + 8)
            race_text = race_exe[raw_off:raw_off + vsize]
            missing = []
            for form in gfx_win:
                asm = tmp / "gfx-win-form.s"
                asm.write_text(".intel_syntax noprefix\n.text\n"
                               ".globl f\nf:\n " + form + "\n")
                got = subprocess.run(
                    [clang, "-target", "x86_64-windows-msvc",
                     "-c", str(asm),
                     "-o", str(tmp / "gfx-win-form.obj")],
                    capture_output=True, text=True)
                encoded = b""
                if got.returncode == 0:
                    obj = (tmp / "gfx-win-form.obj").read_bytes()
                    for i in range(
                            _struct.unpack_from("<H", obj, 2)[0]):
                        s2 = 20 + i * 40
                        if obj[s2:s2 + 5] == b".text":
                            raw_size2, raw_off2 = \
                                _struct.unpack_from(
                                    "<II", obj, s2 + 16)
                            encoded = obj[raw_off2:
                                          raw_off2 + raw_size2]
                if not encoded or encoded not in race_text:
                    missing.append(form)
            check("emit-bin graphics windows forms match clang",
                  not missing, f"missing {missing}")

        # Float printing parity (iteration 20). The exact integer
        # formatter is compared against the C library %.15g over
        # crafted edges, exact ties, powers, subnormals, arithmetic
        # results, and 250000 random bit patterns, inside the tool
        # itself. Native helpers mirror it; native run stays
        # unverified here, so emission, format structure, pinned
        # sizes for programs without PRINT_FLOAT, and instruction
        # forms against clang are what this suite proves.
        got = run(["selftest-float-format"])
        compared = 0
        if " compared, " in got.stdout:
            compared = int(got.stdout.split(" compared, ")[0]
                           .rsplit(" ", 1)[1])
        check("float formatter matches %.15g exactly",
              got.returncode == 0 and compared >= 800000
              and "0 mismatches" in got.stdout,
              got.stdout + got.stderr)
        float_body = []
        float_body += [[102, 0, 1, 0], [102, 0, 3, 0], [204],
                       [702], [705]]
        float_body += [push_int(32769), [801], push_int(32768),
                       [801], [204], [702], [705]]
        float_body += [push_int(32771), [801], push_int(32768),
                       [801], [204], [702], [705]]
        float_body += [[102, 0, 1, 0], [102, 0, 0, 0], [204],
                       [702], [705]]
        float_body += [[102, 1, 1, 0], [102, 0, 0, 0], [204],
                       [702], [705]]
        float_body += [[102, 0, 0, 0], [102, 0, 0, 0], [204],
                       [702], [705]]
        float_body += [[102, 1, 0, 0], [702], [705]]
        float_body += [push_int(1000000000000000), [801],
                       [702], [705]]
        float_body += [push_int(999999999999999), [801],
                       [702], [705]]
        float_body += [[102, 0, 1, 5], [702], [705]]
        float_body += [[102, 0, 1, 4], [702], [705]]
        float_body += [[505]]
        _, got = seal_and_run(tmp, "float printing",
                              program(float_body))
        # 0/0 yields a NaN whose sign bit is platform arithmetic,
        # not formatting; both spellings are the exact %.15g form
        # of the bits produced.
        check("float printing crafted values",
              got is not None and got.stdout.replace("-nan", "nan") ==
              "0.333333333333333\n"
              "1.00003051757812\n"
              "1.00009155273438\n"
              "inf\n-inf\nnan\n-0\n"
              "1e+15\n999999999999999\n"
              "1e-05\n0.0001\n",
              got.stdout if got else "no run")
        # The formatter is emitted only when PRINT_FLOAT is used.
        # Sizes pinned at iteration 31 feature splitting.
        pinned_sizes = {
            ("hello", "linux-arm64"): 1184,
            ("hello", "macos-arm64"): 16540,
            ("hello", "windows-x64"): 3072,
            ("fib", "linux-arm64"): 952,
            ("fib", "macos-arm64"): 16540,
            ("fib", "windows-x64"): 2560,
        }
        sizes_ok = True
        for (name, target), want in pinned_sizes.items():
            out = tmp / f"pinned-{name}-{target}.bin"
            got = run(["emit-bin", "--target", target,
                       str(ROOT / "examples" / f"{name}.machina"),
                       str(out)])
            if got.returncode != 0 or not out.exists() \
                    or out.stat().st_size != want:
                sizes_ok = False
        check("no PRINT_FLOAT, no formatter, sizes pinned",
              sizes_ok)
        # emit-asm carries the same helper in assembly letters,
        # only when PRINT_FLOAT is used, and assembles for both
        # ARM64 targets.
        pf_path = tmp / "print-float.machina"
        pf_path.write_text(program([
            [102, 0, 35, 1], [102, 0, 20, 1], [203],
            [702], [705], [505]]))
        run(["seal", str(pf_path)])
        for target, clang_target in (
                ("macos-arm64", "arm64-apple-darwin"),
                ("linux-arm64", "aarch64-linux-gnu")):
            asm_path = tmp / f"print-float-{target}.s"
            got = run(["emit-asm", "--target", target,
                       str(pf_path), str(asm_path)])
            text = asm_path.read_text() if asm_path.exists() else ""
            ok = got.returncode == 0 \
                and "_machina_print_float:" in text
            if ok and clang:
                got = subprocess.run(
                    [clang, "-target", clang_target, "-c",
                     str(asm_path), "-o",
                     str(tmp / f"print-float-{target}.o")],
                    capture_output=True, text=True)
                ok = got.returncode == 0
            check(f"emit-asm print float {target}", ok, got.stderr)
        check("emit-asm fib has no float helper",
              "_machina_print_float" not in asm_text)
        # New instruction forms against clang, verbatim in the
        # emitted types binaries.
        if clang:
            pf_arm = ["udiv x5, x11, x4", "msub x6, x5, x4, x11",
                      "lsl x8, x8, x5", "neg x5, x12",
                      "ldr w5, [x1]", "str w6, [x1]",
                      "ldrb w4, [x1, x3]", "strb w0, [x1, x14]",
                      "and x10, x10, #2047", "lsr x9, x11, #63",
                      "sub sp, sp, #2048", "add sp, sp, #2048",
                      "cmp x10, #2047", "sdiv x10, x12, x4",
                      "add x1, sp, #864", "lsl x2, x3, #2"]
            asm = tmp / "pf-enc-check.s"
            asm.write_text(".text\n.globl _start\n_start:\n"
                           + "\n".join(pf_arm) + "\n")
            got = subprocess.run(
                [clang, "-target", "aarch64-linux-gnu", "-c",
                 str(asm), "-o", str(tmp / "pf-enc-check.o")],
                capture_output=True, text=True)
            words = []
            if got.returncode == 0:
                obj = (tmp / "pf-enc-check.o").read_bytes()
                shoff = _struct.unpack_from("<Q", obj, 40)[0]
                shentsize, shnum, shstrndx = \
                    _struct.unpack_from("<HHH", obj, 58)
                secs = []
                for i in range(shnum):
                    off = shoff + i * shentsize
                    name = _struct.unpack_from("<I", obj, off)[0]
                    offset, size = _struct.unpack_from(
                        "<QQ", obj, off + 24)
                    secs.append((name, offset, size))
                str_off = secs[shstrndx][1]
                for name, offset, size in secs:
                    end = obj.index(b"\0", str_off + name)
                    if obj[str_off + name:end] == b".text":
                        words = list(_struct.unpack_from(
                            f"<{size // 4}I", obj, offset))
            types_linux = (tmp / "types-linux-arm64.bin") \
                .read_bytes()
            types_words = {
                _struct.unpack_from("<I", types_linux, i)[0]
                for i in range(0, len(types_linux) - 3, 4)}
            missing = [t for t, w in zip(pf_arm, words)
                       if w not in types_words]
            check("emit-bin print float ARM64 forms match clang",
                  got.returncode == 0
                  and len(words) == len(pf_arm) and not missing,
                  f"missing {missing} {got.stderr}")
            pf_win = ["div rcx", "idiv rcx", "neg rax",
                      "shl rax, cl",
                      "mov eax, dword ptr [rsi + rcx*4]",
                      "mov dword ptr [rsi + r11*4], eax",
                      "movzx eax, byte ptr [rsi + rcx]",
                      "mov byte ptr [rsi + r15], al",
                      "push r15", "pop r15",
                      "lea rsp, [rbp - 8]",
                      "mov rax, qword ptr [rsp + 1408]",
                      "mov qword ptr [rsp + 1408], rax"]
            types_exe = (tmp / "types-windows-x64.bin").read_bytes()
            pe = _struct.unpack_from("<I", types_exe, 0x3C)[0]
            s_off = pe + 24 + 240
            vsize, rva, raw_size, raw_off = \
                _struct.unpack_from("<IIII", types_exe, s_off + 8)
            types_text = types_exe[raw_off:raw_off + vsize]
            missing = []
            for form in pf_win:
                asm = tmp / "pf-win-form.s"
                asm.write_text(".intel_syntax noprefix\n.text\n"
                               ".globl f\nf:\n " + form + "\n")
                got = subprocess.run(
                    [clang, "-target", "x86_64-windows-msvc",
                     "-c", str(asm),
                     "-o", str(tmp / "pf-win-form.obj")],
                    capture_output=True, text=True)
                encoded = b""
                if got.returncode == 0:
                    obj = (tmp / "pf-win-form.obj").read_bytes()
                    for i in range(
                            _struct.unpack_from("<H", obj, 2)[0]):
                        s2 = 20 + i * 40
                        if obj[s2:s2 + 5] == b".text":
                            raw_size2, raw_off2 = \
                                _struct.unpack_from(
                                    "<II", obj, s2 + 16)
                            encoded = obj[raw_off2:
                                          raw_off2 + raw_size2]
                if not encoded or encoded not in types_text:
                    missing.append(form)
            check("emit-bin print float windows forms match clang",
                  not missing, f"missing {missing}")

        # linux-x64 run proof (iteration 23): this host can run
        # the emitted binaries when it is x86_64 Linux, the first
        # native run proof in the project. Every example is
        # emitted and run, output compared with the interpreter.
        # On any other host the section skips cleanly.
        import platform as _platform
        lx_host = (sys.platform.startswith("linux")
                   and _platform.machine() in ("x86_64", "AMD64"))
        if lx_host:
            lx_dir = tmp / "linux-x64-run"
            lx_dir.mkdir()

            def lx_emit(source, name):
                out = lx_dir / name
                got = run(["emit-bin", "--target", "linux-x64",
                           str(source), str(out)])
                check(f"linux-x64 emit {name}",
                      got.returncode == 0 and out.exists()
                      and "numeric x86-64 ELF" in got.stdout,
                      got.stdout + got.stderr)
                return out

            def lx_run(exe, cwd=None, inp=None, env=None,
                       timeout=10):
                return subprocess.run(
                    [str(exe)], capture_output=True, text=True,
                    errors="replace", cwd=cwd, input=inp, env=env,
                    timeout=timeout)

            # ELF shape: machine 62, one PT_LOAD R+X, no interp.
            hello_exe = lx_emit(ROOT / "examples" / "hello.machina",
                                "hello")
            elf = hello_exe.read_bytes()
            check("linux-x64 ELF shape",
                  elf[:4] == b"\x7fELF" and elf[4] == 2
                  and _struct.unpack_from("<H", elf, 18)[0] == 62
                  and _struct.unpack_from("<H", elf, 56)[0] == 1
                  and _struct.unpack_from("<I", elf, 64)[0] == 1
                  and _struct.unpack_from("<I", elf, 68)[0] == 5
                  and b"/lib" not in elf[:128],
                  "ELF header or program header wrong")

            for name, want in list(expected.items()) + [
                    ("squares", "385\n")]:
                exe = lx_emit(ROOT / "examples" / f"{name}.machina",
                              name)
                got = lx_run(exe)
                check(f"linux-x64 run {name}",
                      got.returncode == 0 and got.stdout == want,
                      f"rc={got.returncode} got {got.stdout!r} "
                      f"want {want!r} err {got.stderr!r}")

            exe = lx_emit(ROOT / "examples" / "effects.machina",
                          "effects")
            got = lx_run(exe)
            check("linux-x64 run effects in range",
                  got.returncode == 0
                  and got.stdout.strip().isdigit()
                  and 0 <= int(got.stdout) < 100,
                  f"rc={got.returncode} {got.stdout!r} "
                  f"{got.stderr!r}")

            exe = lx_emit(ROOT / "examples" / "echo.machina",
                          "echo")
            got = lx_run(exe, inp="hello native\n")
            check("linux-x64 run echo stdin",
                  got.returncode == 0
                  and got.stdout == "hello native\n",
                  f"rc={got.returncode} {got.stdout!r}")

            files_cwd = lx_dir / "files-cwd"
            files_cwd.mkdir()
            exe = lx_emit(ROOT / "examples" / "files.machina",
                          "files")
            got = lx_run(exe, cwd=files_cwd)
            check("linux-x64 run files roundtrip",
                  got.returncode == 0
                  and got.stdout == "written by numbers\n"
                  and (files_cwd / "note.txt").read_text()
                      == "written by numbers",
                  f"rc={got.returncode} {got.stdout!r} "
                  f"{got.stderr!r}")

            race_cwd = lx_dir / "race-cwd"
            race_cwd.mkdir()
            exe = lx_emit(ROOT / "examples" / "race.machina",
                          "race")
            got = lx_run(exe, cwd=race_cwd, timeout=30)
            interp_cwd = lx_dir / "race-interp"
            interp_cwd.mkdir()
            interp = run(["run", "--allow-effects", "49",
                          "--allow-dir", str(interp_cwd),
                          str(ROOT / "examples" / "race.machina")])
            native_ppm = race_cwd / "race.ppm"
            interp_ppm = interp_cwd / "race.ppm"
            check("linux-x64 run race PPM matches interpreter",
                  got.returncode == 0 and got.stdout == "true\n"
                  and interp.returncode == 0
                  and native_ppm.exists() and interp_ppm.exists()
                  and native_ppm.read_bytes()
                      == interp_ppm.read_bytes(),
                  f"rc={got.returncode} {got.stdout!r} "
                  f"interp rc={interp.returncode}")

            exe = lx_emit(ROOT / "examples" / "audio.machina",
                          "audio")
            got = lx_run(exe)
            check("linux-x64 run audio dummy or true",
                  got.returncode == 0
                  and got.stdout in ("false\n", "true\n"),
                  f"rc={got.returncode} {got.stdout!r} "
                  f"{got.stderr!r}")

            # Window: no DISPLAY is a dummy, Xvfb prints true.
            exe = lx_emit(ROOT / "examples" / "window.machina",
                          "window")
            no_disp = {k: v for k, v in os.environ.items()
                       if k != "DISPLAY"}
            got = lx_run(exe, env=no_disp)
            check("linux-x64 run window no DISPLAY dummy",
                  got.returncode == 0 and got.stdout == "false\n",
                  f"rc={got.returncode} {got.stdout!r}")
            xvfb = shutil.which("Xvfb")
            if xvfb:
                disp = 90 + (os.getpid() % 8)
                server = subprocess.Popen(
                    [xvfb, f":{disp}", "-screen", "0",
                     "1280x800x24"],
                    stdout=subprocess.DEVNULL,
                    stderr=subprocess.DEVNULL)
                try:
                    import time as _time
                    sock = pathlib.Path(
                        f"/tmp/.X11-unix/X{disp}")
                    for _ in range(50):
                        if sock.exists():
                            break
                        _time.sleep(0.1)
                    x_env = dict(os.environ)
                    x_env["DISPLAY"] = f":{disp}"
                    proc = subprocess.Popen(
                        [str(exe)], stdout=subprocess.PIPE,
                        stderr=subprocess.PIPE, text=True,
                        env=x_env)
                    try:
                        out, _err = proc.communicate(timeout=3)
                        window_out = out
                    except subprocess.TimeoutExpired:
                        proc.kill()
                        out, _err = proc.communicate()
                        window_out = out
                    check("linux-x64 run window under Xvfb true",
                          window_out.startswith("true\n"),
                          f"got {window_out!r}")
                finally:
                    server.terminate()
                    try:
                        server.wait(timeout=5)
                    except subprocess.TimeoutExpired:
                        server.kill()

            # Crafted programs: native output equals interpreter.
            def lx_crafted(name, text, effects="1", inp=None,
                           cwd=None, trap_code=None):
                path = lx_dir / f"{name}.machina"
                path.write_text(text)
                sealed = run(["seal", str(path)])
                check(f"linux-x64 crafted {name} seals",
                      sealed.returncode == 0, sealed.stderr)
                interp = subprocess.run(
                    [str(BIN), "run", "--allow-effects", effects,
                     "--allow-dir", str(cwd or lx_dir), str(path)],
                    capture_output=True, text=True, input=inp,
                    cwd=cwd)
                exe = lx_emit(path, name)
                native = lx_run(exe, inp=inp, cwd=cwd)
                if trap_code:
                    # Native trap messages omit the value the
                    # interpreter prints; code and exit must match.
                    same = (native.returncode != 0
                            and interp.returncode != 0
                            and native.stdout == interp.stdout
                            and trap_code in native.stderr
                            and trap_code in interp.stderr)
                else:
                    same = (native.returncode == interp.returncode
                            and native.stdout == interp.stdout
                            and native.stderr == interp.stderr)
                check(f"linux-x64 crafted {name} matches", same,
                      f"native rc={native.returncode} "
                      f"{native.stdout!r} {native.stderr!r} vs "
                      f"interp rc={interp.returncode} "
                      f"{interp.stdout!r} {interp.stderr!r}")
                return native

            # Heap, map, record, builder in one program.
            lx_crafted("heapmap", program([
                push_int(4), [630], [402, 0],
                [401, 0], [104, 3, 107, 101, 121], push_int(41),
                [631], [703], [705], [105], [402, 0],
                [401, 0], [104, 3, 107, 101, 121], [632],
                [703], [705], [701], [705], [105], [402, 0],
                [404, 0],
                push_int(64), [610], [402, 1],
                [401, 1], [104, 2, 104, 105], [611], [105],
                [402, 1],
                [401, 1], push_int(42), [612], [402, 1],
                [401, 1], [614], [704], [705], [105],
                push_int(7), push_int(35), [620, 1], [402, 2],
                [401, 2], [621, 0], [701], [705], [402, 2],
                [401, 2], [621, 1], [701], [705], [402, 2],
                [404, 2], [505]],
                locals_=3, effects=1,
                shapes=((1, (1, 1)),)))
            # Read int and line from stdin.
            lx_crafted("readio", program([
                [709], [703], [705], [701], [705],
                [708], [105], [704], [705], [105], [505]],
                effects=3),
                effects="3", inp="42\nsecond line\n")
            # Float printing parity.
            lx_crafted("floats", program([
                [102, 0, 314159, 5], [702], [705],
                [102, 1, 25, 1], [702], [705],
                push_int(1), [801], push_int(3), [801], [204],
                [702], [705], [505]], effects=1))
            # Confinement refusals run native: dotdot, absolute,
            # symlink component. Each prints false, creates
            # nothing outside.
            conf_cwd = lx_dir / "conf-cwd"
            conf_cwd.mkdir()
            outside = lx_dir / "outside"
            outside.mkdir()
            try:
                (conf_cwd / "link").symlink_to(outside)
                have_link = True
            except OSError:
                have_link = False
            for label, path_text in (
                    ("dotdot", "../escape.txt"),
                    ("absolute", "/tmp/machina-escape.txt"),
                    ("symlink", "link/evil.txt")):
                if label == "symlink" and not have_link:
                    continue
                cps = [ord(ch) for ch in path_text]
                native = lx_crafted(
                    f"conf-{label}", program([
                        [104, len(cps)] + cps, push_int(1), [710],
                        [703], [705], [713], [105], [505]],
                        effects=17),
                    effects="17", cwd=conf_cwd)
                check(f"linux-x64 confinement {label} false",
                      native.stdout == "false\n", native.stdout)
            check("linux-x64 confinement created nothing",
                  not (lx_dir / "escape.txt").exists()
                  and not (outside / "evil.txt").exists()
                  and not pathlib.Path(
                      "/tmp/machina-escape.txt").exists())
            # Subdirectory roundtrip through the component walk.
            (conf_cwd / "sub").mkdir(exist_ok=True)
            sub_path = [ord(ch) for ch in "sub/note.txt"]
            data = [ord(ch) for ch in "deep"]
            lx_crafted("subdir", program([
                [104, len(sub_path)] + sub_path, push_int(1),
                [710], [105], [402, 0],
                [401, 0], [104, len(data)] + data, [712],
                [703], [705], [105], [402, 0],
                [401, 0], [713], [105],
                [104, len(sub_path)] + sub_path, push_int(0),
                [710], [105], [402, 0],
                [401, 0], [711], [105], [704], [705], [105],
                [402, 0],
                [401, 0], [713], [105], [505]],
                locals_=1, effects=17),
                effects="17", cwd=conf_cwd)

            # Graphics ops differential: rect, line, disc, set,
            # get. Run proof caught rect height clobbered by the
            # argument load scratch register.
            def gfx_op(args, opcode):
                body = [[401, 0]]
                for a in args:
                    body.append(push_int(a))
                body += [[opcode], [402, 0]]
                return body
            gfx_body = [push_int(8), push_int(8), [901], [105],
                        [402, 0]]
            gfx_body += gfx_op([1314880], 902)
            gfx_body += gfx_op([1, 1, 4, 3, 16711680], 904)
            gfx_body += gfx_op([0, 7, 7, 0, 65280], 905)
            gfx_body += gfx_op([6, 6, 2, 255], 906)
            gfx_body += gfx_op([0, 0, 1193046], 903)
            for gx, gy in [(0, 0), (2, 2), (4, 4), (7, 7),
                           (6, 6), (0, 7)]:
                gfx_body += [[401, 0], push_int(gx), push_int(gy),
                             [907], [701], [705], [402, 0]]
            gfx_body += [[404, 0], [505]]
            lx_crafted("gfx", program(gfx_body, locals_=1,
                                      effects=33),
                       effects="33")

            # Regression (iteration 24 fuzz): framebuffer clone
            # keeps every pixel. The x64 clone size once added
            # into the wrong register and copied 2 bytes per
            # pixel instead of 3, truncating the clone.
            lx_crafted("gfx-clone", program([
                push_int(7), push_int(23), [901], [105], [402, 0],
                [401, 0], push_int(5106470), [902], [402, 0],
                [401, 0], [108], [402, 1], [402, 0],
                [401, 1], push_int(0), push_int(19), [907],
                [701], [705], [402, 1],
                [401, 0], [401, 1], push_int(-6), push_int(0),
                [911], [402, 1], [402, 0],
                [401, 0], push_int(0), push_int(19), [907],
                [701], [705], [402, 0],
                [404, 1], [404, 0], [505]],
                locals_=2, effects=33),
                effects="33")
            # Regression (iteration 24 fuzz): float-to-int traps
            # R009 on NaN, infinity, and 2^63 in both backends,
            # and -2^63 converts to the smallest int.
            lx_crafted("float-to-int-min", program([
                [102, 1, 9223372036854775808, 0], [802],
                [701], [705], [505]]))
            lx_crafted("trap-float-nan", program([
                [102, 0, 0, 0], [102, 0, 0, 0], [204], [802],
                [701], [705], [505]]), trap_code="R009")
            lx_crafted("trap-float-inf", program([
                [102, 0, 1, 0], [102, 0, 0, 0], [204], [802],
                [701], [705], [505]]), trap_code="R009")
            lx_crafted("trap-float-2pow63", program([
                [102, 0, 9223372036854775808, 0], [802],
                [701], [705], [505]]), trap_code="R009")

            # Regression (iteration 24 fuzz): native call depth
            # traps R004 at 256 frames like the interpreter.
            # Deep recursion once segfaulted the native binary.
            lx_crafted("trap-call-depth",
                "1001 3 1 2 0 0 0 0 0\n"
                "2001 1 0 0 1 1 5\n"
                "101 0 1\n503 2 1\n701\n705\n505\n2999\n"
                "2001 2 1 1 0 1 1 3\n"
                "101 0 1\n503 2 1\n504\n2999\n",
                trap_code="R004")

            # Traps: nonzero exit with the same message.
            lx_crafted("trap-overflow", program([
                push_int(9223372036854775807), push_int(1),
                [201], [701], [705], [505]]), trap_code="R003")
            lx_crafted("trap-divzero", program([
                [709], [105], push_int(1), [107], [204],
                [701], [705], [505]], effects=3),
                effects="3", inp="0\n", trap_code="R002")
            lx_crafted("trap-bounds", program([
                push_int(2), [601], [402, 0],
                [401, 0], push_int(5), [602],
                [701], [705], [402, 0], [404, 0], [505]], locals_=1),
                trap_code="R006")
            lx_crafted("trap-contract", program([
                [709], [105], [813, 0, 0, 0, 10],
                [701], [705], [505]], effects=3),
                effects="3", inp="42\n", trap_code="R023")

            # Unknown target names all four.
            got = run(["emit-bin", "--target", "plan9",
                       str(ROOT / "examples" / "hello.machina"),
                       str(lx_dir / "plan9")])
            check("emit-bin unknown target names four",
                  got.returncode != 0 and "E302" in got.stderr
                  and "linux-x64" in got.stderr, got.stderr)


        # Fuzz: mutated programs must never crash the tool. Any exit
        # code 0, 1 or 2 is fine; a signal is a security bug.
        rng = random.Random(20261231)
        seeds = [(ROOT / "examples" / f"{name}.machina").read_bytes()
                 for name in expected]
        crashes = 0
        for trial in range(300):
            data = bytearray(rng.choice(seeds))
            for _ in range(rng.randint(1, 8)):
                if data:
                    data[rng.randrange(len(data))] = rng.randrange(256)
            mutant = tmp / "mutant.machina"
            mutant.write_bytes(bytes(data))
            for args in (["check", str(mutant)],
                         ["run", "--max-steps", "100000", str(mutant)],
                         ["explain", str(mutant)]):
                result = run(args)
                if result.returncode not in (0, 1, 2):
                    crashes += 1
        check("fuzz mutations never crash", crashes == 0,
              f"{crashes} crashes in 300 mutants")

        # Iteration 25: string, math, and set power. Every crafted
        # program runs in the interpreter and as a linux-x64 native
        # binary; stdout and exit code must match exactly.
        def push_str(text):
            return [104, len(text)] + [ord(ch) for ch in text]

        def push_float(mantissa, scale=0, sign=0):
            return [102, sign, mantissa, scale]

        def power_diff(name, text, want=None):
            path = tmp / f"{name}.machina"
            path.write_text(text)
            sealed = run(["seal", str(path)])
            if sealed.returncode != 0:
                check(name, False, sealed.stderr)
                return None
            interp = run(["run", str(path)])
            native_path = tmp / f"{name}.native"
            emitted = run(["emit-bin", "--target", "linux-x64",
                           str(path), str(native_path)])
            native = None
            if emitted.returncode == 0 and native_path.exists():
                native = subprocess.run([str(native_path)],
                                        capture_output=True,
                                        text=True, errors="replace")
            ok = (native is not None
                  and interp.stdout == native.stdout
                  and interp.returncode == native.returncode
                  and (want is None or interp.stdout == want))
            check(name, ok,
                  f"interp rc={interp.returncode} {interp.stdout!r} "
                  f"{interp.stderr!r}; native "
                  f"{native.returncode if native else None} "
                  f"{native.stdout if native else None!r} "
                  f"{emitted.stderr!r}")
            return path

        body = []
        def add(*ins):
            body.extend(ins)
        def show_str():
            add([704], [105], [705])
        def show_int():
            add([701], [705])
        def show_bool():
            add([703], [705])
        # Trim, slice with clamping and Unicode, find, affixes.
        add(push_str(" \t Hello, Machina world \n"), [654])
        show_str(); add([105])
        add(push_str("héllo world"), push_int(1), push_int(4), [650])
        show_str(); add([105])
        add(push_str("héllo"), push_int(-5), push_int(99), [650])
        show_str(); add([105])
        add(push_str("hello"), push_int(3), push_int(1), [650])
        show_str(); add([105])
        add(push_str("\u00a0x\u00a0"), [654])
        show_str(); add([105])
        for text, needle in (("héllo world", "world"),
                             ("hello", "z"), ("hello", ""),
                             ("hi", "hello")):
            add(push_str(text), push_str(needle), [651])
            show_int(); add([105], [105])
        for text, needle, opcode in (("hello", "he", 652),
                                     ("hello", "", 652),
                                     ("hello", "lo", 653),
                                     ("hello", "hello!", 653)):
            add(push_str(text), push_str(needle), [opcode])
            show_bool(); add([105], [105])
        add(push_str("aBc9é"), [655]); show_str(); add([105])
        add(push_str("aBc9É"), [656]); show_str(); add([105])
        for text in ("-42", "+7", "-9223372036854775808",
                     "9223372036854775808", "12x", "", " 12"):
            add(push_str(text), [657])
            show_bool(); show_int(); add([105])
        for text in ("2.5e2", ".5", "inf", "-inf", "nan", "+inf",
                     "1e999", "0e999999", "-1e-999", "1.5x",
                     "0x10", "1_000", "12345678901234567890",
                     "0.12345678901234567890"):
            add(push_str(text), [658])
            show_bool(); add([702], [705], [105])
        add(push_float(15, 1), [659]); show_str()
        add(push_float(1, 10), [659]); show_str()
        add(push_float(0, 0, 1), [659]); show_str()
        add(push_str("ab"), push_int(3), [660])
        show_str(); add([105])
        add(push_str("ab"), push_int(0), [660])
        show_str(); add([105])
        add(push_str(""), push_int(1000000000000), [660])
        show_str(); add([105])
        for text, old, new in (("aaa", "aa", "b"),
                               ("hello", "", "x"),
                               ("hello world hello", "hello", "hi"),
                               ("héllo", "é", "e"),
                               ("aaaa", "aa", "")):
            add(push_str(text), push_str(old), push_str(new), [661])
            show_str(); add([105], [105], [105])
        add([505])
        power_diff("power strings native parity", program(body),
                   "Hello, Machina world\néll\nhéllo\n\n"
                   "\u00a0x\u00a0\n6\n-1\n0\n-1\n"
                   "true\ntrue\ntrue\nfalse\nABC9é\nabc9É\n"
                   "true\n-42\ntrue\n7\ntrue\n-9223372036854775808\n"
                   "false\n0\nfalse\n0\nfalse\n0\nfalse\n0\n"
                   "true\n250\ntrue\n0.5\ntrue\ninf\ntrue\n-inf\n"
                   "true\nnan\nfalse\n0\nfalse\n0\ntrue\n0\n"
                   "true\n-0\nfalse\n0\nfalse\n0\nfalse\n0\n"
                   "true\n1.23456789012346e+19\n"
                   "true\n0.123456789012346\n"
                   "1.5\n1e-10\n-0\nababab\n\n\nba\nhello\n"
                   "hi world hi\nhello\n\n")

        # Hostile string sizes trap R017 on both backends.
        for name, bad_body in (
                ("repeat negative traps",
                 [push_str("ab"), push_int(-1), [660], [105],
                  [105], [505]]),
                ("repeat huge traps",
                 [push_str("abcd"), push_int(30000000), [660],
                  [105], [105], [505]]),
                ("replace huge traps",
                 [push_str("a"), push_int(100000), [660], [107],
                  [105], push_str("a"), push_str("b"),
                  push_int(2000), [660], [107], [105], [661],
                  [105], [105], [105], [105], [505]])):
            path = tmp / (name.replace(" ", "-") + ".machina")
            path.write_text(program(bad_body))
            run(["seal", str(path)])
            interp = run(["run", str(path)])
            native_path = tmp / (name.replace(" ", "-") + ".native")
            run(["emit-bin", "--target", "linux-x64", str(path),
                 str(native_path)])
            native = subprocess.run([str(native_path)],
                                    capture_output=True, text=True,
                                    errors="replace")
            check(name,
                  interp.returncode != 0 and native.returncode != 0
                  and "R017" in interp.stderr
                  and "R017" in native.stderr,
                  f"{interp.returncode} {interp.stderr!r} "
                  f"{native.returncode} {native.stderr!r}")

        # Sets: basics, growth, tombstone reuse, clone, record
        # nesting. The loop adds 2000 values, removes the even
        # ones, then adds 2000 fresh values, which forces growth
        # past tombstones on both backends.
        body = [push_int(0), [670], [402, 0]]
        def set_loop(limit, action):
            # local1 counts 0..limit-1; action uses local1 value.
            start = len(body)
            body.extend([push_int(0), [402, 1]])
            loop_at = len(body)
            body.extend([[401, 1], push_int(limit), [303],
                         [502, 0]])
            jump_at = len(body) - 1
            body.extend(action)
            body.extend([[401, 1], push_int(1), [201], [402, 1],
                         [501, loop_at]])
            body[jump_at] = [502, len(body)]
            return start
        set_loop(2000, [[401, 0], [401, 1], [671], [105],
                        [402, 0]])
        body.extend([[401, 0], [674], [701], [705], [402, 0]])
        set_loop(1000, [[401, 0], [401, 1], push_int(2), [203],
                        [672], [105], [402, 0]])
        body.extend([[401, 0], [674], [701], [705], [402, 0]])
        set_loop(2000, [[401, 0], [401, 1], push_int(5000),
                        [201], [671], [105], [402, 0]])
        body.extend([[401, 0], [674], [701], [705], [402, 0]])
        for probe in (1, 2, 5001, 6999, 7000):
            body.extend([[401, 0], push_int(probe), [673],
                         [703], [705], [402, 0]])
        body.extend([[401, 0], [108], [402, 2], [402, 0],
                     [401, 0], push_int(424242), [671], [105],
                     [402, 0],
                     [401, 2], push_int(424242), [673], [703],
                     [705], [402, 2],
                     [401, 0], [675], [674], [701], [705],
                     [402, 0],
                     [404, 0], [404, 2], [505]])
        power_diff("power sets growth tombstones clone",
                   program(body, locals_=3),
                   "2000\n1000\n3000\ntrue\nfalse\ntrue\ntrue\n"
                   "false\nfalse\n0\n")

        # Set nested in a record: clone the record, split it,
        # mutate the split set, prove the original is unchanged.
        body = [push_int(0), [670], push_int(11), [671], [105],
                [620, 1], [402, 0],
                [401, 0], [108], [402, 1], [402, 0],
                [401, 0], [623], push_int(22), [671], [105],
                [674], [701], [705], [105],
                [401, 1], [623], push_int(22), [673], [703],
                [705], [105],
                [505]]
        power_diff("power set in record clone split",
                   program(body, locals_=2,
                           shapes=((1, (13,)),)),
                   "2\nfalse\n")

        # Set capacity hint traps R018 on both backends.
        for hint in (-1, 100000001):
            path = tmp / f"set-cap-{hint}.machina"
            path.write_text(program([push_int(hint), [670], [105],
                                     [505]]))
            run(["seal", str(path)])
            interp = run(["run", str(path)])
            native_path = tmp / f"set-cap-{hint}.native"
            run(["emit-bin", "--target", "linux-x64", str(path),
                 str(native_path)])
            native = subprocess.run([str(native_path)],
                                    capture_output=True, text=True,
                                    errors="replace")
            check(f"set capacity {hint} traps R018",
                  interp.returncode != 0 and native.returncode != 0
                  and "R018" in interp.stderr
                  and "R018" in native.stderr,
                  f"{interp.stderr!r} {native.stderr!r}")

        # Math: exact parity program, then accuracy against the
        # Python math library as the libm reference.
        body = []
        def unary(mantissa, scale, sign, opcode):
            body.extend([push_float(mantissa, scale, sign),
                         [opcode], [702], [705]])
        def binary(a, b, opcode):
            body.extend([push_float(*a), push_float(*b), [opcode],
                         [702], [705]])
        body.extend([push_int(-42), [820], [701], [705],
                     push_int(3), push_int(-7), [822], [701], [705],
                     push_int(3), push_int(-7), [823], [701], [705]])
        unary(5, 0, 1, 821)
        unary(15, 1, 1, 826)
        unary(15, 1, 1, 827)
        unary(25, 1, 1, 828)
        unary(25, 1, 0, 828)
        unary(29, 1, 1, 829)
        unary(2, 0, 0, 830)
        unary(1, 0, 1, 830)
        unary(0, 0, 1, 830)
        unary(1, 0, 0, 831)
        unary(1, 0, 0, 832)
        unary(1000000, 0, 0, 831)
        unary(1000000, 0, 0, 832)
        unary(1, 0, 0, 834)
        unary(1000, 0, 0, 834)
        unary(1000, 0, 1, 834)
        unary(2718281828459045, 15, 0, 835)
        unary(0, 0, 0, 835)
        unary(1, 0, 1, 835)
        binary((0, 0, 0), (0, 0, 1), 824)
        binary((0, 0, 0), (0, 0, 1), 825)
        binary((1, 0, 0), (1, 0, 0), 833)
        binary((1, 0, 1), (1, 0, 1), 833)
        binary((0, 0, 0), (1, 0, 1), 833)
        binary((2, 0, 0), (10, 0, 0), 836)
        binary((2, 0, 0), (5, 1, 0), 836)
        binary((8, 0, 0), (3333333333333333, 16, 0), 836)
        binary((2, 0, 1), (3, 0, 0), 836)
        binary((2, 0, 1), (5, 1, 0), 836)
        binary((0, 0, 0), (0, 0, 0), 836)
        binary((0, 0, 1), (3, 0, 0), 836)
        body.append([505])
        power_diff("power math native parity", program(body))

        # Abs of the smallest int traps R003 on both backends.
        path = tmp / "abs-min.machina"
        path.write_text(program([
            push_str("-9223372036854775808"), [657], [105],
            [107], [105], [820], [701], [705], [505]]))
        run(["seal", str(path)])
        interp = run(["run", str(path)])
        native_path = tmp / "abs-min.native"
        run(["emit-bin", "--target", "linux-x64", str(path),
             str(native_path)])
        native = subprocess.run([str(native_path)],
                                capture_output=True, text=True,
                                errors="replace")
        check("abs int min traps R003",
              interp.returncode != 0 and native.returncode != 0
              and "R003" in interp.stderr
              and "R003" in native.stderr,
              f"{interp.stderr!r} {native.stderr!r}")

        # Accuracy: deterministic samples through the interpreter,
        # compared with Python math. Inputs pass through parse
        # float with 16 significant digits and output through the
        # 15 digit print form, so tolerances sit above that
        # quantization, which dominates for large sin and cos
        # inputs and for exp.
        import math as _math
        rng_math = random.Random(20261231)
        samples = []
        for _ in range(40):
            samples.append(rng_math.uniform(-1000000, 1000000))
        for _ in range(40):
            samples.append(rng_math.uniform(-700, 700))
        body = []
        for value in samples:
            body.extend([push_str(repr(value)), [658], [105],
                         [107], [105], [831], [702], [705]])
        for value in samples:
            body.extend([push_str(repr(value)), [658], [105],
                         [107], [105], [832], [702], [705]])
        exp_values = [rng_math.uniform(-700, 700)
                      for _ in range(40)]
        for value in exp_values:
            body.extend([push_str(repr(value)), [658], [105],
                         [107], [105], [834], [702], [705]])
        log_values = [10 ** rng_math.uniform(-300, 300)
                      for _ in range(40)]
        for value in log_values:
            body.extend([push_str(repr(value)), [658], [105],
                         [107], [105], [835], [702], [705]])
        atan_pairs = [(rng_math.uniform(-1000, 1000),
                       rng_math.uniform(-1000, 1000))
                      for _ in range(40)]
        for y, x in atan_pairs:
            body.extend([push_str(repr(y)), [658], [105],
                         [107], [105],
                         push_str(repr(x)), [658], [105],
                         [107], [105],
                         [833], [702], [705]])
        pow_pairs = [(10 ** rng_math.uniform(-10, 10),
                      rng_math.uniform(-10, 10))
                     for _ in range(40)]
        for x, y in pow_pairs:
            body.extend([push_str(repr(x)), [658], [105],
                         [107], [105],
                         push_str(repr(y)), [658], [105],
                         [107], [105],
                         [836], [702], [705]])
        body.append([505])
        path = tmp / "math-accuracy.machina"
        path.write_text(program(body))
        run(["seal", str(path)])
        got = run(["run", str(path)])
        lines = got.stdout.strip().split("\n")
        worst = {"sin": 0.0, "cos": 0.0, "exp": 0.0, "log": 0.0,
                 "atan2": 0.0, "pow": 0.0}
        if len(lines) == 320:
            at = 0
            for value in samples:
                worst["sin"] = max(
                    worst["sin"],
                    abs(float(lines[at]) - _math.sin(value)))
                at += 1
            for value in samples:
                worst["cos"] = max(
                    worst["cos"],
                    abs(float(lines[at]) - _math.cos(value)))
                at += 1
            for value in exp_values:
                want = _math.exp(value)
                worst["exp"] = max(
                    worst["exp"],
                    abs(float(lines[at]) - want) / want)
                at += 1
            for value in log_values:
                want = _math.log(value)
                worst["log"] = max(
                    worst["log"],
                    abs(float(lines[at]) - want)
                    / max(1.0, abs(want)))
                at += 1
            for y, x in atan_pairs:
                worst["atan2"] = max(
                    worst["atan2"],
                    abs(float(lines[at]) - _math.atan2(y, x)))
                at += 1
            for x, y in pow_pairs:
                want = x ** y
                worst["pow"] = max(
                    worst["pow"],
                    abs(float(lines[at]) - want) / want)
                at += 1
        check("math accuracy vs libm",
              len(lines) == 320
              and worst["sin"] < 2e-10 and worst["cos"] < 2e-10
              and worst["exp"] < 2e-13 and worst["log"] < 1e-13
              and worst["atan2"] < 1e-14
              and worst["pow"] < 1e-11,
              f"lines {len(lines)} worst {worst}")
        print("math accuracy worst:", worst)

        # Checker rejections E270 to E284 and set equality.
        reject_cases = [
            ("slice wrong type", [push_int(1), push_int(0),
                                  push_int(1), [650], [105],
                                  [105], [505]], "E270"),
            ("find wrong type", [push_str("a"), push_int(1),
                                 [651], [105], [105], [105],
                                 [505]], "E271"),
            ("trim wrong type", [push_int(1), [654], [105],
                                 [105], [505]], "E272"),
            ("parse wrong type", [push_int(1), [657], [105],
                                  [105], [105], [505]], "E273"),
            ("float to string wrong type",
             [push_int(1), [659], [105], [505]], "E274"),
            ("repeat wrong type", [push_str("a"), push_str("b"),
                                   [660], [105], [105], [505]],
             "E275"),
            ("replace wrong type",
             [push_str("a"), push_str("b"), push_int(1), [661],
              [105], [105], [105], [105], [505]], "E276"),
            ("set new wrong type", [push_str("a"), [670], [105],
                                    [505]], "E277"),
            ("set add wrong type", [push_int(0), [670],
                                    push_str("a"), [671], [105],
                                    [105], [505]], "E278"),
            ("set len wrong type", [push_int(1), [674], [105],
                                    [105], [505]], "E279"),
            ("set clear wrong type", [push_int(1), [675], [105],
                                      [505]], "E280"),
            ("abs int wrong type", [push_float(1), [820], [105],
                                    [505]], "E281"),
            ("min int wrong type", [push_int(1), push_float(1),
                                    [822], [105], [505]], "E282"),
            ("sin wrong type", [push_int(1), [831], [105],
                                [505]], "E283"),
            ("pow wrong type", [push_float(1), push_int(1),
                                [836], [105], [505]], "E284"),
            ("set equality rejected",
             [push_int(0), [670], push_int(0), [670], [301],
              [105], [105], [105], [505]], "E"),
        ]
        for name, bad_body, code in reject_cases:
            expect_seal_reject(tmp, name, program(bad_body), code)

        # Emit-asm refuses the new power by name; emit-bin takes
        # it on every target. Windows set programs carry the
        # bcrypt import for the hash seed.
        power_path = power_diff(
            "power all ops emit targets",
            program([push_str(" Hello "), [654], [704], [105],
                     [705], [105],
                     push_float(1), [831], [702], [705],
                     push_int(0), [670], push_int(3), [671],
                     [703], [705], [674], [701], [705], [105],
                     [505]]),
            "Hello\n0.841470984807897\ntrue\n1\n")
        if power_path is not None:
            asm_out = tmp / "power-asm.s"
            got = run(["emit-asm", "--target", "linux-arm64",
                       str(power_path), str(asm_out)])
            check("emit-asm refuses string math set power",
                  got.returncode != 0
                  and ("STRING_TRIM" in got.stderr
                       or "SIN" in got.stderr
                       or "SET_NEW" in got.stderr),
                  got.stderr)
            for target in ("linux-arm64", "macos-arm64",
                           "windows-x64"):
                out = tmp / f"power-{target}.bin"
                got = run(["emit-bin", "--target", target,
                           str(power_path), str(out)])
                check(f"emit-bin power {target}",
                      got.returncode == 0 and out.exists()
                      and out.stat().st_size > 0, got.stderr)
            win_data = (tmp / "power-windows-x64.bin").read_bytes()
            check("windows set program imports bcrypt",
                  b"bcrypt.dll" in win_data
                  and b"BCryptGenRandom" in win_data)
            explained = run(["explain", str(power_path)])
            check("explain power no unknown",
                  explained.returncode == 0
                  and "unknown" not in explained.stdout.lower(),
                  explained.stdout + explained.stderr)
            verified = run(["verify", str(power_path)])
            check("verify power native parity",
                  verified.returncode == 0
                  and "PASS" in verified.stdout,
                  verified.stdout + verified.stderr)



        # Iteration 26: statistics and calculus. Crafted programs
        # run in the interpreter and as linux-x64 native binaries
        # through power_diff; stdout must match exactly, and the
        # numbers must match Python statistics and known calculus
        # values within the stated error.
        import math as _math2
        import statistics as _stats

        def multi_program(funcs, entry=1):
            lines = [f"1001 3 {entry} {len(funcs)} 0 0 0 0 0", ""]
            for fid, params, locals_, ret, effects, fbody in funcs:
                header = [2001, fid, len(params)] + list(params) + \
                    [locals_, ret, effects, len(fbody)]
                lines.append(" ".join(map(str, header)))
                lines += ["  " + " ".join(map(str, ins))
                          for ins in fbody]
                lines.append("2999")
            return "\n".join(lines) + "\n"

        def farray_body(values):
            out = [push_int(0), [640]]
            for v in values:
                if v and isinstance(v[0], list):
                    out += v
                else:
                    out.append(v)
                out.append([644])
            return out

        def pf(v):
            sign = 1 if v < 0 else 0
            text = repr(abs(float(v)))
            if "." in text:
                whole, frac = text.split(".")
                return [102, sign, int(whole + frac), len(frac)]
            return [102, sign, int(text), 0]

        nan_ins = [push_float(0), push_float(0), [204]]
        inf_ins = [push_float(1), push_float(0), [204]]

        # Empty and single-element arrays, every float statistic.
        body = []
        body += farray_body([])
        for op in range(840, 852):
            if op == 850:
                body.append(pf(50))
            body += [[op], [703], [705], [702], [705]]
        body += [[105]]
        body += farray_body([pf(7)])
        for op in range(840, 852):
            if op == 850:
                body.append(pf(50))
            body += [[op], [703], [705], [702], [705]]
        body += [[105], [505]]
        empty_want = "false\n0\n" * 12
        single_want = ("true\n7\ntrue\n7\ntrue\n7\ntrue\n7\n"
                       "true\n0\ntrue\n0\nfalse\n0\ntrue\n0\n"
                       "false\n0\ntrue\n7\ntrue\n7\ntrue\n7\n")
        power_diff("stats empty and single", program(body),
                   empty_want + single_want)

        # NaN refuses every float statistic; infinity is allowed
        # where order defines the answer and refused where sums
        # would be undefined. Median must not mutate its array.
        body = []
        body += farray_body([pf(1), nan_ins, pf(3)])
        for op in (840, 841, 842, 845, 849, 851):
            body += [[op], [703], [705], [702], [705]]
        body += [[105]]
        body += farray_body([pf(1), inf_ins, pf(3)])
        for op in (840, 841, 842, 843, 844, 845, 849, 851):
            body += [[op], [703], [705], [702], [705]]
        body += [[105]]
        body += farray_body([pf(3), pf(1), pf(2)])
        body += [[849], [703], [705], [702], [705]]
        for index in range(3):
            body += [push_int(index), [641], [702], [705]]
        body += [[105]]
        # Mode tie answers the smallest most frequent value.
        body += farray_body([pf(2), pf(1), pf(2), pf(1), pf(3)])
        body += [[851], [703], [705], [702], [705], [105]]
        # Hostile percentiles.
        body += farray_body([pf(1), pf(2), pf(3)])
        for percent in (pf(-1), pf(101), nan_ins, pf(0), pf(100)):
            if percent and isinstance(percent[0], list):
                body += percent
            else:
                body.append(percent)
            body += [[850], [703], [705], [702], [705]]
        body += [[105], [505]]
        power_diff("stats nan inf median mode percentile",
                   program(body),
                   "false\n0\n" * 6
                   + "true\ninf\nfalse\n0\ntrue\n1\ntrue\ninf\n"
                     "true\ninf\nfalse\n0\ntrue\n3\ntrue\n1\n"
                   + "true\n2\n3\n1\n2\n"
                   + "true\n1\n"
                   + "false\n0\nfalse\n0\nfalse\n0\n"
                     "true\n1\ntrue\n3\n")

        # Correlation and regression: unequal lengths, constant
        # arrays, and a known line.
        body = []
        body += farray_body([pf(1), pf(2), pf(3)])
        body += farray_body([pf(1), pf(2)])
        body += [[852], [703], [705], [702], [705]]
        body += [[853], [703], [705], [702], [705],
                 [702], [705], [105], [105]]
        body += farray_body([pf(2), pf(2), pf(2)])
        body += farray_body([pf(1), pf(2), pf(3)])
        body += [[852], [703], [705], [702], [705]]
        body += [[853], [703], [705], [702], [705],
                 [702], [705], [105], [105]]
        body += farray_body([pf(1), pf(2), pf(3), pf(4)])
        body += farray_body([pf(3), pf(5), pf(7), pf(9)])
        body += [[852], [703], [705], [702], [705]]
        body += [[853], [703], [705], [702], [705],
                 [702], [705], [105], [105], [505]]
        power_diff("stats correlation regression", program(body),
                   "false\n0\nfalse\n0\n0\n"
                   "false\n0\nfalse\n0\n0\n"
                   "true\n1\ntrue\n1\n2\n")

        # Int statistics: empty, overflow sum and range answer
        # ok false, never a trap.
        body = []
        body += [push_int(0), [601]]
        for op in range(854, 859):
            body += [[op], [703], [705]]
            body += [[702], [705]] if op == 855 else [[701], [705]]
        body += [[105]]
        body += [push_int(0), [601],
                 push_int(9223372036854775807), [615],
                 push_int(1), [615]]
        body += [[854], [703], [705], [701], [705]]
        body += [[858], [703], [705], [701], [705], [105]]
        body += [push_int(0), [601],
                 push_int(9223372036854775807), [615],
                 push_int(-9223372036854775807), push_int(1), [202], [615]]
        body += [[858], [703], [705], [701], [705], [105], [505]]
        power_diff("stats int empty overflow", program(body),
                   "false\n0\n" * 5
                   + "false\n0\ntrue\n9223372036854775806\n"
                   + "false\n0\n")

        # Accuracy against the Python statistics module.
        data = [2.0, 4.0, 4.0, 4.0, 5.0, 5.0, 7.0, 9.0]
        body = []
        body += farray_body([pf(v) for v in data])
        for op in (840, 841, 845, 846, 847, 848, 849):
            body += [[op], [105], [702], [705]]
        body += [pf(25), [850], [105], [702], [705]]
        body += [pf(75), [850], [105], [702], [705]]
        body += [[105], [505]]
        path = tmp / "stats-accuracy.machina"
        path.write_text(program(body))
        run(["seal", str(path)])
        got = run(["run", str(path)])
        lines = got.stdout.splitlines()
        want = [sum(data), _stats.mean(data),
                _stats.pvariance(data), _stats.variance(data),
                _stats.pstdev(data), _stats.stdev(data),
                _stats.median(data), 4.0, 5.5]
        check("stats accuracy vs python statistics",
              len(lines) == len(want) and all(
                  abs(float(a) - b) < 1e-12
                  for a, b in zip(lines, want)),
              f"{lines} vs {want}")

        # Calculus functions: sin, cube, x squared plus y
        # squared, (x - 2) squared, derivative of sin as its own
        # function for the second derivative.
        sin_fn = (2, [2], 1, 2, 0, [[401, 0], [831], [504]])
        cube_fn = (4, [2], 1, 2, 0,
                   [[401, 0], [401, 0], [203], [401, 0], [203],
                    [504]])
        exp_fn = (6, [2], 1, 2, 0, [[401, 0], [834], [504]])
        quad_fn = (3, [9], 3, 2, 0,
                   [[401, 0], push_int(0), [641], [402, 1],
                    push_int(1), [641], [402, 2], [105],
                    [401, 1], [401, 1], [203],
                    [401, 2], [401, 2], [203], [201], [504]])
        sq_fn = (5, [2], 2, 2, 0,
                 [[401, 0], pf(2), [202], [402, 1],
                  [401, 1], [401, 1], [203], [504]])
        dsin_fn = (7, [2], 1, 2, 0, [[401, 0], [860, 2], [504]])
        body = []
        body += [pf(1), [860, 2], [702], [705]]
        body += [pf(2), [860, 4], [702], [705]]
        body += [pf(1), [860, 6], [702], [705]]
        body += [pf(1), [860, 7], [702], [705]]
        body += farray_body([pf(3), pf(4)])
        body += [push_int(0), [861, 3], [703], [705],
                 [702], [705]]
        body += [push_int(1), [861, 3], [703], [705],
                 [702], [705]]
        body += [push_int(-1), [861, 3], [703], [705],
                 [702], [705]]
        body += [push_int(2), [861, 3], [703], [705],
                 [702], [705]]
        body += [[862, 3], [703], [705],
                 push_int(0), [641], [702], [705],
                 push_int(1), [641], [702], [705],
                 [105], [105]]
        # Caller point unchanged after partial and gradient.
        body += farray_body([pf(3), pf(4)])
        body += [[862, 3], [105], [105],
                 push_int(0), [641], [702], [705],
                 push_int(1), [641], [702], [705], [105]]
        body += [pf(0), [102, 0, 314159265358979, 14],
                 push_int(1000), [863, 2], [703], [705],
                 [702], [705]]
        body += [pf(0), pf(1), push_int(100), [863, 4],
                 [703], [705], [702], [705]]
        # Hostile integral requests: odd, zero, huge, negative.
        for steps in (3, 0, 1000002, -2):
            body += [pf(0), pf(1), push_int(steps), [863, 2],
                     [703], [705], [702], [705]]
        body += [pf(3), pf(4), [864, 2], [703], [705],
                 [702], [705]]
        body += [pf(0), pf(1), [864, 4], [703], [705],
                 [702], [705]]
        body += [pf(4), pf(3), [864, 2], [703], [705],
                 [702], [705]]
        body += [pf(0), pf(5), [865, 5], [703], [705],
                 [702], [705]]
        body += [pf(5), pf(0), [865, 5], [703], [705],
                 [702], [705], [505]]
        calc_text = multi_program(
            [(1, [], 0, 0, 1, body), sin_fn, quad_fn, cube_fn,
             sq_fn, exp_fn, dsin_fn])
        calc_path = power_diff("calculus native parity", calc_text)
        if calc_path is not None:
            got = run(["run", str(calc_path)])
            lines = got.stdout.splitlines()
            numeric = [float(x) for x in lines
                       if x not in ("true", "false")]
            check("calculus accuracy vs known values",
                  abs(numeric[0] - _math2.cos(1)) < 1e-10
                  and abs(numeric[1] - 12) < 1e-9
                  and abs(numeric[2] - _math2.e) < 1e-10
                  and abs(numeric[3] + _math2.sin(1)) < 1e-7
                  and abs(numeric[4] - 6) < 1e-9
                  and abs(numeric[5] - 8) < 1e-9
                  and numeric[6] == 0 and numeric[7] == 0
                  and abs(numeric[8] - 6) < 1e-9
                  and abs(numeric[9] - 8) < 1e-9
                  and numeric[10] == 3 and numeric[11] == 4
                  and abs(numeric[12] - 2) < 1e-9
                  and abs(numeric[13] - 0.25) < 1e-12
                  and numeric[14:18] == [0, 0, 0, 0]
                  and abs(numeric[18] - _math2.pi) < 1e-12
                  and numeric[19] == 0 and numeric[20] == 0
                  and abs(numeric[21] - 2) < 1e-9
                  and numeric[22] == 0,
                  f"{lines}")
            explained = run(["explain", str(calc_path)])
            check("explain calculus no unknown",
                  explained.returncode == 0
                  and "unknown" not in explained.stdout.lower()
                  and "derivative of function2" in explained.stdout
                  and "gradient of function3" in explained.stdout,
                  explained.stdout + explained.stderr)
            verified = run(["verify", str(calc_path)])
            check("verify calculus native parity",
                  verified.returncode == 0
                  and "PASS" in verified.stdout,
                  verified.stdout + verified.stderr)
            asm_out = tmp / "calculus-asm.s"
            got_asm = run(["emit-asm", "--target", "linux-arm64",
                           str(calc_path), str(asm_out)])
            check("emit-asm refuses calculus by name",
                  got_asm.returncode != 0
                  and "E300" in got_asm.stderr
                  and "DERIVATIVE" in got_asm.stderr,
                  got_asm.stderr)
            for target in ("linux-arm64", "macos-arm64",
                           "windows-x64"):
                out = tmp / f"calculus-{target}.bin"
                got_bin = run(["emit-bin", "--target", target,
                               str(calc_path), str(out)])
                check(f"emit-bin calculus {target}",
                      got_bin.returncode == 0 and out.exists()
                      and out.stat().st_size > 0, got_bin.stderr)
            # Instruction budget is shared with calculus calls.
            budgeted = run(["run", "--max-steps", "50",
                            str(calc_path)])
            check("calculus shares instruction budget",
                  budgeted.returncode != 0
                  and "R001" in budgeted.stderr,
                  budgeted.stderr)
            # Sorted copy counts one allocation: a tiny budget
            # refuses the median in the interpreter.
            med_body = []
            med_body += farray_body([pf(3), pf(1), pf(2)])
            med_body += [[849], [105], [702], [705], [105], [505]]
            med_path = tmp / "stats-alloc.machina"
            med_path.write_text(program(med_body))
            run(["seal", str(med_path)])
            alloc = run(["run", "--max-allocs", "1",
                         str(med_path)])
            check("median sorted copy counts allocation",
                  alloc.returncode != 0
                  and "R011" in alloc.stderr, alloc.stderr)

        # Recursive derivative traps R004 on both backends.
        rec_fn = (2, [2], 1, 2, 0, [[401, 0], [860, 2], [504]])
        rec_text = multi_program(
            [(1, [], 0, 0, 1,
              [pf(1), [860, 2], [702], [705], [505]]), rec_fn])
        rec_path = tmp / "calculus-depth.machina"
        rec_path.write_text(rec_text)
        run(["seal", str(rec_path)])
        interp = run(["run", str(rec_path)])
        native_path = tmp / "calculus-depth.native"
        run(["emit-bin", "--target", "linux-x64", str(rec_path),
             str(native_path)])
        native = subprocess.run([str(native_path)],
                                capture_output=True, text=True,
                                errors="replace")
        check("recursive derivative depth trap",
              interp.returncode != 0 and native.returncode != 0
              and "R004" in interp.stderr
              and "R004" in native.stderr,
              f"{interp.stderr!r} {native.stderr!r}")
        # Checker rejections E285 to E292.
        loud_fn = (2, [2], 1, 2, 1,
                   [[401, 0], [702], [705], [401, 0], [504]])
        wrong_sig_fn = (2, [1], 1, 2, 0, [pf(1), [504]])
        reject26 = [
            ("farray stat wrong type",
             program([push_int(1), [841], [105], [105], [505]]),
             "E285"),
            ("percentile wrong type",
             program(farray_body([pf(1)]) + [push_int(50), [850],
                     [105], [105], [105], [505]]),
             "E286"),
            ("correlation wrong type",
             program(farray_body([pf(1)]) + [push_int(1), [852],
                     [105], [105], [105], [105], [505]]),
             "E287"),
            ("array stat wrong type",
             program([pf(1), [854], [105], [105], [505]]),
             "E288"),
            ("calculus unknown function",
             program([pf(1), [860, 99], [105], [505]]),
             "E289"),
            ("calculus wrong signature",
             multi_program([(1, [], 0, 0, 1,
                             [pf(1), [860, 2], [105], [505]]),
                            wrong_sig_fn]),
             "E290"),
            ("calculus undeclared effects",
             multi_program([(1, [], 0, 0, 0,
                             [pf(1), [860, 2], [105], [505]]),
                            loud_fn]),
             "E291"),
            ("calculus wrong stack type",
             multi_program([(1, [], 0, 0, 1,
                             [push_int(1), [860, 2], [105], [505]]),
                            sin_fn]),
             "E292"),
        ]
        for name, text, code in reject26:
            expect_seal_reject(tmp, name, text, code)


        # Iteration 27: CLI power. Args and env reuse the input
        # effect, dirs stay inside confinement under the file
        # effect, JSON is strict text access, dates are pure
        # arithmetic. Interpreter and linux-x64 native must agree
        # on stdout, stderr, and exit code.
        import datetime as _dt
        import json as _json

        def cli_diff(name, body, effects=23, args=(), env_extra=None,
                     want=None, want_err=None):
            path = tmp / f"{name}.machina"
            path.write_text(program(body, effects=effects))
            sealed = run(["seal", str(path)])
            if sealed.returncode != 0:
                check(name, False, sealed.stderr)
                return None
            work = tmp / f"{name}-work"
            work.mkdir(exist_ok=True)
            work_native = tmp / f"{name}-work-native"
            work_native.mkdir(exist_ok=True)
            env = dict(os.environ)
            env.pop("MACHINA_TEST_ENV", None)
            if env_extra:
                env.update(env_extra)
            interp = subprocess.run(
                [str(BIN), "run", "--allow-effects", str(effects),
                 "--allow-dir", str(work), str(path), "--",
                 *args],
                capture_output=True, text=True, errors="replace",
                cwd=work, env=env)
            native_path = tmp / f"{name}.native"
            emitted = run(["emit-bin", "--target", "linux-x64",
                           str(path), str(native_path)])
            native = None
            if emitted.returncode == 0 and native_path.exists():
                native = subprocess.run(
                    [str(native_path), *args],
                    capture_output=True, text=True,
                    errors="replace", cwd=work_native, env=env)
            ok = (native is not None
                  and interp.stdout == native.stdout
                  and interp.stderr == native.stderr
                  and interp.returncode == native.returncode
                  and (want is None or interp.stdout == want)
                  and (want_err is None
                       or interp.stderr == want_err))
            check(name, ok,
                  f"interp rc={interp.returncode} "
                  f"{interp.stdout!r} {interp.stderr!r}; native "
                  f"{native.returncode if native else None} "
                  f"{native.stdout if native else None!r} "
                  f"{native.stderr if native else None!r} "
                  f"{emitted.stderr!r}")
            return work

        # Args, env, stderr, exit code path.
        body = []
        body += [[714], [701], [705]]
        body += [push_int(0), [715], [703], [705], [704], [705],
                 [105]]
        body += [push_int(5), [715], [703], [705], [704], [705],
                 [105]]
        body += [push_str("MACHINA_TEST_ENV"), [716], [703], [705],
                 [704], [705], [105], [105]]
        body += [push_str("MACHINA_MISSING_ENV_XYZ"), [716], [703],
                 [705], [704], [705], [105], [105]]
        body += [push_str("err text\n"), [717], [105]]
        body += [push_int(-42), [718]]
        body += [[505]]
        cli_diff("cli args env stderr", body,
                 args=("first", "second"),
                 env_extra={"MACHINA_TEST_ENV": "hello env"},
                 want="2\ntrue\nfirst\nfalse\n\ntrue\nhello env\n"
                      "false\n\n",
                 want_err="err text\n-42")
        # Grant refusal: input and file need explicit grant.
        path = tmp / "cli-grant.machina"
        path.write_text(program([[714], [701], [505]], effects=3))
        run(["seal", str(path)])
        got = run(["run", str(path)])
        check("cli args need input grant",
              got.returncode != 0 and "E200" in got.stderr,
              got.stderr)
        got = run(["run", "--allow-effects", "3", str(path),
                   "--", "x"])
        check("cli args with grant", got.stdout == "1",
              got.stdout + got.stderr)
        # Checker rejections for CLI shapes and effects.
        expect_seal_reject(tmp, "cli arg get type", program([
            push_str("x"), [715], [105], [105], [505]],
            effects=3), "E293")
        expect_seal_reject(tmp, "cli env effect", program([
            push_str("HOME"), [716], [105], [105], [105], [505]],
            effects=1), "E120")
        expect_seal_reject(tmp, "json get type", program([
            push_int(1), push_str("a"), [727], [105], [105],
            [105], [105], [505]], effects=1), "E294")
        expect_seal_reject(tmp, "date format type", program([
            push_str("x"), [736], [105], [105], [505]],
            effects=1), "E295")
        # JSON validity against Python json.
        json_docs = [
            '{"a": [1, 2.5, true, null, "x\\u00e9"]}',
            '[1,2,3]', '"hi"', '42', '-0.5e+10', 'true', 'null',
            '{"a":1,}', '[1,]', '{a:1}', "'single'", '01', '1.',
            '.5', '+1', 'NaN', 'Infinity', '{"a" 1}', '[1 2]',
            '"bad\\x"', '"lone\\ud800"', '"lone\\udc00"',
            '"pair\\ud83d\\ude00"', '', '   ', '{"a":1} extra',
            '[' * 130 + ']' * 130,
        ]
        body = []
        want_lines = []
        for doc in json_docs:
            body += [push_str(doc), [726], [703], [705], [105]]
            if doc in ("NaN", "Infinity", '"lone\\ud800"', '"lone\\udc00"') or len(doc) > 200:
                want_lines.append("false")
                continue
            try:
                _json.loads(doc)
                want_lines.append("true")
            except Exception:
                want_lines.append("false")
        body += [[505]]
        cli_diff("json valid vs python", body, effects=1,
                 want="\n".join(want_lines) + "\n")
        # JSON access: duplicate first wins, nested raw, array.
        doc = ('{"name":"machina","name":"second","n":42,'
               '"ok":true,"tags":["cli","json"],'
               '"nested":{"x":7},"emoji":"\\ud83d\\ude00"}')
        body = []
        for key, op, printer in [
                ("name", 727, [704]), ("n", 728, [702]),
                ("ok", 729, [703]), ("nested", 730, [704]),
                ("emoji", 727, [704]), ("missing", 727, [704]),
                ("n", 727, [704])]:
            body += [push_str(doc), push_str(key), [op], [703],
                     [705], printer, [705]]
            if printer == [704]:
                body += [[105]]
            body += [[105], [105]]
        body += [push_str('["a", 2, {"b":3}]'), [731], [703],
                 [705], [701], [705], [105]]
        body += [push_str('["a", 2, {"b":3}]'), push_int(0),
                 [732], [703], [705], [704], [705], [105], [105]]
        body += [push_str('["a", 2, {"b":3}]'), push_int(1),
                 [733], [703], [705], [702], [705], [105]]
        body += [push_str('["a", 2, {"b":3}]'), push_int(2),
                 [734], [703], [705], [704], [705], [105], [105]]
        body += [push_str('a"b\\c\nd\x01é'), [735], [704], [705],
                 [105], [105]]
        body += [[505]]
        cli_diff("json access", body, effects=1,
                 want="true\nmachina\ntrue\n42\ntrue\ntrue\n"
                      'true\n{"x":7}\ntrue\n\U0001f600\n'
                      "false\n\nfalse\n\ntrue\n3\ntrue\na\n"
                      'true\n2\ntrue\n{"b":3}\n'
                      '"a\\"b\\\\c\\nd\\u0001é"\n')
        # Dates against Python datetime.
        body = []
        want_lines = []
        for ms in [0, 86400000, -86400000, 1767225600000,
                   951782400000, -62167219200000,
                   253402300799999, 1234567890123]:
            body += [push_int(ms), [736], [703], [705], [704],
                     [705], [105]]
            body += [push_int(ms), [738], [701], [705]]
            want_lines.append("true")
            if ms == -62167219200000:
                want_lines.append("0000-01-01T00:00:00.000Z")
                want_lines.append("6")
                continue
            moment = _dt.datetime.fromtimestamp(
                ms / 1000, tz=_dt.timezone.utc)
            want_lines.append(
                moment.strftime("%Y-%m-%dT%H:%M:%S.")
                + f"{ms % 1000:03d}Z")
            want_lines.append(
                str((moment.weekday() + 1) % 7))
        for text in ["1970-01-01", "2026-01-01T00:00:00Z",
                     "2024-02-29T12:34:56.789Z", "0000-01-01",
                     "9999-12-31T23:59:59.999Z", "2023-02-29",
                     "2026-13-01", "2026-01-01T24:00:00Z",
                     "not a date", "2026/01/01"]:
            body += [push_str(text), [737], [703], [705], [701],
                     [705], [105]]
            if text == "0000-01-01":
                want_lines += ["true", "-62167219200000"]
                continue
            try:
                if len(text) == 10:
                    parsed = _dt.datetime.strptime(
                        text, "%Y-%m-%d").replace(
                            tzinfo=_dt.timezone.utc)
                elif len(text) == 20:
                    parsed = _dt.datetime.strptime(
                        text, "%Y-%m-%dT%H:%M:%SZ").replace(
                            tzinfo=_dt.timezone.utc)
                else:
                    parsed = _dt.datetime.strptime(
                        text, "%Y-%m-%dT%H:%M:%S.%fZ").replace(
                            tzinfo=_dt.timezone.utc)
                want_lines.append("true")
                want_lines.append(
                    str(int(parsed.timestamp() * 1000)))
            except Exception:
                want_lines.append("false")
                want_lines.append("0")
        body += [push_int(0), push_int(86400000 * 10 + 1),
                 [739], [701], [705]]
        body += [push_int(86400000), push_int(0), [739], [701],
                 [705], [505]]
        want_lines += ["10", "-1"]
        cli_diff("dates vs python", body, effects=1,
                 want="\n".join(want_lines) + "\n")
        # Directory operations inside confinement.
        body = []
        body += [push_str("sub"), [723], [703], [705], [105]]
        body += [push_str("sub"), [723], [703], [705], [105]]
        body += [push_str("sub"), [720], [703], [705], [105]]
        body += [push_str("sub"), [721], [703], [705], [105]]
        body += [push_str("sub/note.txt"), push_int(1), [710],
                 [703], [705]]
        # file and ok on stack; write then close
        body += [push_str("hello"), [712], [703], [705],
                 [105]]
        body += [[713], [703], [705]]
        body += [push_str("sub/note.txt"), [722], [703], [705],
                 [701], [705], [105]]
        body += [push_str("."), [719], [703], [705], [704],
                 [705], [105], [105]]
        body += [push_str("sub"), [719], [703], [705], [704],
                 [705], [105], [105]]
        body += [push_str("sub/note.txt"),
                 push_str("sub/note.txt"), [725], [703], [705],
                 [105], [105]]
        body += [push_str("sub/note.txt"),
                 push_str("sub/renamed.txt"), [725], [703],
                 [705], [105], [105]]
        body += [push_str("sub"), [724], [703], [705], [105]]
        body += [push_str("sub/renamed.txt"), [724], [703],
                 [705], [105]]
        body += [push_str("sub/renamed.txt"), [720], [703],
                 [705], [105]]
        body += [push_str("../escape"), [720], [703], [705],
                 [105]]
        body += [push_str("/etc/passwd"), [720], [703], [705],
                 [105]]
        body += [push_str("../escape"), [723], [703], [705],
                 [105], [505]]
        work = cli_diff(
            "cli dirs", body, effects=17,
            want="true\nfalse\ntrue\ntrue\ntrue\ntrue\ntrue\n"
                 "true\n5\ntrue\nsub\ntrue\nnote.txt\nfalse\n"
                 "true\nfalse\ntrue\nfalse\nfalse\nfalse\n"
                 "false\n")
        if work is not None:
            check("cli dirs confinement created nothing",
                  not (work.parent / "escape").exists()
                  and (work / "sub").is_dir(),
                  str(list(work.iterdir())))
        # Symlink escape: interpreter resolves inside root only,
        # native refuses symlink components. Both answer false
        # for a link pointing outside.
        body = []
        body += [push_str("link/secret.txt"), [720], [703],
                 [705], [105], [505]]
        path = tmp / "cli-symlink.machina"
        path.write_text(program(body, effects=17))
        run(["seal", str(path)])
        work = tmp / "cli-symlink-work"
        work.mkdir(exist_ok=True)
        outside = tmp / "cli-outside"
        outside.mkdir(exist_ok=True)
        (outside / "secret.txt").write_text("secret")
        try:
            os.symlink(outside, work / "link")
        except FileExistsError:
            pass
        interp = subprocess.run(
            [str(BIN), "run", "--allow-effects", "17",
             "--allow-dir", str(work), str(path)],
            capture_output=True, text=True, cwd=work)
        native_path = tmp / "cli-symlink.native"
        run(["emit-bin", "--target", "linux-x64", str(path),
             str(native_path)])
        native = subprocess.run([str(native_path)],
                                capture_output=True, text=True,
                                cwd=work)
        check("cli symlink escape refused both",
              interp.stdout == "false\n"
              and native.stdout == "false\n",
              f"{interp.stdout!r} {native.stdout!r}")
        # CLI demo example, interpreter and native, pinned parts.
        demo = ROOT / "examples" / "cli.machina"
        got = run(["verify", str(demo)])
        check("cli demo verify PASS",
              got.returncode == 0 and "verify: PASS" in got.stdout
              and "native parity    PASS" in got.stdout,
              got.stdout + got.stderr)
        got = run(["explain", str(demo)])
        check("cli demo explain words",
              got.returncode == 0
              and "command line argument" in got.stdout
              and "environment variable" in got.stdout
              and "unknown" not in got.stdout.lower(),
              got.stdout + got.stderr)
        got = run(["emit-asm", str(demo),
                   str(tmp / "cli.s")])
        check("cli emit-asm refuses by name",
              got.returncode != 0 and "E300" in got.stderr
              and "ARG_COUNT" in got.stderr, got.stderr)
        for target in ("linux-arm64", "macos-arm64",
                       "windows-x64", "linux-x64"):
            out = tmp / f"cli-{target}.bin"
            got = run(["emit-bin", "--target", target,
                       str(demo), str(out)])
            check(f"cli emit-bin {target}",
                  got.returncode == 0 and out.exists()
                  and out.stat().st_size > 1000,
                  got.stderr)
        win_data = (tmp / "cli-windows-x64.bin").read_bytes()
        check("cli windows imports present",
              b"GetCommandLineW" in win_data
              and b"GetEnvironmentVariableW" in win_data
              and b"FindFirstFileW" in win_data
              and b"GetSystemTimeAsFileTime" in win_data,
              "missing CLI import names")
        fib_win = tmp / "fib-windows.bin"
        run(["emit-bin", "--target", "windows-x64",
             str(ROOT / "examples" / "fib.machina"),
             str(fib_win)])
        check("non-cli windows imports unchanged",
              b"GetCommandLineW" not in fib_win.read_bytes(),
              "CLI imports leaked into fib")


        # Modules and local packages (iteration 28).
        mod_root = tmp / "modules"
        mod_root.mkdir()

        def write_module(dirpath, filename, module_id, entry, funcs,
                         shapes=(), exports=(), imports=(),
                         seal=True):
            dirpath.mkdir(parents=True, exist_ok=True)
            header = [1002, 3, module_id, entry, len(funcs),
                      len(shapes), 0, 0, 0, 0, len(exports)]
            for kind, ident in exports:
                header += [kind, ident]
            header.append(len(imports))
            for imp in imports:
                header += list(imp)
            lines = [" ".join(map(str, header)), ""]
            for shape_id, field_types in shapes:
                lines.append(" ".join(map(
                    str, [3001, shape_id, len(field_types)]
                    + list(field_types))))
            for fid, params, locals_, ret, effects, body in funcs:
                lines.append(" ".join(map(
                    str, [2001, fid, len(params)] + list(params)
                    + [locals_, ret, effects, len(body)])))
                lines += ["  " + " ".join(map(str, ins))
                          for ins in body]
                lines.append("2999")
            path = dirpath / filename
            path.write_text("\n".join(lines) + "\n")
            if seal:
                sealed = run(["seal", str(path)])
                check(f"seal module {filename}",
                      sealed.returncode == 0, sealed.stderr)
            return path

        def write_manifest(dirpath, filename="demo.manifest",
                           name="demo", entry="main.machina",
                           modules=(), deps=(), exports=(),
                           version="1.0.0", license_note="Apache-2.0",
                           extra=()):
            dirpath.mkdir(parents=True, exist_ok=True)
            lines = [f"name {name}", f"version {version}"]
            if license_note is not None:
                lines.append(f"license {license_note}")
            lines.append(f"entry {entry}")
            for mid, rel in modules:
                lines.append(f"module {mid} {rel}")
            for alias, rel, ver in deps:
                lines.append(f"depend {alias} {rel} {ver}")
            for kind, ident in exports:
                lines.append(f"export {kind} {ident}")
            lines += list(extra)
            path = dirpath / filename
            path.write_text("\n".join(lines) + "\n")
            return path

        link_counter = [0]

        def do_link(manifest):
            link_counter[0] += 1
            out = tmp / f"linked-{link_counter[0]}.machina"
            return run(["link", str(manifest), str(out)]), out

        def expect_link_reject(name, manifest, code):
            result, _ = do_link(manifest)
            check(name, result.returncode != 0
                  and code in result.stderr,
                  f"expected {code}, got rc={result.returncode} "
                  f"{result.stderr!r}")

        # The shipped example: three modules, one local package,
        # function number 5 defined in all three modules.
        demo_manifest = ROOT / "examples" / "modules" / "demo.manifest"
        got = run(["run", str(demo_manifest)])
        check("modules example run from manifest",
              got.stdout == "Hello from a package\n81\n42\n",
              f"got {got.stdout!r} {got.stderr!r}")
        linked_result, linked_path = do_link(demo_manifest)
        check("modules example links",
              linked_result.returncode == 0
              and "3 module(s) from 2 manifest(s)" in linked_result.stdout,
              linked_result.stderr)
        got = run(["run", str(linked_path)])
        check("modules example linked output",
              got.stdout == "Hello from a package\n81\n42\n",
              f"got {got.stdout!r}")
        got = run(["check", str(demo_manifest)])
        check("modules example check manifest",
              got.returncode == 0 and "7 function(s)" in got.stdout,
              got.stderr)
        got = run(["verify", str(demo_manifest)])
        check("modules example verify PASS",
              got.returncode == 0 and "verify: PASS" in got.stdout,
              got.stdout + got.stderr)
        got = run(["explain", str(demo_manifest)])
        check("modules explain shows structure",
              "Modules: 3 module(s)" in got.stdout
              and "greeter 1.0.0" in got.stdout
              and "exports function 5" in got.stdout
              and "shape 9" in got.stdout,
              got.stdout[:400])
        again_result, again_path = do_link(demo_manifest)
        check("link is deterministic",
              again_result.returncode == 0
              and again_path.read_bytes() == linked_path.read_bytes(),
              "linked bytes differ between runs")
        for target in ("linux-arm64", "macos-arm64", "windows-x64",
                       "linux-x64"):
            native = tmp / f"modules-{target}.bin"
            emitted = run(["emit-bin", "--target", target,
                           str(demo_manifest), str(native)])
            check(f"modules emit-bin {target}",
                  emitted.returncode == 0 and native.exists(),
                  emitted.stderr)
            if target == "linux-x64":
                native.chmod(0o755)
                ran = subprocess.run([str(native)],
                                     capture_output=True, text=True)
                check("modules linux-x64 native output",
                      ran.stdout == "Hello from a package\n81\n42\n"
                      and ran.returncode == 0,
                      f"got {ran.stdout!r} rc={ran.returncode}")
        packed = tmp / "modules.machbin"
        pack_result = run(["pack", str(demo_manifest), str(packed)])
        got = run(["run", str(packed)])
        check("modules pack from manifest",
              pack_result.returncode == 0
              and got.stdout == "Hello from a package\n81\n42\n",
              pack_result.stderr + got.stderr)

        # Collision renumbering: both libraries define function 5.
        case = mod_root / "collide"
        write_module(case, "a.machina", 2, 0,
                     [(5, (1,), 0, 1, 0,
                       [[401, 0], push_int(100), [201], [504]])],
                     exports=[(1, 5)])
        write_module(case, "b.machina", 3, 0,
                     [(5, (1,), 0, 1, 0,
                       [[401, 0], push_int(200), [201], [504]])],
                     exports=[(1, 5)])
        write_module(case, "main.machina", 1, 1,
                     [(1, (), 0, 0, 1,
                       [push_int(1), [503, 9001, 1],
                        push_int(2), [503, 9002, 1], [201],
                        [701], [705], [505]])],
                     imports=[(1, 9001, 2, 5), (1, 9002, 3, 5)])
        manifest = write_manifest(case, modules=[(2, "a.machina"),
                                                 (3, "b.machina")])
        result, out = do_link(manifest)
        got = run(["run", str(out)])
        check("module function numbers collide safely",
              result.returncode == 0 and got.stdout == "303\n",
              f"got {got.stdout!r} {result.stderr!r}")

        # Private functions are not importable, and undeclared
        # calls are refused by the linker.
        case = mod_root / "private"
        write_module(case, "lib.machina", 2, 0,
                     [(5, (), 0, 1, 0, [push_int(1), [504]]),
                      (6, (), 0, 1, 0, [push_int(2), [504]])],
                     exports=[(1, 5)])
        write_module(case, "main.machina", 1, 1,
                     [(1, (), 0, 0, 1,
                       [[503, 9001, 0], [701], [705], [505]])],
                     imports=[(1, 9001, 2, 6)])
        manifest = write_manifest(case, modules=[(2, "lib.machina")])
        expect_link_reject("private function import refused",
                           manifest, "E316")
        write_module(case, "main.machina", 1, 1,
                     [(1, (), 0, 0, 1,
                       [[503, 777, 0], [701], [705], [505]])])
        expect_link_reject("undeclared call refused", manifest, "E318")
        write_module(case, "main.machina", 1, 1,
                     [(1, (), 0, 0, 1,
                       [[503, 9001, 0], [701], [705], [505]])],
                     imports=[(1, 9001, 9, 5)])
        expect_link_reject("unknown module import refused",
                           manifest, "E315")

        # Effects count across module boundaries.
        case = mod_root / "effects"
        write_module(case, "lib.machina", 2, 0,
                     [(5, (), 0, 0, 1,
                       [push_int(7), [701], [705], [504]])],
                     exports=[(1, 5)])
        write_module(case, "main.machina", 1, 1,
                     [(1, (), 0, 0, 0,
                       [[503, 9001, 0], [505]])],
                     imports=[(1, 9001, 2, 5)])
        manifest = write_manifest(case, modules=[(2, "lib.machina")])
        result, _ = do_link(manifest)
        check("effect leak across modules refused",
              result.returncode != 0 and "E319" in result.stderr
              and "E172" in result.stderr,
              f"got {result.stderr!r}")
        write_module(case, "main.machina", 1, 1,
                     [(1, (), 0, 0, 1,
                       [[503, 9001, 0], [505]])],
                     imports=[(1, 9001, 2, 5)])
        result, out = do_link(manifest)
        got = run(["run", str(out)])
        check("declared cross-module effect links and runs",
              result.returncode == 0 and got.stdout == "7\n",
              f"got {got.stdout!r} {result.stderr!r}")

        # Circular imports between modules: mutual recursion.
        case = mod_root / "circular"
        parity = [[401, 0], push_int(0), [301], [502, 6],
                  [103, 1], [504], [401, 0], push_int(1), [202],
                  [503, 9001, 1], [504]]
        parity_b = [[401, 0], push_int(0), [301], [502, 6],
                    [103, 0], [504], [401, 0], push_int(1), [202],
                    [503, 9001, 1], [504]]
        write_module(case, "even.machina", 2, 0,
                     [(5, (1,), 0, 3, 0, parity)],
                     exports=[(1, 5)], imports=[(1, 9001, 3, 5)])
        write_module(case, "odd.machina", 3, 0,
                     [(5, (1,), 0, 3, 0, parity_b)],
                     exports=[(1, 5)], imports=[(1, 9001, 2, 5)])
        write_module(case, "main.machina", 1, 1,
                     [(1, (), 0, 0, 1,
                       [push_int(10), [503, 9001, 1], [703],
                        [705], [505]])],
                     imports=[(1, 9001, 2, 5)])
        manifest = write_manifest(case, modules=[(2, "even.machina"),
                                                 (3, "odd.machina")])
        result, out = do_link(manifest)
        got = run(["run", str(out)])
        check("circular module imports supported",
              result.returncode == 0 and got.stdout == "true\n",
              f"got {got.stdout!r} {result.stderr!r}")

        # Imported shape constructed in the importing module.
        case = mod_root / "shape"
        write_module(case, "lib.machina", 2, 0,
                     [(5, (), 0, 1, 0, [push_int(0), [504]])],
                     shapes=[(9, (1, 1))], exports=[(2, 9)])
        write_module(case, "main.machina", 1, 1,
                     [(1, (), 0, 0, 1,
                       [push_int(20), push_int(22), [620, 50],
                        [623], [201], [701], [705], [505]])],
                     shapes=[(50, (1,))], imports=[(2, 50, 2, 9)])
        manifest = write_manifest(case, modules=[(2, "lib.machina")])
        result, out = do_link(manifest)
        got = run(["run", str(out)])
        check("imported shape constructed by importer",
              result.returncode == 0 and got.stdout == "42\n",
              f"got {got.stdout!r} {result.stderr!r}")

        # Shape identity is nominal across modules.
        case = mod_root / "shape-identity"
        write_module(case, "a.machina", 2, 0,
                     [(5, (), 0, 1, 0, [push_int(0), [504]])],
                     shapes=[(9, (1, 1))], exports=[(2, 9)])
        write_module(case, "b.machina", 3, 0,
                     [(5, (109,), 0, 1, 0,
                       [[401, 0], [623], [201], [504]])],
                     shapes=[(9, (1, 1))],
                     exports=[(1, 5), (2, 9)])
        write_module(case, "main.machina", 1, 1,
                     [(1, (), 0, 0, 1,
                       [push_int(1), push_int(2), [620, 50],
                        [503, 9001, 1], [701], [705], [505]])],
                     shapes=[(50, (1,))],
                     imports=[(2, 50, 2, 9), (1, 9001, 3, 5)])
        manifest = write_manifest(case, modules=[(2, "a.machina"),
                                                 (3, "b.machina")])
        expect_link_reject("look-alike shapes stay different types",
                           manifest, "E319")

        # Calculus function operands are rewritten too.
        case = mod_root / "calculus"
        write_module(case, "lib.machina", 2, 0,
                     [(5, (2,), 0, 2, 0,
                       [[401, 0], [401, 0], [203], [504]])],
                     exports=[(1, 5)])
        write_module(case, "main.machina", 1, 1,
                     [(1, (), 0, 0, 1,
                       [[102, 0, 3, 0], [860, 9001], [702],
                        [705], [505]])],
                     imports=[(1, 9001, 2, 5)])
        manifest = write_manifest(case, modules=[(2, "lib.machina")])
        result, out = do_link(manifest)
        got = run(["run", str(out)])
        try:
            derivative = float(got.stdout.strip())
        except ValueError:
            derivative = 0.0
        check("calculus operand rewritten across modules",
              result.returncode == 0 and abs(derivative - 6.0) < 1e-6,
              f"got {got.stdout!r} {result.stderr!r}")

        # Re-export through a middle module, and circular re-export.
        case = mod_root / "reexport"
        write_module(case, "lib.machina", 2, 0,
                     [(5, (), 0, 1, 0, [push_int(42), [504]])],
                     exports=[(1, 5)])
        write_module(case, "mid.machina", 3, 0,
                     [(6, (), 0, 1, 0, [push_int(0), [504]])],
                     exports=[(1, 9001)], imports=[(1, 9001, 2, 5)])
        write_module(case, "main.machina", 1, 1,
                     [(1, (), 0, 0, 1,
                       [[503, 9001, 0], [701], [705], [505]])],
                     imports=[(1, 9001, 3, 9001)])
        manifest = write_manifest(case, modules=[(2, "lib.machina"),
                                                 (3, "mid.machina")])
        result, out = do_link(manifest)
        got = run(["run", str(out)])
        check("re-export through middle module",
              result.returncode == 0 and got.stdout == "42\n",
              f"got {got.stdout!r} {result.stderr!r}")
        case = mod_root / "reexport-cycle"
        write_module(case, "a.machina", 2, 0,
                     [(6, (), 0, 1, 0, [push_int(0), [504]])],
                     exports=[(1, 9001)], imports=[(1, 9001, 3, 9001)])
        write_module(case, "b.machina", 3, 0,
                     [(6, (), 0, 1, 0, [push_int(0), [504]])],
                     exports=[(1, 9001)], imports=[(1, 9001, 2, 9001)])
        write_module(case, "main.machina", 1, 1,
                     [(1, (), 0, 0, 1,
                       [[503, 9001, 0], [701], [705], [505]])],
                     imports=[(1, 9001, 2, 9001)])
        manifest = write_manifest(case, modules=[(2, "a.machina"),
                                                 (3, "b.machina")])
        expect_link_reject("circular re-export refused",
                           manifest, "E317")

        # Dead code stripped, unreferenced imports reported.
        case = mod_root / "dead"
        write_module(case, "lib.machina", 2, 0,
                     [(5, (), 0, 1, 0, [push_int(3), [504]]),
                      (6, (), 0, 1, 0, [push_int(4), [504]]),
                      (7, (), 0, 1, 0, [push_int(5), [504]])],
                     exports=[(1, 5), (1, 6)])
        write_module(case, "main.machina", 1, 1,
                     [(1, (), 0, 0, 1,
                       [[503, 9001, 0], [701], [705], [505]])],
                     imports=[(1, 9001, 2, 5), (1, 9002, 2, 6)])
        manifest = write_manifest(case, modules=[(2, "lib.machina")])
        result, out = do_link(manifest)
        got = run(["run", str(out)])
        check("dead functions stripped at link",
              result.returncode == 0 and got.stdout == "3\n"
              and "2 function(s) kept" in result.stdout
              and "2 unreachable stripped" in result.stdout
              and "1 unreferenced import(s)" in result.stdout,
              f"got {result.stdout!r} {got.stdout!r}")

        # Tampering with a module breaks its seal at link time.
        case = mod_root / "tamper"
        write_module(case, "lib.machina", 2, 0,
                     [(5, (), 0, 1, 0, [push_int(3), [504]])],
                     exports=[(1, 5)])
        write_module(case, "main.machina", 1, 1,
                     [(1, (), 0, 0, 1,
                       [[503, 9001, 0], [701], [705], [505]])],
                     imports=[(1, 9001, 2, 5)])
        manifest = write_manifest(case, modules=[(2, "lib.machina")])
        lib_path = case / "lib.machina"
        lib_path.write_text(lib_path.read_text().replace(
            "101 0 3", "101 0 4"))
        expect_link_reject("tampered module refused", manifest, "E314")

        # Packages: exact version, exported surface, confinement.
        case = mod_root / "package"
        pkg = case / "greeter"
        write_module(pkg, "greeter.machina", 3, 0,
                     [(5, (), 0, 1, 0, [push_int(11), [504]]),
                      (6, (), 0, 1, 0, [push_int(22), [504]])],
                     exports=[(1, 5), (1, 6)])
        write_manifest(pkg, filename="machina.manifest",
                       name="greeter", entry="greeter.machina",
                       exports=[("function", 5)])
        write_module(case, "main.machina", 1, 1,
                     [(1, (), 0, 0, 1,
                       [[503, 9001, 0], [701], [705], [505]])],
                     imports=[(1, 9001, 7, 5)])
        manifest = write_manifest(case, deps=[(7, "greeter", "1.0.0")])
        result, out = do_link(manifest)
        got = run(["run", str(out)])
        check("local package dependency links and runs",
              result.returncode == 0 and got.stdout == "11\n",
              f"got {got.stdout!r} {result.stderr!r}")
        write_module(case, "main.machina", 1, 1,
                     [(1, (), 0, 0, 1,
                       [[503, 9001, 0], [701], [705], [505]])],
                     imports=[(1, 9001, 7, 6)])
        expect_link_reject("package surface restricts imports",
                           manifest, "E316")
        write_module(case, "main.machina", 1, 1,
                     [(1, (), 0, 0, 1,
                       [[503, 9001, 0], [701], [705], [505]])],
                     imports=[(1, 9001, 7, 5)])
        manifest = write_manifest(case, deps=[(7, "greeter", "2.0.0")])
        expect_link_reject("package version must match exactly",
                           manifest, "E322")
        manifest = write_manifest(case, deps=[(7, "missing", "1.0.0")])
        expect_link_reject("missing package folder refused",
                           manifest, "E328")

        # Circular package dependencies are refused.
        case = mod_root / "package-cycle"
        for name, other in (("pkga", "pkgb"), ("pkgb", "pkga")):
            folder = case / name
            write_module(folder, "lib.machina", 2, 0,
                         [(5, (), 0, 1, 0, [push_int(1), [504]])],
                         exports=[(1, 5)])
            write_manifest(folder, filename="machina.manifest",
                           name=name, entry="lib.machina",
                           deps=[(7, f"../{other}", "1.0.0")])
        write_module(case, "main.machina", 1, 1,
                     [(1, (), 0, 0, 1,
                       [[503, 9001, 0], [701], [705], [505]])],
                     imports=[(1, 9001, 7, 5)])
        manifest = write_manifest(case, deps=[(7, "pkga", "1.0.0")])
        expect_link_reject("circular package dependency refused",
                           manifest, "E323")

        # Path confinement: parent steps and symlink escapes.
        case = mod_root / "escape"
        write_module(case, "main.machina", 1, 1,
                     [(1, (), 0, 0, 1, [push_int(1), [701], [705],
                                         [505]])])
        manifest = write_manifest(
            case, modules=[(2, "../outside.machina")])
        expect_link_reject("module parent path refused",
                           manifest, "E320")
        outside = mod_root / "outside.machina"
        write_module(mod_root, "outside.machina", 2, 0,
                     [(5, (), 0, 1, 0, [push_int(9), [504]])],
                     exports=[(1, 5)])
        link_path = case / "linked.machina"
        if link_path.exists() or link_path.is_symlink():
            link_path.unlink()
        os.symlink(outside, link_path)
        manifest = write_manifest(case, modules=[(2, "linked.machina")])
        expect_link_reject("module symlink escape refused",
                           manifest, "E321")

        # Manifest and module form errors.
        case = mod_root / "manifest-errors"
        write_module(case, "main.machina", 1, 1,
                     [(1, (), 0, 0, 1, [push_int(1), [701], [705],
                                         [505]])])
        manifest = write_manifest(case, extra=["frobnicate yes"])
        expect_link_reject("manifest unknown line refused",
                           manifest, "E320")
        manifest = write_manifest(case, license_note=None)
        expect_link_reject("manifest without license refused",
                           manifest, "E320")
        manifest = write_manifest(case, version="1.0")
        expect_link_reject("manifest bad version refused",
                           manifest, "E320")
        manifest = write_manifest(
            case, modules=[(2, "main.machina"), (2, "main.machina")])
        expect_link_reject("manifest duplicate module refused",
                           manifest, "E320")
        manifest = write_manifest(case, modules=[(1, "main.machina")])
        expect_link_reject("entry module listed twice refused",
                           manifest, "E324")
        write_module(case, "other.machina", 5, 0,
                     [(5, (), 0, 1, 0, [push_int(1), [504]])],
                     exports=[(1, 5)])
        manifest = write_manifest(case, modules=[(2, "other.machina")])
        expect_link_reject("module id mismatch refused",
                           manifest, "E327")
        result = run(["link", str(case / "main.machina"),
                      str(tmp / "nope.machina")])
        check("link refuses non-manifest",
              result.returncode != 0 and "E329" in result.stderr,
              result.stderr)
        manifest = write_manifest(case)
        result = run(["seal", str(manifest)])
        check("seal refuses manifest",
              result.returncode != 0 and "E329" in result.stderr,
              result.stderr)

        # Module form errors at seal time.
        case = mod_root / "module-errors"
        bad = write_module(case, "bad.machina", 2, 0,
                           [(5, (), 0, 1, 0, [push_int(1), [504]])],
                           exports=[(1, 99)], seal=False)
        result = run(["seal", str(bad)])
        check("export of missing function refused",
              result.returncode != 0 and "E313" in result.stderr,
              result.stderr)
        bad = write_module(case, "bad.machina", 2, 0,
                           [(5, (), 0, 1, 0, [push_int(1), [504]])],
                           exports=[(1, 5)],
                           imports=[(1, 5, 3, 5)], seal=False)
        result = run(["seal", str(bad)])
        check("import placeholder collision refused",
              result.returncode != 0 and "E312" in result.stderr,
              result.stderr)
        bad = write_module(case, "bad.machina", 2, 0,
                           [(5, (150,), 0, 1, 0,
                             [push_int(1), [504]])],
                           shapes=[(50, (1,))],
                           imports=[(2, 51, 3, 9)], seal=False)
        result = run(["seal", str(bad)])
        check("shape import without placeholder refused",
              result.returncode != 0 and "E313" in result.stderr,
              result.stderr)
        write_module(case, "main.machina", 1, 0,
                     [(1, (), 0, 0, 1, [push_int(1), [701], [705],
                                         [505]])])
        manifest = write_manifest(case)
        expect_link_reject("program entry function zero refused",
                           manifest, "E326")

        # Concurrency (iteration 29): threads and channels.
        def multi_program(funcs, entry=1, shapes=()):
            lines = [f"1001 3 {entry} {len(funcs)} {len(shapes)}"
                     " 0 0 0 0", ""]
            for shape_id, field_types in shapes:
                lines.append(" ".join(map(
                    str, [3001, shape_id, len(field_types)]
                    + list(field_types))))
            for fid, params, locals_, ret, effects, body in funcs:
                lines.append(" ".join(map(
                    str, [2001, fid, len(params)] + list(params)
                    + [locals_, ret, effects, len(body)])))
                lines += ["  " + " ".join(map(str, ins))
                          for ins in body]
                lines.append("2999")
            return "\n".join(lines) + "\n"

        def seal_run_grant(name, text, grant="257"):
            path = tmp / f"{name}.machina"
            path.write_text(text)
            sealed = run(["seal", str(path)])
            if sealed.returncode != 0:
                return sealed, None
            return sealed, run(["run", "--allow-effects", grant,
                                str(path)])

        threads_path = ROOT / "examples" / "threads.machina"
        got = run(["check", str(threads_path)])
        check("threads example checks", got.returncode == 0,
              got.stderr)
        outputs = set()
        for _ in range(20):
            got = run(["run", "--allow-effects", "257",
                       str(threads_path)])
            outputs.add(got.stdout)
        check("threads example 385 twenty runs",
              outputs == {"385\n"}, f"{outputs!r}")
        got = run(["run", str(threads_path)])
        check("threads example needs grant",
              got.returncode != 0 and "E200" in got.stderr,
              got.stderr)
        got = run(["verify", str(threads_path)])
        check("threads verify notes concurrency",
              "concurrency" in got.stdout
              and "verify: PASS" in got.stdout, got.stdout)
        got = run(["explain", str(threads_path)])
        check("threads explain in words",
              "start threads and pass values between them"
              in got.stdout
              and "channel send end of integer" in got.stdout,
              got.stdout)

        square = (2, (1,), 0, 1, 0,
                  [[401, 0], [401, 0], [203], [504]])
        _, got = seal_run_grant("spawn-square", multi_program([
            (1, (), 2, 0, 257,
             [push_int(21), [930, 2, 1], [402, 1], [402, 0],
              [401, 0], [931], [402, 1], [701], [705],
              [401, 1], [703], [705], [505]]),
            square]))
        check("spawn join result",
              got is not None and got.stdout == "441\ntrue\n",
              f"{got.stdout if got else None!r}")

        # A moved spawn argument cannot be used after spawn.
        expect_seal_reject(
            tmp, "spawn moved arg reuse", multi_program([
                (1, (), 1, 0, 257,
                 [[104, 1, 65], [402, 0], [401, 0], [930, 2, 1],
                  [105], [401, 0], [105], [931], [105], [105],
                  [505]]),
                (2, (4,), 0, 1, 0,
                 [[401, 0], [105], push_int(0), [504]])]),
            "E214")

        # Non-sendable channel element and thread return.
        expect_seal_reject(
            tmp, "channel of file refused", multi_program([
                (1, (), 2, 0, 257,
                 [push_int(1), [932, 7], [402, 1], [402, 0],
                  [404, 0], [404, 1], [505]])]),
            "E336")
        expect_seal_reject(
            tmp, "thread returning file refused", multi_program([
                (1, (), 0, 0, 257,
                 [[930, 2, 0], [105], [931], [105], [105],
                  [505]]),
                (2, (), 0, 7, 0, [push_int(0), [504]])]),
            "E334")
        # Spawn target effects must be declared by the spawner.
        expect_seal_reject(
            tmp, "spawn effect subset refused", multi_program([
                (1, (), 0, 0, 256,
                 [[930, 2, 0], [105], [931], [105], [505]]),
                (2, (), 0, 0, 1, [[504]])]),
            "E332")
        # Concurrency opcode without the effect declared.
        expect_seal_reject(
            tmp, "spawn without effect refused", multi_program([
                (1, (), 0, 0, 1,
                 [push_int(1), [930, 2, 1], [105], [931], [105],
                  [105], [505]]),
                square]),
            "E120")

        # Channel order, bounded try-send, close semantics.
        # Locals: 0 send end, 1 recv end, 2 value, 3 ok.
        chan_body = [push_int(2), [932, 1], [402, 1], [402, 0]]
        for value in (10, 20, 30):
            chan_body += [[401, 0], push_int(value), [935],
                          [402, 3], [402, 0], [401, 3], [703],
                          [705]]
        for _ in range(3):
            chan_body += [[401, 1], [934], [402, 3], [402, 2],
                          [402, 1], [401, 2], [701], [705],
                          [401, 3], [703], [705]]
            if _ == 1:
                chan_body += [[401, 0], [937]]
        chan_body += [[404, 1], [505]]
        _, got = seal_run_grant("channel-order", multi_program([
            (1, (), 4, 0, 257, chan_body)]))
        check("channel order bounded close",
              got is not None and got.stdout ==
              "true\ntrue\nfalse\n10\ntrue\n20\ntrue\n0\nfalse\n",
              f"{got.stdout if got else None!r} "
              f"{got.stderr if got else ''!r}")

        # Native channel order and drop-close of both ends
        # (regressions: clone fallthrough and close is_send).
        chan_path = tmp / "channel-order.machina"
        native_chan = tmp / "channel-order.native"
        got = run(["emit-bin", "--target", "linux-x64",
                   str(chan_path), str(native_chan)])
        result = subprocess.run([str(native_chan)],
                                capture_output=True, text=True,
                                timeout=30) \
            if got.returncode == 0 else None
        check("channel order native",
              result is not None and result.stdout ==
              "true\ntrue\nfalse\n10\ntrue\n20\ntrue\n"
              "0\nfalse\n",
              f"{result.stdout if result else got.stderr!r}")

        # A trapped thread is reported by join, process lives.
        _, got = seal_run_grant("thread-trap", multi_program([
            (1, (), 2, 0, 257,
             [push_int(0), [930, 2, 1], [402, 1], [402, 0],
              [401, 0], [931],
              [402, 1], [401, 1], [703], [705], [701], [705],
              push_int(7), [701], [705], [505]]),
            (2, (1,), 0, 1, 0,
             [push_int(1), [401, 0], [204], [504]])]))
        check("thread trap reported by join",
              got is not None
              and got.stdout == "false\n0\n7\n",
              f"{got.stdout if got else None!r}")

        # Thread limit: the 65th live spawn is refused as a
        # value, the first 64 join cleanly.
        sleeper = (2, (1,), 0, 1, 256,
                   [push_int(200), [939], [401, 0], [504]])
        limit_body = []
        for i in range(65):
            limit_body += [push_int(i), [930, 2, 1]]
            if i == 64:
                limit_body += [[402, 65]]
            else:
                limit_body += [[105]]
            limit_body += [[402, i]]
        limit_body += [[401, 65], [703], [705]]
        for i in range(65):
            limit_body += [[401, i], [931], [105], [105]]
        limit_body += [[505]]
        _, got = seal_run_grant("thread-limit", multi_program([
            (1, (), 66, 0, 257, limit_body), sleeper]))
        check("thread limit refused as value",
              got is not None and got.stdout == "false\n",
              f"{got.stdout if got else None!r} "
              f"{got.stderr if got else ''!r}")

        # A huge mutated type token is refused, never recursed
        # on (fuzz regression, iteration 29).
        expect_seal_reject(
            tmp, "huge type token refused", multi_program([
                (1, (), 0, 999999999999, 1, [[505]])]),
            "E019")

        # Module-linked spawn: the linker rewrites the spawn
        # operand like a call.
        conc_case = mod_root / "conc"
        write_module(conc_case, "worker.machina", 2, 0,
                     [(5, (1,), 0, 1, 0,
                       [[401, 0], [401, 0], [203], [504]])],
                     exports=[(1, 5)])
        write_module(conc_case, "main.machina", 1, 1,
                     [(1, (), 2, 0, 257,
                       [push_int(9), [930, 9001, 1], [402, 1],
                        [402, 0], [401, 0], [931], [402, 1],
                        [701], [705], [505]])],
                     imports=[(1, 9001, 2, 5)])
        conc_manifest = write_manifest(
            conc_case, modules=[(2, "worker.machina")])
        got = run(["run", "--allow-effects", "257",
                   str(conc_manifest)])
        check("module-linked spawn",
              got.stdout == "81\n",
              f"{got.stdout!r} {got.stderr!r}")

        # Native parity: emit-bin all four targets, linux-x64
        # run agrees with the interpreter twenty times.
        for target in ("linux-x64", "linux-arm64",
                       "macos-arm64", "windows-x64"):
            out = tmp / f"threads-{target}"
            got = run(["emit-bin", "--target", target,
                       str(threads_path), str(out)])
            check(f"threads emit-bin {target}",
                  got.returncode == 0 and out.exists(),
                  got.stderr)
        native = tmp / "threads-linux-x64"
        outputs = set()
        for _ in range(20):
            result = subprocess.run([str(native)],
                                    capture_output=True,
                                    text=True, timeout=30)
            outputs.add(result.stdout)
        check("threads native 385 twenty runs",
              outputs == {"385\n"}, f"{outputs!r}")
        check("threads windows imports",
              b"CreateThread" in
              (tmp / "threads-windows-x64").read_bytes()
              and b"SleepConditionVariableCS" in
              (tmp / "threads-windows-x64").read_bytes(),
              "concurrency imports missing")
        check("threads mac pthread symbols",
              b"pthread_create" in
              (tmp / "threads-macos-arm64").read_bytes(),
              "pthread symbols missing")


        # Locked network (iterations 30 and 35): TCP and UDP, only
        # to a host and port the runner granted exactly.
        def ps(text):
            raw = text.encode()
            return [104, len(raw)] + list(raw)

        def seal_net(name, text, args):
            path = tmp / f"{name}.machina"
            path.write_text(text)
            sealed = run(["seal", str(path)])
            if sealed.returncode != 0:
                return sealed, None
            return sealed, run(["run"] + args + [str(path)])

        server_path = ROOT / "examples" / "server.machina"
        grant_args = ["--allow-effects", "65",
                      "--allow-listen", "tcp:127.0.0.1:0",
                      "--allow-net", "tcp:127.0.0.1:0"]
        server_want = ("HTTP/1.0 200 OK\n"
                       "Content-Type: text/plain\n\n"
                       "Hello from Machina server\n")
        got = run(["run"] + grant_args + [str(server_path)])
        check("server example granted",
              got.returncode == 0 and got.stdout == server_want,
              f"{got.stdout!r} {got.stderr!r}")
        got = run(["run", "--allow-effects", "65",
                   str(server_path)])
        check("server example no grant no network",
              got.returncode == 0 and got.stdout == "\n",
              f"{got.stdout!r} {got.stderr!r}")
        got = run(["run"] + grant_args[2:] + [str(server_path)])
        check("server example effect grant required",
              got.returncode != 0 and "E200" in got.stderr,
              got.stderr)
        got = run(["verify", str(server_path)])
        check("server verify notes network",
              "network" in got.stdout
              and "--allow-net" in got.stdout
              and "verify: PASS" in got.stdout, got.stdout)
        got = run(["explain", str(server_path)])
        check("server explain grant in words",
              "TCP, UDP, and encrypted TLS" in got.stdout
              and "runner granted" in got.stdout
              and "plain TCP under a tcp grant" in got.stdout
              and "unknown value" not in got.stdout, got.stdout)
        for bad in ("bogus", "udp:127.0.0.1", "tcp:[::1]",
                    "udp:[::1]x:0", "udp:*:80",
                    "tcp:127.0.0.1:08080", "tcp:*:80",
                    "tcp:127.0.0.1", "tcp:999.1.1.1:80",
                    "tcp:127.0.0.1:65536",
                    "tcp:-bad.example:80"):
            got = run(["run", "--allow-effects", "65",
                       "--allow-net", bad, str(server_path)])
            check(f"bad grant {bad} refused",
                  got.returncode == 2
                  and "bad network grant" in got.stderr,
                  f"rc={got.returncode} {got.stderr!r}")
        many = ["run", "--allow-effects", "65"]
        for i in range(17):
            many += ["--allow-net", f"tcp:127.0.0.1:{1000 + i}"]
        got = run(many + [str(server_path)])
        check("too many grants refused",
              got.returncode == 2
              and "bad network grant" in got.stderr, got.stderr)

        def echo_program(host):
            body = [
                ps(host), push_int(0), [951], [402, 4], [402, 0],
                [401, 0], [957], [402, 3], [402, 0],
                ps(host), [401, 3], [950], [402, 4], [402, 1],
                [401, 1], ps("ping"), [954], [402, 4], [105],
                [402, 1],
                [401, 0], [952], [402, 4], [402, 2], [402, 0],
                [401, 2], push_int(64), [953], [402, 4], [402, 5],
                [402, 2],
                [401, 2], [401, 5], [954], [402, 4], [105],
                [402, 2],
                [401, 2], [955], [105],
                [401, 1], push_int(64), [953], [402, 4], [402, 5],
                [402, 1],
                [401, 5], [704], [105], [705],
                [401, 1], [955], [105],
                [401, 0], [956], [105],
                [505]]
            return program(body, locals_=6, effects=65)

        sealed_echo, got = seal_net("net-echo", echo_program("127.0.0.1"),
                          grant_args)
        check("granted loopback echo",
              got is not None and got.stdout == "ping\n",
              f"{got.stdout if got else None!r} "
              f"{got.stderr if got else sealed_echo.stderr!r}")
        _, got = seal_net(
            "net-echo-hostname", echo_program("localhost"),
            ["--allow-effects", "65",
             "--allow-listen", "tcp:localhost:0",
             "--allow-net", "tcp:localhost:0"])
        check("granted hostname echo interpreter",
              got is not None and got.stdout == "ping\n",
              f"{got.stdout if got else None!r} "
              f"{got.stderr if got else ''!r}")

        connect_body = [ps("127.0.0.1"), push_int(9), [950],
                        [703], [705], [955], [105], [505]]
        connect_prog = program(connect_body, effects=65)
        for name, args in (
                ("net-no-grant", ["--allow-effects", "65"]),
                ("net-wrong-host",
                 ["--allow-effects", "65", "--allow-net",
                  "tcp:127.0.0.2:9"]),
                ("net-wrong-port",
                 ["--allow-effects", "65", "--allow-net",
                  "tcp:127.0.0.1:10"]),
                ("net-listen-grant-is-not-connect",
                 ["--allow-effects", "65", "--allow-listen",
                  "tcp:127.0.0.1:9"])):
            _, got = seal_net(name, connect_prog, args)
            check(name + " refused as value",
                  got is not None and got.stdout == "false\n",
                  f"{got.stdout if got else None!r}")

        # Accept timeout: bounded, answered as a value.
        timeout_body = [
            ps("127.0.0.1"), push_int(0), [951], [402, 2],
            [402, 0], [401, 0], [952], [703], [705],
            [955], [105], [956], [105], [505]]
        _, got = seal_net(
            "net-accept-timeout",
            program(timeout_body, locals_=3, effects=65),
            ["--allow-effects", "65", "--allow-listen",
             "tcp:127.0.0.1:0"])
        check("accept timeout is false",
              got is not None and got.stdout == "false\n",
              f"{got.stdout if got else None!r}")

        # Read chunk cap and write byte cap refuse as values.
        cap_body = [
            ps("127.0.0.1"), push_int(0), [951], [402, 4],
            [402, 0], [401, 0], [957], [402, 3], [402, 0],
            ps("127.0.0.1"), [401, 3], [950], [402, 4], [402, 1],
            ps("x"), push_int(16777217), [660], [402, 5], [105],
            [401, 1], [401, 5], [954], [703], [705], [105],
            [402, 1],
            [401, 1], push_int(65537), [953], [703], [705],
            [105], [402, 1],
            [401, 0], [952], [402, 4], [402, 2], [402, 0],
            [401, 2], [955], [105],
            [401, 1], [955], [105],
            [401, 0], [956], [105], [505]]
        sealed_caps, got = seal_net("net-caps",
                          program(cap_body, locals_=6,
                                  effects=65),
                          grant_args)
        check("network byte caps refused",
              got is not None
              and got.stdout == "false\nfalse\n",
              f"{got.stdout if got else None!r} "
              f"{got.stderr if got else sealed_caps.stderr!r}")

        # Listener cap: the seventeenth listener is refused.
        cap_listen = []
        for i in range(17):
            cap_listen += [ps("127.0.0.1"), push_int(0), [951]]
            if i == 16:
                cap_listen += [[703], [705]]
            else:
                cap_listen += [[105]]
            cap_listen += [[402, i]]
        for i in range(17):
            cap_listen += [[404, i]]
        cap_listen += [[505]]
        _, got = seal_net(
            "net-listener-cap",
            program(cap_listen, locals_=17, effects=65),
            ["--allow-effects", "65", "--allow-listen",
             "tcp:127.0.0.1:0"])
        check("listener cap refused as value",
              got is not None and got.stdout == "false\n",
              f"{got.stdout if got else None!r}")

        # Checker: close exactly once, no clone, effect declared,
        # connection and listener are not sendable.
        expect_seal_reject(
            tmp, "double close refused",
            program([ps("127.0.0.1"), push_int(9), [950], [105],
                     [955], [955], [105], [505]],
                    effects=65), "E344")
        expect_seal_reject(
            tmp, "clone connection refused",
            program([ps("127.0.0.1"), push_int(9), [950], [105],
                     [108], [955], [105], [955], [105], [505]],
                    effects=65), "E2")
        expect_seal_reject(
            tmp, "network needs declared effect",
            program(connect_body, effects=1), "E120")
        expect_seal_reject(
            tmp, "connection not sendable spawn",
            multi_program([
                (1, (), 0, 0, 321,
                 [ps("127.0.0.1"), push_int(9), [950], [105],
                  [930, 2, 1], [105], [105], [505]]),
                (2, (15,), 0, 0, 64, [[404, 0], [505]])]),
            "E3")
        expect_seal_reject(
            tmp, "connection not channel element",
            program([push_int(1), [932, 15], [105], [105], [505]],
                    effects=321), "E3")
        expect_seal_reject(
            tmp, "listener not channel element",
            program([push_int(1), [932, 14], [105], [105], [505]],
                    effects=321), "E3")

        # A record can hold a connection; split gives it back and
        # close still happens exactly once.
        record_body = [
            ps("127.0.0.1"), push_int(9), [950], [105],
            [620, 1], [402, 0], [401, 0], [623],
            [955], [703], [705], [505]]
        _, got = seal_net(
            "net-record-connection",
            program(record_body, locals_=1, effects=65,
                    shapes=[(1, [15])]),
            ["--allow-effects", "65"])
        check("record holds connection",
              got is not None and got.stdout == "true\n",
              f"{got.stdout if got else None!r} "
              f"{got.stderr if got else ''!r}")

        # Module-linked network program: the connect lives in an
        # imported module function.
        net_case = mod_root / "net"
        write_module(net_case, "client.machina", 2, 0,
                     [(5, (), 1, 3, 64,
                       [ps("127.0.0.1"), push_int(9), [950],
                        [402, 0], [955], [105], [401, 0],
                        [504]])],
                     exports=[(1, 5)])
        write_module(net_case, "main.machina", 1, 1,
                     [(1, (), 0, 0, 65,
                       [[503, 9001, 0], [703], [705], [505]])],
                     imports=[(1, 9001, 2, 5)])
        net_manifest = write_manifest(
            net_case, modules=[(2, "client.machina")])
        got = run(["run", "--allow-effects", "65",
                   str(net_manifest)])
        check("module-linked network refused without grant",
              got.stdout == "false\n",
              f"{got.stdout!r} {got.stderr!r}")

        # Native parity: all four targets emit, linux-x64 runs
        # granted and ungranted exactly like the interpreter, a
        # bad grant exits 2 before the program starts, and
        # ws2_32 appears only in network programs.
        for target in ("linux-x64", "linux-arm64",
                       "macos-arm64", "windows-x64"):
            out = tmp / f"server-{target}"
            got = run(["emit-bin", "--target", target,
                       str(server_path), str(out)])
            check(f"server emit-bin {target}",
                  got.returncode == 0 and out.exists(),
                  got.stderr)
        native = tmp / "server-linux-x64"
        got = subprocess.run([str(native)] + grant_args,
                             capture_output=True, text=True,
                             timeout=30)
        check("server native granted",
              got.returncode == 0 and got.stdout == server_want,
              f"{got.stdout!r} {got.stderr!r}")
        got = subprocess.run([str(native), "--allow-effects",
                              "65"], capture_output=True,
                             text=True, timeout=30)
        check("server native no grant no network",
              got.returncode == 0 and got.stdout == "\n",
              f"{got.stdout!r} {got.stderr!r}")
        got = subprocess.run([str(native), "--allow-net",
                              "bogus"], capture_output=True,
                             text=True, timeout=30)
        check("server native bad grant exits 2",
              got.returncode == 2
              and "bad network grant" in got.stderr,
              f"rc={got.returncode} {got.stderr!r}")
        check("server windows ws2 imports",
              b"ws2_32.dll" in
              (tmp / "server-windows-x64").read_bytes()
              and b"WSAStartup" in
              (tmp / "server-windows-x64").read_bytes(),
              "ws2_32 imports missing")
        check("threads windows has no ws2",
              b"ws2_32.dll" not in
              (tmp / "threads-windows-x64").read_bytes(),
              "concurrency program gained ws2_32")
        hello_win = tmp / "hello-windows-x64"
        got = run(["emit-bin", "--target", "windows-x64",
                   str(ROOT / "examples" / "hello.machina"),
                   str(hello_win)])
        check("hello windows has no ws2",
              got.returncode == 0
              and b"ws2_32.dll" not in hello_win.read_bytes(),
              got.stderr)

        # UDP and IPv6 (iteration 35): same locked grant rule,
        # protocol is part of the grant.
        udp_path = ROOT / "examples" / "udp.machina"
        udp_grants = ["--allow-effects", "65",
                      "--allow-listen", "udp:127.0.0.1:0",
                      "--allow-net", "udp:127.0.0.1:0"]
        udp_want = "ping from Machina\npong from Machina\n"
        got = run(["run"] + udp_grants + [str(udp_path)])
        check("udp example granted",
              got.returncode == 0 and got.stdout == udp_want,
              f"{got.stdout!r} {got.stderr!r}")
        got = run(["run", "--allow-effects", "65",
                   str(udp_path)])
        check("udp example no grant sends nothing",
              got.returncode == 0 and got.stdout == "\n\n",
              f"{got.stdout!r} {got.stderr!r}")
        got = run(["run", "--allow-effects", "65",
                   "--allow-listen", "tcp:127.0.0.1:0",
                   "--allow-net", "tcp:127.0.0.1:0",
                   str(udp_path)])
        check("tcp grant does not allow udp",
              got.stdout == "\n\n", f"{got.stdout!r}")
        got = run(["explain", str(udp_path)])
        check("udp explain in words",
              "bind UDP" in got.stdout
              and "datagram" in got.stdout
              and "unknown value" not in got.stdout, got.stdout)

        def udp_echo_program(host):
            body = [
                ps(host), push_int(0), [958], [402, 4], [402, 0],
                [401, 0], [962], [402, 3], [402, 0],
                ps(host), [401, 3], [959], [402, 4], [402, 1],
                [401, 1], ps("ping"), [960], [402, 4], [105],
                [402, 1],
                [401, 0], push_int(64), [961], [402, 4], [402, 5],
                [402, 0],
                [401, 0], [401, 5], [960], [402, 4], [105],
                [402, 0],
                [401, 1], push_int(64), [961], [402, 4], [402, 5],
                [402, 1],
                [401, 5], [704], [105], [705],
                [401, 1], [955], [105],
                [401, 0], [955], [105],
                [505]]
            return program(body, locals_=6, effects=65)

        # IPv6 loopback echo, bracketed grants, bare host.
        import socket as _socket
        have_v6 = True
        try:
            _probe = _socket.socket(_socket.AF_INET6,
                                    _socket.SOCK_DGRAM)
            _probe.bind(("::1", 0))
            _probe.close()
        except OSError:
            have_v6 = False
        if have_v6:
            _, got = seal_net(
                "udp6-echo", udp_echo_program("::1"),
                ["--allow-effects", "65",
                 "--allow-listen", "udp:[::1]:0",
                 "--allow-net", "udp:[::1]:0"])
            check("udp ipv6 loopback echo",
                  got is not None and got.stdout == "ping\n",
                  f"{got.stdout if got else None!r} "
                  f"{got.stderr if got else ''!r}")
            _, got = seal_net(
                "tcp6-echo", echo_program("::1"),
                ["--allow-effects", "65",
                 "--allow-listen", "tcp:[::1]:0",
                 "--allow-net", "tcp:[::1]:0"])
            check("tcp ipv6 loopback echo",
                  got is not None and got.stdout == "ping\n",
                  f"{got.stdout if got else None!r}")

        # Oversize datagram and receive timeout are values.
        over_body = [
            ps("127.0.0.1"), push_int(0), [958], [402, 4],
            [402, 0], [401, 0], [962], [402, 3], [402, 0],
            ps("127.0.0.1"), [401, 3], [959], [402, 4], [402, 1],
            ps("x"), push_int(16385), [660], [402, 5], [105],
            [401, 1], [401, 5], [960], [703], [705], [105],
            [402, 1],
            [401, 0], push_int(64), [961], [703], [705],
            [105], [402, 0],
            [401, 1], [955], [105],
            [401, 0], [955], [105], [505]]
        _, got = seal_net("udp-oversize-timeout",
                          program(over_body, locals_=6,
                                  effects=65),
                          udp_grants)
        check("udp oversize sends nothing, recv times out",
              got is not None
              and got.stdout == "false\nfalse\n",
              f"{got.stdout if got else None!r}")

        # Checker: UDP operand types and effect.
        expect_seal_reject(
            tmp, "udp bind needs string host",
            program([push_int(1), push_int(0), [958], [105],
                     [955], [105], [505]], effects=65), "E364")
        expect_seal_reject(
            tmp, "udp send needs string",
            program([ps("127.0.0.1"), push_int(9), [959], [105],
                     push_int(1), [960], [105], [105],
                     [955], [105], [505]], effects=65), "E365")
        expect_seal_reject(
            tmp, "udp needs declared effect",
            program([ps("127.0.0.1"), push_int(9), [959], [105],
                     [955], [105], [505]], effects=1), "E120")

        # Native parity: all four targets emit, linux-x64 runs
        # granted and ungranted, bad grant exits 2.
        for target in ("linux-x64", "linux-arm64",
                       "macos-arm64", "windows-x64"):
            out = tmp / f"udp-{target}"
            got = run(["emit-bin", "--target", target,
                       str(udp_path), str(out)])
            check(f"udp emit-bin {target}",
                  got.returncode == 0 and out.exists(),
                  got.stderr)
        native_udp = tmp / "udp-linux-x64"
        got = subprocess.run([str(native_udp)] + udp_grants,
                             capture_output=True, text=True,
                             timeout=30)
        check("udp native granted",
              got.returncode == 0 and got.stdout == udp_want,
              f"{got.stdout!r} {got.stderr!r}")
        got = subprocess.run([str(native_udp),
                              "--allow-effects", "65"],
                             capture_output=True, text=True,
                             timeout=30)
        check("udp native no grant sends nothing",
              got.returncode == 0 and got.stdout == "\n\n",
              f"{got.stdout!r} {got.stderr!r}")
        got = subprocess.run([str(native_udp), "--allow-net",
                              "udp:[::1]x:0"],
                             capture_output=True, text=True,
                             timeout=30)
        check("udp native bad grant exits 2",
              got.returncode == 2
              and "bad network grant" in got.stderr,
              f"rc={got.returncode} {got.stderr!r}")
        check("udp windows recvfrom import",
              b"recvfrom" in
              (tmp / "udp-windows-x64").read_bytes(),
              "recvfrom import missing")


        # TLS client (iteration 39): Route A operating system
        # TLS, Linux interpreter through OpenSSL dlopen.
        # Verification mandatory, no insecure bypass, grant
        # protocol word tls exact. A local self-signed server
        # proves reject without CA, accept with --tls-ca, and
        # reject wrong hostname even with CA.
        tls_path = ROOT / "examples" / "tls.machina"
        got = run(["run", "--allow-effects", "65", str(tls_path)])
        check("tls example no grant sends nothing",
              got.returncode == 0 and got.stdout == "\n",
              f"{got.stdout!r} {got.stderr!r}")
        got = run(["run", "--allow-effects", "65",
                   "--allow-net", "tcp:localhost:18443",
                   str(tls_path)])
        check("tcp grant does not allow tls",
              got.returncode == 0 and got.stdout == "\n",
              f"{got.stdout!r} {got.stderr!r}")
        got = run(["explain", str(tls_path)])
        check("tls explain in words",
              "encrypted TLS connection to" in got.stdout
              and "certificate must name" in got.stdout
              and "--allow-net tls:HOST:PORT" in got.stdout
              and "unknown value" not in got.stdout, got.stdout)
        got = run(["verify", str(tls_path)])
        check("tls verify notes route and native targets",
              "tls" in got.stdout
              and "no insecure" in got.stdout
              and "TLS_CONNECT (963)" in got.stdout
              and "verify: PASS" in got.stdout, got.stdout)
        # Mac TLS structure (iteration 40): SecureTransport
        # branch compiles on Linux under the stub define, both
        # cipher suite widths, and names every symbol it loads.
        # Proved on the maintainer MacBook 2027-01-01:
        # ungranted blank, self-signed rejected, CA accepted,
        # pong received.
        mac_source = (ROOT / "src" / "machina.c").read_text()
        mac_symbols = [
            "SSLCreateContext", "SSLSetIOFuncs",
            "SSLSetPeerDomainName", "SSLSetSessionOption",
            "SSLSetProtocolVersionMin", "SSLSetALPNProtocols",
            "SSLHandshake", "SSLCopyPeerTrust",
            "SSLCopyPeerCertificates",
            "SecTrustCreateWithCertificates",
            "CFErrorCopyDescription", "CFErrorGetCode",
            "CFStringGetCString",
            "SecPolicyCreateSSL", "SecTrustSetPolicies",
            "SecTrustSetAnchorCertificates",
            "SecTrustSetAnchorCertificatesOnly",
            "SecTrustEvaluateWithError",
            "SecCertificateCreateWithData",
            "CFStringCreateWithCString", "CFDataCreate",
            "CFArrayCreate", "kCFTypeArrayCallBacks"]
        check("tls mac symbols named",
              all(name in mac_source for name in mac_symbols)
              and "SecureTransport" in mac_source
              and "mac_tls_verify_peer" in mac_source
              and "fresh trust object" in mac_source,
              "mac tls symbol missing from source")
        check("tls mac deadline enforced every loop",
              "mac_tls_now_ms() >= deadline" in mac_source
              and "want_read" in mac_source
              and "want_write" in mac_source
              and "make tls-test-server" in mac_source,
              "mac tls deadline guard missing from source")
        makefile = (ROOT / "Makefile").read_text()
        check("plain make output and tls test server target",
              "Building $(2)..." in makefile
              and "Build failed. Compiler command was:"
              in makefile
              and "tls-test-server:" in makefile
              and "tests/tls-test-server.py" in makefile,
              "plain build or tls-test-server missing")
        tls_server = (ROOT / "tests" /
                      "tls-test-server.py").read_text()
        check("tls test server answers on its own",
              "CA:TRUE" in tls_server
              and "pong from Machina" in tls_server
              and "Do not commit them" in tls_server
              and "5 seconds" in tls_server,
              "tls test server missing auto reply or cleanup")
        for label, extra in (("32", []),
                             ("16", ["-DMACHINA_TLS_MAC_CIPHER16"])):
            got = subprocess.run(
                ["cc", "-std=c11", "-fsyntax-only", "-Wall",
                 "-Wextra", "-Werror=incompatible-pointer-types",
                 "-Werror=implicit-function-declaration",
                 "-Werror=format",
                 "-DMACHINA_TLS_MAC_STUB"] + extra +
                [str(ROOT / "src" / "machina.c")],
                capture_output=True, text=True, timeout=120)
            check(f"tls mac stub compiles cipher{label}",
                  got.returncode == 0, got.stderr[-500:])
        # Windows TLS structure (iteration 41): Schannel
        # branch compiles on Linux under the stub define and
        # names every symbol it loads from secur32.dll and
        # crypt32.dll. No mingw cross compiler on the build
        # host, so no cross-compile proof; unproved until a
        # real Windows verdict, stated in verify output.
        win_symbols = [
            "secur32.dll", "crypt32.dll",
            "AcquireCredentialsHandleA",
            "InitializeSecurityContextA",
            "QueryContextAttributesA", "EncryptMessage",
            "DecryptMessage", "ApplyControlToken",
            "DeleteSecurityContext", "FreeCredentialsHandle",
            "FreeContextBuffer", "CertGetCertificateChain",
            "CertVerifyCertificateChainPolicy",
            "CertFreeCertificateChain", "CertOpenStore",
            "CertCloseStore",
            "CertAddCertificateContextToStore",
            "CertCreateCertificateContext",
            "CertFreeCertificateContext",
            "CryptStringToBinaryA", "LoadLibraryA",
            "GetProcAddress"]
        check("tls windows symbols named",
              all(name in mac_source for name in win_symbols)
              and "Schannel" in mac_source
              and "win_tls_verify_peer" in mac_source
              and "win_tls_handshake_loop" in mac_source
              and "MACHINA_TLS_WIN_STUB" in mac_source,
              "windows tls symbol missing from source")
        check("tls windows manual validation flags",
              "SCH_CRED_MANUAL_CRED_VALIDATION" in mac_source
              and "SCH_USE_STRONG_CRYPTO" in mac_source
              and "SP_PROT_TLS1_2" in mac_source
              and "SP_PROT_TLS1_3" in mac_source
              and "CERT_CHAIN_POLICY_SSL" in mac_source
              and "SECPKG_ATTR_REMOTE_CERT_CONTEXT"
                  in mac_source
              and "SECPKG_ATTR_STREAM_SIZES" in mac_source
              and "SECBUFFER_APPLICATION_PROTOCOLS"
                  in mac_source
              and "SECBUFFER_EXTRA" in mac_source
              and "SCHANNEL_SHUTDOWN" in mac_source
              and "root_is_anchor" in mac_source
              and "SECURITY_FLAG_IGNORE_UNKNOWN_CA"
                  in mac_source
              and "CERT_CHAIN_CACHE_ONLY_URL_RETRIEVAL"
                  in mac_source
              and "never plain" in mac_source,
              "windows tls manual validation flag missing")
        got = subprocess.run(
            ["cc", "-std=c11", "-fsyntax-only", "-Wall",
             "-Wextra", "-Werror=incompatible-pointer-types",
             "-Werror=implicit-function-declaration",
             "-Werror=format",
             "-DMACHINA_TLS_WIN_STUB",
             str(ROOT / "src" / "machina.c")],
            capture_output=True, text=True, timeout=120)
        check("tls windows stub compiles",
              got.returncode == 0, got.stderr[-500:])
        # Windows portability guards, from the first real
        # Windows CI compile: near is a Windows macro,
        # _mkdir needs direct.h, realpath and lstat and
        # open_memstream do not exist there, LoadCursorW
        # takes a wide resource name, and %zu needs the
        # MinGW ANSI stdio family. The stub compile above
        # cannot see the _WIN32 branches, so name the
        # spellings here; CI on a Windows runner is the
        # proof, still pending its first green run.
        check("windows portability guards named",
              "__USE_MINGW_ANSI_STDIO" in mac_source
              and "#include <direct.h>" in mac_source
              and "_mkdir(" in mac_source
              and "_fullpath(" in mac_source
              and "GetFinalPathNameByHandleA" in mac_source
              and "MAKEINTRESOURCEW(32512)" in mac_source
              and "path_exists_nofollow" in mac_source
              and "canonical_path" in mac_source
              and "gnu_printf" in mac_source
              and "uint64_t near =" not in mac_source
              and "open_memstream(&" not in mac_source
              and "LoadCursorW(NULL, IDC_ARROW)"
                  not in mac_source,
              "windows portability guard missing")
        got = run(["verify", str(tls_path)])
        check("tls verify mac and windows proved",
              "proved on a real Mac" in got.stdout
              and "Schannel" in got.stdout
              and "proved in GitHub" in got.stdout
              and "Actions" in got.stdout,
              got.stdout)
        for target in ("linux-arm64",):
            out = tmp / f"tls-{target}"
            got = run(["emit-bin", "--target", target,
                       str(tls_path), str(out)])
            check(f"tls emit-bin {target} refuses E300 named",
                  got.returncode != 0 and "E300" in got.stderr
                  and "TLS_CONNECT" in got.stderr, got.stderr)
        out = tmp / "tls-macos-arm64"
        got = run(["emit-bin", "--target", "macos-arm64",
                   str(tls_path), str(out)])
        check("tls emit-bin macos-arm64 Mach-O TLS binding",
              got.returncode == 0 and out.exists()
              and "TLS binding for dlopen and dlsym only"
                  in got.stdout, got.stdout + got.stderr)
        out = tmp / "tls-windows-x64.exe"
        got = run(["emit-bin", "--target", "windows-x64",
                   str(tls_path), str(out)])
        check("tls emit-bin windows-x64 PE TLS runtime",
              got.returncode == 0 and out.exists()
              and "TLS runtime loads secur32" in got.stdout,
              got.stdout + got.stderr)
        out = tmp / "tls-linux-x64"
        got = run(["emit-bin", "--target", "linux-x64",
                   str(tls_path), str(out)])
        check("tls emit-bin linux-x64 dynamic elf",
              got.returncode == 0 and out.exists()
              and "dynamic ELF" in got.stdout
              and "libc" in got.stdout, got.stderr)
        got = run(["emit-asm", str(tls_path),
                   str(tmp / "tls.s")])
        check("tls emit-asm refuses E300 named",
              got.returncode != 0 and "E300" in got.stderr
              and "TLS_CONNECT" in got.stderr, got.stderr)
        expect_seal_reject(
            tmp, "tls connect needs string host",
            program([push_int(1), push_int(443), [963], [105],
                     [955], [105], [505]], effects=65), "E371")
        expect_seal_reject(
            tmp, "tls needs declared effect",
            program([ps("localhost"), push_int(443), [963],
                     [105], [955], [105], [505]], effects=1),
            "E120")
        got = run(["run", "--allow-effects", "65",
                   "--allow-net", "tls:*:443", str(tls_path)])
        check("bad tls grant refused",
              got.returncode == 2
              and "bad network grant" in got.stderr, got.stderr)
        got = run(["run", "--allow-effects", "65",
                   "--tls-ca", str(tmp / "no-such-ca.pem"),
                   str(tls_path)])
        check("missing tls-ca file exits 2",
              got.returncode == 2 and "--tls-ca" in got.stderr,
              got.stderr)

        import socket as _tls_socket
        import ssl as _ssl
        import threading as _threading

        def make_cert(name, dns_name):
            cert = tmp / f"{name}-cert.pem"
            key = tmp / f"{name}-key.pem"
            made = subprocess.run(
                ["openssl", "req", "-x509", "-newkey",
                 "rsa:2048", "-keyout", str(key), "-out",
                 str(cert), "-days", "2", "-nodes", "-subj",
                 f"/CN={dns_name}", "-addext",
                 "subjectAltName=" + (
                     f"IP:{dns_name}"
                     if dns_name[0].isdigit()
                     else f"DNS:{dns_name}")],
                capture_output=True, text=True, timeout=60)
            return cert, key, made

        class TlsEchoServer:
            def __init__(self, cert, key):
                self.ctx = _ssl.SSLContext(
                    _ssl.PROTOCOL_TLS_SERVER)
                self.ctx.load_cert_chain(str(cert), str(key))
                self.ctx.minimum_version = _ssl.TLSVersion.TLSv1_2
                self.ctx.set_alpn_protocols(["http/1.1"])
                self.sock = _tls_socket.socket()
                self.sock.setsockopt(_tls_socket.SOL_SOCKET,
                                     _tls_socket.SO_REUSEADDR, 1)
                self.sock.bind(("127.0.0.1", 0))
                self.port = self.sock.getsockname()[1]
                self.sock.listen(5)
                self.sock.settimeout(0.5)
                self.received = []
                self.handshakes = []
                self.failures = 0
                self.stop = False
                self.thread = _threading.Thread(
                    target=self.serve, daemon=True)
            def serve(self):
                while not self.stop:
                    try:
                        conn, _ = self.sock.accept()
                    except OSError:
                        continue
                    conn.settimeout(5)
                    try:
                        tls = self.ctx.wrap_socket(
                            conn, server_side=True)
                        self.handshakes.append(
                            (tls.version(),
                             tls.selected_alpn_protocol()))
                        data = tls.recv(4096)
                        if data:
                            self.received.append(data)
                            tls.sendall(data)
                        tls.close()
                    except Exception:
                        self.failures += 1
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

        def tls_echo_program(port, host="localhost"):
            body = [
                ps(host), push_int(port), [963],
                [402, 1], [402, 0],
                [401, 0], ps("ping from Machina\n"), [954],
                [402, 1], [105], [402, 0],
                [401, 0], push_int(4096), [953],
                [402, 1], [402, 2], [402, 0],
                [401, 2], [704], [105], [705],
                [401, 0], [955], [105], [505]]
            return program(body, locals_=3, effects=65)

        cert, key, made = make_cert("tls-localhost", "localhost")
        check("tls test certificate made",
              made.returncode == 0 and cert.exists(),
              made.stderr)
        if made.returncode == 0:
            with TlsEchoServer(cert, key) as server:
                prog = tls_echo_program(server.port)
                _, got = seal_net(
                    "tls-no-grant", prog,
                    ["--allow-effects", "65"])
                check("tls ungranted no bytes",
                      got is not None and got.stdout == "\n"
                      and server.received == []
                      and server.handshakes == [],
                      f"{got.stdout if got else None!r}")
                _, got = seal_net(
                    "tls-tcp-grant", prog,
                    ["--allow-effects", "65", "--allow-net",
                     f"tcp:localhost:{server.port}"])
                check("tls tcp grant sends no bytes",
                      got is not None and got.stdout == "\n"
                      and server.received == []
                      and server.handshakes == [],
                      f"{got.stdout if got else None!r}")
                _, got = seal_net(
                    "tls-self-signed", prog,
                    ["--allow-effects", "65", "--allow-net",
                     f"tls:localhost:{server.port}"])
                check("tls self-signed rejected no program bytes",
                      got is not None and got.stdout == "\n"
                      and "tls:" in got.stderr
                      and "trusted root" in got.stderr
                      and server.received == [],
                      f"{got.stdout if got else None!r} "
                      f"{got.stderr if got else ''!r}")
                _, got = seal_net(
                    "tls-ca-accept", prog,
                    ["--allow-effects", "65", "--allow-net",
                     f"tls:localhost:{server.port}",
                     "--tls-ca", str(cert)])
                check("tls ca accept echo encrypted",
                      got is not None
                      and got.stdout == "ping from Machina\n\n"
                      and server.received ==
                          [b"ping from Machina\n"]
                      and len(server.handshakes) == 1
                      and server.handshakes[0][1] == "http/1.1"
                      and server.handshakes[0][0] in
                          ("TLSv1.3", "TLSv1.2"),
                      f"{got.stdout if got else None!r} "
                      f"{got.stderr if got else ''!r} "
                      f"{server.handshakes!r}")
            wrong_cert, wrong_key, wrong_made = make_cert(
                "tls-wrong", "other.example")
            check("tls wrong-name certificate made",
                  wrong_made.returncode == 0, wrong_made.stderr)
            if wrong_made.returncode == 0:
                with TlsEchoServer(wrong_cert,
                                   wrong_key) as server:
                    _, got = seal_net(
                        "tls-wrong-hostname",
                        tls_echo_program(server.port),
                        ["--allow-effects", "65",
                         "--allow-net",
                         f"tls:localhost:{server.port}",
                         "--tls-ca", str(wrong_cert)])
                    check("tls wrong hostname rejected with ca",
                          got is not None
                          and got.stdout == "\n"
                          and "certificate does not name"
                              in got.stderr
                          and server.received == [],
                          f"{got.stdout if got else None!r} "
                          f"{got.stderr if got else ''!r}")

        # TLS server (iteration 42): Linux interpreter first.
        # NET_LISTEN under an exact tls listen grant makes a
        # TLS listener, TLS_ACCEPT 964 handshakes before the
        # program sees a connection, runner --tls-cert and
        # --tls-key only, plain TCP refused, never plain.
        tls_server_path = ROOT / "examples" / "tls-server.machina"
        got = run(["check", str(tls_server_path)])
        check("tls server example checks",
              got.returncode == 0, got.stderr)
        got = run(["run", "--allow-effects", "65",
                   str(tls_server_path)])
        check("tls server ungranted blank",
              got.returncode == 0 and got.stdout == "\n"
              and "no listen grant" in got.stderr,
              f"{got.stdout!r} {got.stderr!r}")
        got = run(["explain", str(tls_server_path)])
        check("tls server explain in words",
              "encrypted TLS under a tls grant" in got.stdout
              and "next encrypted TLS connection accepted"
                  in got.stdout
              and "plain TCP is refused" in got.stdout
              and "unknown value" not in got.stdout, got.stdout)
        got = run(["verify", str(tls_server_path)])
        check("tls server verify notes platforms and native",
              "tls server" in got.stdout
              and "--tls-cert" in got.stdout
              and "TLS_ACCEPT (964)" in got.stdout
              and "verify: PASS" in got.stdout, got.stdout)
        for target in ("linux-arm64",):
            out = tmp / f"tls-server-{target}"
            got = run(["emit-bin", "--target", target,
                       str(tls_server_path), str(out)])
            check(f"tls server emit-bin {target} refuses E300",
                  got.returncode != 0 and "E300" in got.stderr
                  and "TLS_ACCEPT" in got.stderr, got.stderr)
        out = tmp / "tls-server-macos-arm64"
        got = run(["emit-bin", "--target", "macos-arm64",
                   str(tls_server_path), str(out)])
        check("tls server emit-bin macos-arm64 Mach-O",
              got.returncode == 0 and out.exists()
              and "TLS binding for dlopen and dlsym only"
                  in got.stdout, got.stdout + got.stderr)
        out = tmp / "tls-server-windows-x64.exe"
        got = run(["emit-bin", "--target", "windows-x64",
                   str(tls_server_path), str(out)])
        check("tls server emit-bin windows-x64 PE",
              got.returncode == 0 and out.exists()
              and "TLS runtime loads secur32" in got.stdout,
              got.stdout + got.stderr)
        got = run(["emit-asm", str(tls_server_path),
                   str(tmp / "tls-server.s")])
        check("tls server emit-asm refuses E300 named",
              got.returncode != 0 and "E300" in got.stderr
              and ("TLS_ACCEPT" in got.stderr
                   or "NET_LISTEN" in got.stderr), got.stderr)
        out = tmp / "tls-server-linux-x64"
        got = run(["emit-bin", "--target", "linux-x64",
                   str(tls_server_path), str(out)])
        check("tls server emit-bin linux-x64 dynamic elf",
              got.returncode == 0 and out.exists()
              and "dynamic ELF" in got.stdout, got.stderr)
        expect_seal_reject(
            tmp, "tls accept needs listener",
            program([push_int(1), [964], [105], [955], [105],
                     [505]], effects=65), "E372")
        expect_seal_reject(
            tmp, "tls accept needs declared effect",
            program([ps("localhost"), push_int(18444), [951],
                     [402, 1], [402, 0], [401, 0], [964],
                     [402, 1], [402, 2], [402, 0], [401, 2],
                     [955], [105], [401, 0], [956], [105],
                     [505]], locals_=3, effects=1), "E120")
        got = run(["run", "--allow-effects", "65",
                   "--tls-cert", str(tmp / "no-cert.pem"),
                   str(tls_server_path)])
        check("tls cert without key exits 2",
              got.returncode == 2 and "--tls-cert" in got.stderr
              and "--tls-key" in got.stderr, got.stderr)
        bad_cert = tmp / "bad-cert.pem"
        bad_cert.write_text("not a certificate\n")
        bad_key = tmp / "bad-key.pem"
        bad_key.write_text("not a key\n")
        got = run(["run", "--allow-effects", "65",
                   "--tls-cert", str(bad_cert),
                   "--tls-key", str(bad_key),
                   str(tls_server_path)])
        check("tls bad cert or key exits 2",
              got.returncode == 2
              and "bad or they do not match" in got.stderr,
              f"rc={got.returncode} {got.stderr!r}")
        check("tls server symbols named",
              all(name in mac_source for name in (
                  "TLS_server_method", "SSL_accept",
                  "SSL_CTX_use_certificate_chain_file",
                  "SSL_CTX_use_PrivateKey_file",
                  "SSL_CTX_check_private_key",
                  "SSL_CTX_set_alpn_select_cb",
                  "SSL_select_next_proto",
                  "tls_server_ctx_new", "net_accept_tls",
                  "SSLSetCertificate",
                  "SSLSetClientSideAuthenticate",
                  "SecKeyCreateWithData", "SecIdentityCreate",
                  "kSecAttrKeyTypeECSECPrimeRandom",
                  "mac_tls_server_certificates",
                  "mac_tls_unwrap_key"))
              and "no client certificate is" in mac_source
              and "SNI ignored" in mac_source
              and "no keychain" in mac_source,
              "tls server symbol missing from source")
        check("tls server test target",
              "tls-server-test:" in makefile
              and "tests/tls-server-test.py" in makefile,
              "tls-server-test target missing")
        # Mac server failure on the maintainer MacBook,
        # 2027-01-01: curl empty, server stderr empty, so a
        # silent setup stage or a would-block deadlock. The
        # guards: bytes moved in a callback retry the
        # handshake at once, every setup stage names itself
        # with its OSStatus, key size and can-sign are set
        # on import, ALPN refusal on the server is logged
        # and non-fatal, cipher list has logged fallbacks.
        check("tls mac server failure guards named",
              "conn->moved > 0" in mac_source
              and "mac_tls_stage_fail" in mac_source
              and "SSLSetCertificate" in mac_source
              and "kSecAttrKeySizeInBits" in mac_source
              and "kSecAttrCanSign" in mac_source
              and "CFNumberCreate" in mac_source
              and "SSLGetNegotiatedCipher" in mac_source
              and "continuing without" in mac_source
              and "cipher fallback" in mac_source
              and "handshake timed out" in mac_source
              and "SecKeyCreate" in mac_source,
              "mac server failure guard missing")
        tls_server_test = (ROOT / "tests" /
                           "tls-server-test.py").read_text()
        check("tls server test prints server stderr",
              "Server stderr:" in tls_server_test
              and '"-sS"' in tls_server_test,
              "tls-server-test hides server stderr")
        # Mac server round 2, 2027-01-01: curl exit 7
        # connection refused, both streams empty, a listen
        # stage failed silently. Guards: listen stage
        # logging in source, 127.0.0.1 deterministic test,
        # wait for listening line, curl retry, server poll.
        check("tls listen stage logging named",
              all(name in mac_source for name in (
                  "listen grant matched",
                  "loading server identity",
                  "server identity loaded",
                  "listen resolve",
                  "listen socket failed",
                  "listen bind failed",
                  "listening on",
                  "no listen grant",
                  "net_family_name",
                  "net_last_error"))
              and "127.0.0.1" in tls_server_test
              and "IP:127.0.0.1" in tls_server_test
              and "wait_listening" in tls_server_test
              and "server poll" in tls_server_test,
              "listen stage logging guard missing")
        # Mac server round 3, 2027-01-02: poll -10 SIGBUS,
        # both streams empty. Cause: CF constants loaded by
        # dlsym give the address of the variable, and that
        # address was passed as the CF object itself.
        # Startup identity validation crashed before any
        # log. Guard: every CF object constant goes through
        # mac_tls_const, which reads through the slot.
        # Callback struct tables keep their direct address.
        check("tls mac CF constants dereferenced",
              "mac_tls_const" in mac_source
              and 'dlsym(sec, "kSecAttr' not in mac_source
              and 'dlsym(cf, "kCFBooleanTrue")'
                  not in mac_source
              and 'dlsym(cf, "kCFTypeArrayCallBacks")'
                  in mac_source,
              "CF constant loaded without dereference")
        # Windows server, iteration 44: Schannel accept
        # loop, named NCrypt identity in the machine key
        # store, deleted on release, mismatch refused by
        # public half compare before Schannel runs.
        # Unproved until the GitHub Actions Windows run;
        # the stub compile above covers syntax only.
        check("tls windows server symbols named",
              all(name in mac_source for name in (
                  "ncrypt.dll", "AcceptSecurityContext",
                  "CertSetCertificateContextProperty",
                  "NCryptOpenStorageProvider",
                  "NCryptImportKey", "NCryptExportKey",
                  "NCryptSetProperty", "NCryptFreeObject",
                  "NCryptFinalizeKey", "NCryptDeleteKey",
                  "CryptAcquireCertificatePrivateKey",
                  "Microsoft Software Key Storage Provider",
                  "RSAPRIVATEBLOB", "ECCPRIVATEBLOB",
                  "RSAPUBLICBLOB", "ECCPUBLICBLOB",
                  "win_tls_server_ctx_new",
                  "win_tls_accept_loop",
                  "win_tls_key_matches_cert"))
              and "server_ok" in mac_source,
              "windows server symbol missing from source")
        check("tls windows server guards named",
              "CERT_NCRYPT_KEY_HANDLE_PROP_ID" in mac_source
              and "SECPKG_CRED_INBOUND" in mac_source
              and "SP_PROT_TLS1_2_SERVER" in mac_source
              and "SP_PROT_TLS1_3_SERVER" in mac_source
              and "SCH_CRED_DISABLE_RECONNECTS" in mac_source
              and "SECPKG_ATTR_CONNECTION_INFO" in mac_source
              and "no client certificate is" in mac_source
              and "random name" in mac_source
              and "does not match leaf" in mac_source
              and "windows server handshake ok" in mac_source
              and "windows server handshake" in mac_source
              and "memset(blob, 0, blob_len)" in mac_source
              and "memset(key_bytes, 0, key_len)"
                  in mac_source,
              "windows server guard missing")
        # Windows server CI round 1, 2027-01-02: client
        # cases pass, server acquire fails
        # SEC_E_NO_CREDENTIALS 0x8009030e. Cause: Schannel
        # in LSASS cannot use an ephemeral unnamed NCrypt
        # key for server credentials. Guards: random named
        # persisted import, finalize before use, delete on
        # release, provider info property, and a logged
        # acquire ladder that never drops below TLS 1.2.
        check("tls windows server named key ladder",
              "NCRYPTBUFFER_PKCS_KEY_NAME" in mac_source
              and "machina-tls-" in mac_source
              and "os_random(name_bytes" in mac_source
              and "ncrypt_finalize_key" in mac_source
              and "ncrypt_delete_key" in mac_source
              and "key_persisted" in mac_source
              and "CERT_KEY_PROV_INFO_PROP_ID" in mac_source
              and "credentials acquired" in mac_source
              and "acquire form" in mac_source,
              "windows named key or ladder guard missing")
        # Windows server CI round 2, 2027-01-02: named
        # user store key still fails every acquire form,
        # SEC_E_UNKNOWN_CREDENTIALS 0x8009030d. Schannel
        # in LSASS runs as SYSTEM and cannot read the
        # runner user store. Guards: machine key store
        # import first with logged user store fallback,
        # CRYPT_MACHINE_KEYSET in provider info, and a
        # CryptAcquireCertificatePrivateKey association
        # diagnostic logged before acquire.
        check("tls windows server machine key store",
              "NCRYPT_MACHINE_KEY_FLAG" in mac_source
              and "0x400u | 0x20u" in mac_source
              and "machine key" in mac_source
              and "CRYPT_MACHINE_KEYSET" in mac_source
              and "key_machine_store" in mac_source
              and "CryptAcquireCertificatePrivateKey"
                  in mac_source
              and "CRYPT_ACQUIRE_ONLY_NCRYPT_KEY_FLAG"
                  in mac_source
              and "CRYPT_ACQUIRE_COMPARE_KEY_FLAG"
                  in mac_source
              and "private key association" in mac_source
              and "administrator" in mac_source,
              "windows machine key store guard missing")
        # Windows server CI round 3, 2027-01-02: machine
        # store and association ok, every v4 form still
        # SEC_E_UNKNOWN_CREDENTIALS. Guards: v5 with TLS
        # parameters disabling below TLS 1.2, v5 plain, v4
        # flags 0, PFX re-import no-persist then persisted,
        # winning form cached, blob and password wiped.
        check("tls windows server credential forms",
              "SCH_CREDENTIALS version 5" in mac_source
              and "WinTlsParameters" in mac_source
              and "grbitDisabledProtocols = 0x3ffu"
                  in mac_source
              and "v5 tls-params alpn strong" in mac_source
              and "v5 no-params strong" in mac_source
              and "v4 tls1.2 flags0" in mac_source
              and "PFXExportCertStoreEx" in mac_source
              and "PFXImportCertStore" in mac_source
              and "PKCS12_NO_PERSIST_KEY" in mac_source
              and "PKCS12_ALWAYS_CNG_KSP" in mac_source
              and "pfx no-persist v5" in mac_source
              and "pfx persisted v4" in mac_source
              and "acquire_form" in mac_source
              and "memset(pfx_blob, 0, pfx_len)"
                  in mac_source
              and "memset(pfx_password, 0" in mac_source,
              "windows credential form guard missing")
        # Windows server CI round 4, 2027-01-02: v5 and v4
        # all SEC_E_UNKNOWN_CREDENTIALS, PFX never ran
        # because export policy set after finalize failed
        # NTE_BAD_KEY_STATE. Guards: allow-export before
        # finalize, PFX imported key non-exportable,
        # direct key deleted on PFX or CAPI win, legacy
        # CryptoAPI machine container route, identity
        # diagnostic, test cert keyEncipherment.
        check("tls windows server round 4 routes",
              "CryptAcquireContextA" in mac_source
              and "CryptImportKey" in mac_source
              and "PRIVATEKEYBLOB" in mac_source
              and "CALG_RSA_KEYX" in mac_source
              and "AT_KEYEXCHANGE" in mac_source
              and "CRYPT_DELETEKEYSET" in mac_source
              and "capi v4 tls1.2 flags0" in mac_source
              and "capi v5 tls-params" in mac_source
              and "win_tls_delete_direct_key" in mac_source
              and "diagnostic: keyUsage" in mac_source
              and "NCryptGetProperty" in mac_source
              and "keyEncipherment" in
                  (ROOT / "tests" /
                   "windows-tls-check.py").read_text()
              and "keyEncipherment" in
                  (ROOT / "tests" /
                   "tls-server-test.py").read_text(),
              "windows round 4 guard missing")
        win_check = (ROOT / "tests" /
                     "windows-tls-check.py").read_text()
        check("tls windows check covers server",
              "server-encrypted" in win_check
              and "server-plain" in win_check
              and "server-ungranted" in win_check
              and "pong from Machina" in win_check
              and "No workflow change is needed" in win_check,
              "windows check script misses server cases")

        def tls_server_program(port, host="localhost"):
            body = [
                ps(host), push_int(port), [951],
                [402, 1], [402, 0],
                [401, 0], [964], [402, 1], [402, 2], [402, 0],
                [401, 2], push_int(4096), [953],
                [402, 1], [402, 3], [402, 2],
                [401, 3], [704], [105], [705],
                [401, 2], ps("pong from Machina\n"), [954],
                [402, 1], [105], [402, 2],
                [401, 2], [955], [105],
                [401, 0], [956], [105], [505]]
            return program(body, locals_=4, effects=65)

        def free_port():
            probe = _tls_socket.socket()
            probe.bind(("127.0.0.1", 0))
            port = probe.getsockname()[1]
            probe.close()
            return port

        if sys.platform.startswith("linux"):
            scert, skey, smade = make_cert(
                "tls-server-localhost", "localhost")
            check("tls server certificate made",
                  smade.returncode == 0 and scert.exists(),
                  smade.stderr)
            if smade.returncode == 0:
                import os as _os
                _os.chmod(skey, 0o644)
                sport = free_port()
                sname, sgot = seal_net(
                    "tls-server-tcp-grant",
                    tls_server_program(sport),
                    ["--allow-effects", "65", "--allow-listen",
                     f"tcp:localhost:{sport}",
                     "--tls-cert", str(scert),
                     "--tls-key", str(skey)])
                check("tls accept on tcp listener fails closed",
                      sgot is not None
                      and sgot.stdout == "\n"
                      and "chmod 600" in sgot.stderr,
                      f"{sgot.stdout if sgot else None!r} "
                      f"{sgot.stderr if sgot else ''!r}")
                _os.chmod(skey, 0o600)
                _, sgot = seal_net(
                    "tls-server-both-grants",
                    tls_server_program(sport),
                    ["--allow-effects", "65",
                     "--allow-listen",
                     f"tcp:localhost:{sport}",
                     "--allow-listen",
                     f"tls:localhost:{sport}",
                     "--tls-cert", str(scert),
                     "--tls-key", str(skey)])
                check("tls both listen grants ambiguous refused",
                      sgot is not None
                      and sgot.stdout == "\n"
                      and "ambiguous" in sgot.stderr,
                      f"{sgot.stdout if sgot else None!r} "
                      f"{sgot.stderr if sgot else ''!r}")
                _, sgot = seal_net(
                    "tls-server-no-cert",
                    tls_server_program(sport),
                    ["--allow-effects", "65",
                     "--allow-listen",
                     f"tls:localhost:{sport}"])
                check("tls listen without cert key refused",
                      sgot is not None
                      and sgot.stdout == "\n"
                      and "--tls-cert" in sgot.stderr,
                      f"{sgot.stdout if sgot else None!r} "
                      f"{sgot.stderr if sgot else ''!r}")
                # Mismatched pair exits 2 at startup.
                other_cert, other_key, other_made = make_cert(
                    "tls-server-other", "localhost")
                if other_made.returncode == 0:
                    got = run(
                        ["run", "--allow-effects", "65",
                         "--tls-cert", str(scert),
                         "--tls-key", str(other_key),
                         str(tls_server_path)])
                    check("tls mismatched cert key exits 2",
                          got.returncode == 2
                          and "do not match" in got.stderr,
                          f"rc={got.returncode} {got.stderr!r}")
                # Real encrypted client, ALPN and version.
                sealed_path = tmp / "tls-server-live.machina"
                sealed_path.write_text(
                    tls_server_program(sport))
                run(["seal", str(sealed_path)])
                import time as _time
                server_proc = subprocess.Popen(
                    [str(BIN), "run", "--allow-effects", "65",
                     "--allow-listen",
                     f"tls:localhost:{sport}",
                     "--tls-cert", str(scert),
                     "--tls-key", str(skey),
                     str(sealed_path)],
                    stdout=subprocess.PIPE,
                    stderr=subprocess.PIPE, text=True)
                _time.sleep(0.5)
                client_ctx = _ssl.create_default_context(
                    cafile=str(scert))
                client_ctx.minimum_version = \
                    _ssl.TLSVersion.TLSv1_2
                client_ctx.set_alpn_protocols(["http/1.1"])
                reply = b""
                version = None
                alpn = None
                try:
                    with client_ctx.wrap_socket(
                            _tls_socket.create_connection(
                                ("localhost", sport),
                                timeout=5),
                            server_hostname="localhost") as tls:
                        version = tls.version()
                        alpn = tls.selected_alpn_protocol()
                        tls.sendall(b"ping from client\n")
                        reply = tls.recv(4096)
                except Exception as exc:
                    reply = f"error {exc}".encode()
                sout, serr = server_proc.communicate(
                    timeout=10)
                check("tls server encrypted pong alpn version",
                      reply == b"pong from Machina\n"
                      and version in ("TLSv1.3", "TLSv1.2")
                      and alpn == "http/1.1"
                      and "ping from client" in sout,
                      f"{reply!r} {version} {alpn} "
                      f"{sout!r} {serr!r}")
                # Plain TCP to the TLS port: no plaintext.
                server_proc = subprocess.Popen(
                    [str(BIN), "run", "--allow-effects", "65",
                     "--allow-listen",
                     f"tls:localhost:{sport}",
                     "--tls-cert", str(scert),
                     "--tls-key", str(skey),
                     str(sealed_path)],
                    stdout=subprocess.PIPE,
                    stderr=subprocess.PIPE, text=True)
                _time.sleep(0.5)
                plain_reply = b""
                try:
                    with _tls_socket.create_connection(
                            ("localhost", sport),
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
                sout, serr = server_proc.communicate(
                    timeout=10)
                check("tls server plain tcp refused no leak",
                      b"pong" not in plain_reply
                      and b"HTTP" not in plain_reply
                      and "GET" not in sout
                      and "handshake failed" in serr,
                      f"{plain_reply!r} {sout!r} {serr!r}")


        # Native TLS linux-x64 (iteration 45): a program using
        # TLS_CONNECT or TLS_ACCEPT emits a dynamic ELF that
        # needs libc only, imports dlopen and dlsym only, and
        # resolves OpenSSL at run time. Other targets refuse
        # with E300. Native hosts are IP literals; a hostname
        # is refused honestly, never plain.
        import platform as _platform
        if sys.platform.startswith("linux") and \
                _platform.machine() in ("x86_64", "AMD64"):
            def elf_dynamic(data):
                import struct as _struct
                if len(data) < 64 or data[:4] != b"\x7fELF":
                    return None
                phoff = _struct.unpack_from("<Q", data, 32)[0]
                phentsize = _struct.unpack_from(
                    "<H", data, 54)[0]
                phnum = _struct.unpack_from("<H", data, 56)[0]
                types = []
                interp = None
                dynamic = None
                for i in range(phnum):
                    off = phoff + i * phentsize
                    ptype, _flags = _struct.unpack_from(
                        "<II", data, off)
                    poff, pvaddr = _struct.unpack_from(
                        "<QQ", data, off + 8)
                    pfilesz = _struct.unpack_from(
                        "<Q", data, off + 32)[0]
                    types.append(ptype)
                    if ptype == 3:
                        interp = data[poff:poff + pfilesz]
                    if ptype == 2:
                        dynamic = (poff, pvaddr, pfilesz)
                needed = []
                symbols = []
                if dynamic is not None:
                    doff, dvaddr, dsz = dynamic
                    tags = {}
                    for j in range(dsz // 16):
                        tag, val = _struct.unpack_from(
                            "<qQ", data, doff + j * 16)
                        tags.setdefault(tag, []).append(val)
                    def file_off(vaddr):
                        for i in range(phnum):
                            off = phoff + i * phentsize
                            ptype = _struct.unpack_from(
                                "<I", data, off)[0]
                            if ptype != 1:
                                continue
                            poff, pvaddr = _struct.unpack_from(
                                "<QQ", data, off + 8)
                            pfilesz = _struct.unpack_from(
                                "<Q", data, off + 32)[0]
                            if pvaddr <= vaddr < \
                                    pvaddr + pfilesz:
                                return poff + (vaddr - pvaddr)
                        return None
                    strtab = file_off(tags[5][0])
                    strsz = tags[10][0]
                    strings = data[strtab:strtab + strsz]
                    def dyn_str(index):
                        end = strings.index(b"\0", index)
                        return strings[index:end].decode()
                    needed = [dyn_str(v)
                              for v in tags.get(1, [])]
                    symtab = file_off(tags[6][0])
                    hash_off = file_off(tags[4][0])
                    nchain = _struct.unpack_from(
                        "<I", data, hash_off + 4)[0]
                    for i in range(nchain):
                        name = _struct.unpack_from(
                            "<I", data, symtab + i * 24)[0]
                        if name:
                            symbols.append(dyn_str(name))
                return types, interp, needed, symbols

            def emit_native(name, text):
                path = tmp / f"{name}.machina"
                path.write_text(text)
                sealed = run(["seal", str(path)])
                out = tmp / f"{name}.bin"
                got = run(["emit-bin", "--target", "linux-x64",
                           str(path), str(out)])
                return sealed, got, out

            def run_native(out, args):
                return subprocess.run(
                    [str(out)] + args, capture_output=True,
                    text=True, errors="replace", timeout=20)

            ip_cert, ip_key, ip_made = make_cert(
                "tls-native-ip", "127.0.0.1")
            check("native tls ip certificate made",
                  ip_made.returncode == 0 and ip_cert.exists(),
                  ip_made.stderr)
            if ip_made.returncode == 0:
                import os as _os2
                _os2.chmod(ip_key, 0o600)
                with TlsEchoServer(ip_cert, ip_key) as server:
                    sealed, got, client_bin = emit_native(
                        "tls-native-client",
                        tls_echo_program(server.port,
                                         "127.0.0.1"))
                    check("native tls client emits dynamic elf",
                          sealed.returncode == 0
                          and got.returncode == 0
                          and "dynamic ELF" in got.stdout
                          and "libc" in got.stdout
                          and "dlopen" in got.stdout,
                          f"{got.stdout!r} {got.stderr!r}")
                    parsed = elf_dynamic(
                        client_bin.read_bytes())
                    check("native tls elf needs libc only",
                          parsed is not None
                          and 3 in parsed[0]
                          and 2 in parsed[0]
                          and parsed[1] ==
                              b"/lib64/ld-linux-x86-64.so.2\0"
                          and parsed[2] == ["libc.so.6"]
                          and sorted(parsed[3]) ==
                              ["dlopen", "dlsym"],
                          f"{parsed!r}")
                    got = run_native(
                        client_bin, ["--allow-effects", "65"])
                    check("native tls client ungranted blank",
                          got.returncode == 0
                          and got.stdout == "\n"
                          and server.received == []
                          and server.handshakes == [],
                          f"{got.stdout!r} {got.stderr!r}")
                    got = run_native(
                        client_bin,
                        ["--allow-effects", "65",
                         "--allow-net",
                         f"tcp:127.0.0.1:{server.port}"])
                    check("native tls tcp grant sends no bytes",
                          got.returncode == 0
                          and got.stdout == "\n"
                          and server.received == []
                          and server.handshakes == [],
                          f"{got.stdout!r} {got.stderr!r}")
                    got = run_native(
                        client_bin,
                        ["--allow-effects", "65",
                         "--allow-net",
                         f"tls:127.0.0.1:{server.port}"])
                    check("native tls self-signed rejected",
                          got.returncode == 0
                          and got.stdout == "\n"
                          and "trusted root" in got.stderr
                          and server.received == [],
                          f"{got.stdout!r} {got.stderr!r}")
                    got = run_native(
                        client_bin,
                        ["--allow-effects", "65",
                         "--allow-net",
                         f"tls:127.0.0.1:{server.port}",
                         "--tls-ca", str(ip_cert)])
                    check("native tls ca accept pong alpn",
                          got.returncode == 0
                          and got.stdout ==
                              "ping from Machina\n\n"
                          and server.received ==
                              [b"ping from Machina\n"]
                          and len(server.handshakes) == 1
                          and server.handshakes[0][1] ==
                              "http/1.1"
                          and server.handshakes[0][0] in
                              ("TLSv1.3", "TLSv1.2"),
                          f"{got.stdout!r} {got.stderr!r} "
                          f"{server.handshakes!r}")
                    sealed, got, host_bin = emit_native(
                        "tls-native-hostname",
                        tls_echo_program(server.port))
                    before = list(server.received)
                    got = run_native(
                        host_bin,
                        ["--allow-effects", "65",
                         "--allow-net",
                         f"tls:localhost:{server.port}",
                         "--tls-ca", str(ip_cert)])
                    check("native tls hostname refused honest",
                          got.returncode == 0
                          and got.stdout == "\n"
                          and "IP literal" in got.stderr
                          and server.received == before,
                          f"{got.stdout!r} {got.stderr!r}")
                got = run_native(
                    client_bin,
                    ["--allow-effects", "65", "--tls-ca",
                     str(tmp / "no-such-ca.pem")])
                check("native tls missing ca exits 2",
                      got.returncode == 2
                      and "--tls-ca" in got.stderr,
                      f"rc={got.returncode} {got.stderr!r}")
                got = run_native(
                    client_bin,
                    ["--allow-effects", "65", "--tls-cert",
                     str(ip_cert)])
                check("native tls cert without key exits 2",
                      got.returncode == 2
                      and "--tls-cert" in got.stderr
                      and "--tls-key" in got.stderr,
                      f"rc={got.returncode} {got.stderr!r}")
                got = run_native(
                    client_bin,
                    ["--allow-effects", "65", "--tls-cert",
                     str(bad_cert), "--tls-key",
                     str(bad_key)])
                check("native tls bad cert key exits 2",
                      got.returncode == 2
                      and "bad or they do not match"
                          in got.stderr,
                      f"rc={got.returncode} {got.stderr!r}")

                nport = free_port()
                sealed, got, server_bin = emit_native(
                    "tls-native-server",
                    tls_server_program(nport, "127.0.0.1"))
                check("native tls server emits dynamic elf",
                      sealed.returncode == 0
                      and got.returncode == 0
                      and "dynamic ELF" in got.stdout,
                      f"{got.stdout!r} {got.stderr!r}")
                parsed = elf_dynamic(server_bin.read_bytes())
                check("native tls server elf needs libc only",
                      parsed is not None
                      and parsed[2] == ["libc.so.6"]
                      and sorted(parsed[3]) ==
                          ["dlopen", "dlsym"],
                      f"{parsed!r}")
                got = run_native(
                    server_bin, ["--allow-effects", "65"])
                check("native tls server ungranted blank",
                      got.returncode == 0
                      and got.stdout == "\n"
                      and "no listen grant" in got.stderr,
                      f"{got.stdout!r} {got.stderr!r}")
                got = run_native(
                    server_bin,
                    ["--allow-effects", "65",
                     "--allow-listen",
                     f"tls:127.0.0.1:{nport}"])
                check("native tls server no cert refused",
                      got.returncode == 0
                      and got.stdout == "\n"
                      and "--tls-cert" in got.stderr,
                      f"{got.stdout!r} {got.stderr!r}")
                got = run_native(
                    server_bin,
                    ["--allow-effects", "65",
                     "--allow-listen",
                     f"tcp:127.0.0.1:{nport}",
                     "--allow-listen",
                     f"tls:127.0.0.1:{nport}",
                     "--tls-cert", str(ip_cert),
                     "--tls-key", str(ip_key)])
                check("native tls both grants ambiguous",
                      got.returncode == 0
                      and got.stdout == "\n"
                      and "ambiguous" in got.stderr,
                      f"{got.stdout!r} {got.stderr!r}")
                got = run_native(
                    server_bin,
                    ["--allow-effects", "65",
                     "--allow-listen",
                     f"tcp:127.0.0.1:{nport}",
                     "--tls-cert", str(ip_cert),
                     "--tls-key", str(ip_key)])
                check("native tls accept tcp grant blank",
                      got.returncode == 0
                      and got.stdout == "\n",
                      f"{got.stdout!r} {got.stderr!r}")

                def native_server_once(client):
                    import time as _time2
                    proc = subprocess.Popen(
                        [str(server_bin),
                         "--allow-effects", "65",
                         "--allow-listen",
                         f"tls:127.0.0.1:{nport}",
                         "--tls-cert", str(ip_cert),
                         "--tls-key", str(ip_key)],
                        stdout=subprocess.PIPE,
                        stderr=subprocess.PIPE, text=True)
                    _time2.sleep(0.5)
                    result = client()
                    sout, serr = proc.communicate(timeout=10)
                    return result, sout, serr

                def encrypted_client():
                    ctx = _ssl.create_default_context(
                        cafile=str(ip_cert))
                    ctx.minimum_version = \
                        _ssl.TLSVersion.TLSv1_2
                    ctx.set_alpn_protocols(["http/1.1"])
                    try:
                        with ctx.wrap_socket(
                                _tls_socket.create_connection(
                                    ("127.0.0.1", nport),
                                    timeout=5),
                                server_hostname="127.0.0.1") \
                                as tls:
                            meta = (tls.version(),
                                    tls.selected_alpn_protocol())
                            tls.sendall(b"ping from client\n")
                            return meta, tls.recv(4096)
                    except Exception as exc:
                        return None, f"error {exc}".encode()

                (meta, reply), sout, serr = \
                    native_server_once(encrypted_client)
                check("native tls server encrypted pong",
                      reply == b"pong from Machina\n"
                      and meta is not None
                      and meta[0] in ("TLSv1.3", "TLSv1.2")
                      and meta[1] == "http/1.1"
                      and "ping from client" in sout
                      and "tls: listening on 127.0.0.1"
                          in serr,
                      f"{reply!r} {meta!r} {sout!r} {serr!r}")

                def plain_client():
                    try:
                        with _tls_socket.create_connection(
                                ("127.0.0.1", nport),
                                timeout=5) as plain:
                            plain.sendall(
                                b"GET / HTTP/1.0\r\n\r\n")
                            plain.settimeout(5)
                            try:
                                return plain.recv(4096)
                            except OSError:
                                return b""
                    except OSError:
                        return b""

                plain_reply, sout, serr = \
                    native_server_once(plain_client)
                check("native tls server plain refused",
                      b"pong" not in plain_reply
                      and "GET" not in sout
                      and "handshake failed" in serr,
                      f"{plain_reply!r} {sout!r} {serr!r}")


        # Native Mac TLS (iteration 46): macos-arm64 TLS
        # programs carry the Mach-O dlopen and dlsym binding
        # only and resolve SecureTransport and Security at
        # run time. Built here, MacBook verdict pending: the
        # structure, strings, constant audit, and non-TLS
        # byte identity are proved here, the run is proved
        # by make native-tls-mac-test on the MacBook.
        import hashlib as _hashlib46
        mac_tls_bins = {}
        for name, example in (("client", "tls"),
                              ("server", "tls-server")):
            out = tmp / f"native-tls-mac-{name}"
            got = run(["emit-bin", "--target", "macos-arm64",
                       str(ROOT / "examples" /
                           f"{example}.machina"), str(out)])
            mac_tls_bins[name] = out.read_bytes() \
                if out.exists() else b""
            check(f"native tls mac {name} emits Mach-O",
                  got.returncode == 0
                  and "TLS binding for dlopen and dlsym only"
                      in got.stdout
                  and len(mac_tls_bins[name]) > 32768,
                  got.stdout + got.stderr)
        out2 = tmp / "native-tls-mac-server-2"
        run(["emit-bin", "--target", "macos-arm64",
             str(ROOT / "examples" / "tls-server.machina"),
             str(out2)])
        check("native tls mac emit deterministic",
              out2.exists()
              and out2.read_bytes() == mac_tls_bins["server"])
        img = mac_tls_bins["server"]
        magic, cpu, sub, ftype, ncmds, sizeofcmds, flags, _r = \
            _struct.unpack_from("<8I", img, 0)
        cmds = []
        off = 32
        for _i in range(ncmds):
            cmd, size = _struct.unpack_from("<II", img, off)
            cmds.append((cmd, size, off))
            off += size
        segments = {}
        seg_index = {}
        dyld_info = None
        dylib_path = None
        entryoff = None
        sig_off = sig_size = None
        for cmd, size, coff in cmds:
            if cmd == 0x19:
                name = img[coff + 8:coff + 24].split(b"\0")[0]
                seg_index[name] = len(seg_index)
                vmaddr, vmsize, fileoff, filesize = \
                    _struct.unpack_from("<4Q", img, coff + 24)
                maxp, initp, nsects, sflags = \
                    _struct.unpack_from("<4I", img, coff + 56)
                sects = []
                for si in range(nsects):
                    so = coff + 72 + si * 80
                    sects.append((
                        img[so:so + 16].split(b"\0")[0],
                        _struct.unpack_from("<2Q", img, so + 32),
                        _struct.unpack_from("<5I", img, so + 48)))
                segments[name] = (vmaddr, vmsize, fileoff,
                                  filesize, maxp, initp, sects)
            elif cmd == 0x22:
                dyld_info = _struct.unpack_from("<10I", img,
                                                coff + 8)
            elif cmd == 0xC:
                dylib_path = img[coff + 24:coff + size] \
                    .split(b"\0")[0]
            elif cmd == 0x80000028:
                entryoff = _struct.unpack_from("<Q", img,
                                               coff + 8)[0]
            elif cmd == 0x1D:
                sig_off, sig_size = _struct.unpack_from(
                    "<2I", img, coff + 8)
        text = segments.get(b"__TEXT", (0,) * 7)
        data_seg = segments.get(b"__DATA", (0,) * 7)
        check("native tls mac Mach-O load commands",
              magic == 0xFEEDFACF and cpu == 0x0100000C
              and ncmds == 10 and sizeofcmds == 680
              and off == 712 and entryoff == 712
              and [c for c, _s, _o in cmds] ==
                  [0x19, 0x19, 0x19, 0x22, 0xC, 0xE, 0x1B,
                   0x32, 0x80000028, 0x1D]
              and dylib_path == b"/usr/lib/libSystem.B.dylib"
              and text[4] == 5 and text[5] == 5,
              f"ncmds {ncmds} sizeofcmds {sizeofcmds} "
              f"dylib {dylib_path}")
        got_sect = data_seg[6][0] if data_seg[6] else None
        data_sect = data_seg[6][1] \
            if len(data_seg[6]) > 1 else None
        check("native tls mac DATA segment and GOT",
              data_seg[3] == 16384 and data_seg[4] == 3
              and data_seg[5] == 3
              and got_sect is not None
              and got_sect[0] == b"__got"
              and got_sect[1][1] == 16
              and data_sect is not None
              and data_sect[0] == b"__data"
              and data_sect[1][1] == 1424
              and img[data_seg[2]:data_seg[2] + 16]
                  == b"\0" * 16,
              f"data {data_seg}")
        bind_off, bind_size = dyld_info[2], dyld_info[3]
        stream = img[bind_off:bind_off + bind_size]
        bound = []
        ordinal = seg = offset = typ = None
        pos = 0
        done_seen = False
        symbol = None
        while pos < len(stream):
            byte = stream[pos]
            pos += 1
            opcode, imm = byte & 0xF0, byte & 0x0F
            if opcode == 0x00:
                done_seen = True
                break
            elif opcode == 0x10:
                ordinal = imm
            elif opcode == 0x40:
                end = stream.index(b"\0", pos)
                symbol = stream[pos:end].decode()
                pos = end + 1
            elif opcode == 0x50:
                typ = imm
            elif opcode == 0x70:
                seg = imm
                shift = 0
                offset = 0
                while True:
                    b = stream[pos]
                    pos += 1
                    offset |= (b & 0x7F) << shift
                    shift += 7
                    if not b & 0x80:
                        break
            elif opcode == 0x90:
                bound.append((symbol, ordinal, typ, seg,
                              offset))
                offset += 8
            else:
                bound.append(("bad opcode", opcode))
                break
        check("native tls mac bind stream dlopen dlsym only",
              done_seen and pos == len(stream)
              and bound == [("_dlopen", 1, 1,
                             seg_index[b"__DATA"], 0),
                            ("_dlsym", 1, 1,
                             seg_index[b"__DATA"], 8)]
              and dyld_info[0] == 0 and dyld_info[1] == 0
              and dyld_info[4:] == (0, 0, 0, 0, 0, 0)
              and sig_off + sig_size == len(img),
              f"bound {bound} dyld {dyld_info}")
        cd = sig_off + 20
        hash_off = _struct.unpack_from(">I", img, cd + 16)[0]
        slots = _struct.unpack_from(">I", img, cd + 28)[0]
        code_limit = _struct.unpack_from(">I", img, cd + 32)[0]
        exec_limit = _struct.unpack_from(">Q", img, cd + 72)[0]
        hashes_ok = all(
            _hashlib46.sha256(
                img[pg * 16384:min((pg + 1) * 16384,
                                   code_limit)]).digest()
            == img[cd + hash_off + pg * 32:
                   cd + hash_off + (pg + 1) * 32]
            for pg in range(slots))
        check("native tls mac signature covers bind data",
              code_limit == sig_off and exec_limit == text[3]
              and slots == (code_limit + 16383) // 16384
              and hashes_ok,
              f"codeLimit {code_limit} sig {sig_off}")
        tls_strings = [
            b"/System/Library/Frameworks/Security.framework/"
            b"Security",
            b"/System/Library/Frameworks/CoreFoundation."
            b"framework/CoreFoundation",
            b"SSLCreateContext", b"SSLSetIOFuncs",
            b"SSLSetConnection", b"SSLSetPeerDomainName",
            b"SSLSetSessionOption",
            b"SSLSetProtocolVersionMin",
            b"SSLSetProtocolVersionMax", b"SSLSetALPNProtocols",
            b"SSLHandshake", b"SSLRead", b"SSLWrite",
            b"SSLClose", b"SSLCopyPeerCertificates",
            b"SSLGetNegotiatedProtocolVersion",
            b"SSLGetSupportedCiphers", b"SSLSetEnabledCiphers",
            b"SecPolicyCreateSSL",
            b"SecTrustSetAnchorCertificates",
            b"SecTrustSetAnchorCertificatesOnly",
            b"SecTrustEvaluateWithError",
            b"SecCertificateCreateWithData",
            b"SecTrustCreateWithCertificates",
            b"SSLSetCertificate",
            b"SSLSetClientSideAuthenticate",
            b"SecKeyCreateWithData", b"SecIdentityCreate",
            b"SSLGetNegotiatedCipher", b"CFRelease",
            b"CFStringCreateWithCString", b"CFDataCreate",
            b"CFArrayCreate", b"CFDictionaryCreate",
            b"CFNumberCreate", b"CFErrorCopyDescription",
            b"CFErrorGetCode", b"CFStringGetCString",
            b"kSecAttrKeyType", b"kSecAttrKeyClass",
            b"kSecAttrKeyTypeRSA",
            b"kSecAttrKeyTypeECSECPrimeRandom",
            b"kSecAttrKeyClassPrivate", b"kSecAttrKeySizeInBits",
            b"kSecAttrCanSign", b"kCFBooleanTrue",
            b"kCFTypeArrayCallBacks",
            b"kCFTypeDictionaryKeyCallBacks",
            b"kCFTypeDictionaryValueCallBacks",
            b"http/1.1", b"-----BEGIN CERTIFICATE-----",
            b"tls: operating system TLS library unavailable",
            b"tls: mac server handshake ok",
            b"tls: native TLS needs an IP literal host",
            b"machina: --tls-cert or --tls-key is bad"]
        check("native tls mac strings in TLS binaries only",
              all(t in mac_tls_bins["client"]
                  and t in mac_tls_bins["server"]
                  for t in tls_strings),
              "tls string missing from a TLS binary")
        baseline = {
            "hello":
                "e522bdc9697fb71e6bae7f54fb0f0539ea038ff8a4c0336a8581eb3cdbaeeec4",
            "fib":
                "6b03d3a652206bfc09fe42b1ee638d2d626484205d37458453d079ea779c1aa7",
            "window":
                "eefdbff1d61503c8b6366fa7f12914c6ee90fb9c267dfcced2d366b05187b6e5",
            "server":
                "e84ec908c5ef43c1eabb6753aacead9311959d8d81e35807a3da6065509e6f41",
            "audio":
                "274560e8e9903ef6ea854a70b8bdf9539b8bacccb0fe62dc17d53d5572151d11"}
        for name, want in baseline.items():
            out = tmp / f"baseline-{name}.mac"
            got = run(["emit-bin", "--target", "macos-arm64",
                       str(ROOT / "examples" / f"{name}.machina"),
                       str(out)])
            data = out.read_bytes() if out.exists() else b""
            check(f"non-tls mac {name} byte identical",
                  got.returncode == 0
                  and _hashlib46.sha256(data).hexdigest() == want
                  and b"SecureTransport" not in data
                  and b"SSLCreateContext" not in data
                  and b"kSecAttrKeyType" not in data,
                  f"{name} hash "
                  f"{_hashlib46.sha256(data).hexdigest()}")
        check("native tls mac constant dereference audit",
              "bt_sym_kind" in mac_source
              and mac_source.count("'D'") >= 8
              and mac_source.count("'T'") >= 3
              and "Variable holding a CF pointer" in mac_source
              and "callback struct table" in mac_source
              and "bin_emit_mac_tls" in mac_source,
              "constant dereference audit missing")
        got = run(["verify",
                   str(ROOT / "examples" / "tls-server.machina")])
        check("native tls mac verify verdict pending",
              "macos-arm64 Mach-O SecureTransport" in got.stdout
              and "MacBook verdict pending" in got.stdout
              and "emit-bin linux-x64, macos-arm64, and "
                  "windows-x64 only for:" in got.stdout
              and "verify: PASS" in got.stdout, got.stdout)
        mac_script = (ROOT / "tests" /
                      "native-tls-mac-test.py").read_text()
        check("native tls mac test script and target",
              "native-tls-mac-test:" in makefile
              and "tests/native-tls-mac-test.py" in makefile
              and "PASS {name}" in mac_script
              and "native tls mac client ungranted blank"
                  in mac_script
              and "native tls mac client self-signed rejected"
                  in mac_script
              and "native tls mac client with CA pong"
                  in mac_script
              and "native tls mac server encrypted pong"
                  in mac_script
              and "native tls mac server plain refused"
                  in mac_script
              and "shutil.rmtree" in mac_script
              and "0o600" in mac_script
              and "Darwin" in mac_script,
              "native tls mac test script incomplete")

        # Native Windows TLS (iteration 47): windows-x64 TLS
        # programs are PE binaries that import kernel32,
        # ws2_32, and bcrypt, and load secur32, crypt32,
        # ncrypt, and advapi32 at run time through
        # LoadLibraryA and GetProcAddress. Built here,
        # GitHub Actions verdict pending: structure, strings,
        # and non-TLS byte identity are proved here, the run
        # is proved by tests/windows-tls-check.py on Windows.
        win_tls_bins = {}
        for name, example in (("client", "tls"),
                              ("server", "tls-server")):
            out = tmp / f"native-tls-win-{name}.exe"
            got = run(["emit-bin", "--target", "windows-x64",
                       str(ROOT / "examples" /
                           f"{example}.machina"), str(out)])
            win_tls_bins[name] = out.read_bytes() \
                if out.exists() else b""
            check(f"native tls windows {name} emits PE",
                  got.returncode == 0
                  and "TLS runtime loads secur32, crypt32, "
                      "ncrypt, and advapi32 at run time"
                      in got.stdout
                  and len(win_tls_bins[name]) > 32768,
                  got.stdout + got.stderr)
        out2 = tmp / "native-tls-win-server-2.exe"
        run(["emit-bin", "--target", "windows-x64",
             str(ROOT / "examples" / "tls-server.machina"),
             str(out2)])
        check("native tls windows emit deterministic",
              out2.exists()
              and out2.read_bytes() == win_tls_bins["server"])

        def pe_imports(img):
            pe = _struct.unpack_from("<I", img, 0x3C)[0]
            nsec = _struct.unpack_from("<H", img, pe + 6)[0]
            optsz = _struct.unpack_from("<H", img, pe + 20)[0]
            opt = pe + 24
            imp_rva = _struct.unpack_from(
                "<I", img, opt + 112 + 8)[0]
            secs = []
            names = []
            for i in range(nsec):
                off = opt + optsz + i * 40
                names.append(
                    img[off:off + 8].split(b"\0")[0])
                vs, va, rs, rp = _struct.unpack_from(
                    "<IIII", img, off + 8)
                secs.append((va, vs, rp, rs))

            def to_off(rva):
                for va, vs, rp, rs in secs:
                    if va <= rva < va + max(vs, rs):
                        return rp + rva - va
                raise ValueError(hex(rva))

            def cstr(rva):
                start = to_off(rva)
                return img[start:img.index(b"\0", start)] \
                    .decode()

            imports = []
            off = to_off(imp_rva)
            while True:
                ilt, _ts, _fwd, name_rva, _iat = \
                    _struct.unpack_from("<IIIII", img, off)
                if ilt == 0 and name_rva == 0:
                    break
                funcs = []
                thunk = to_off(ilt)
                while True:
                    value = _struct.unpack_from(
                        "<Q", img, thunk)[0]
                    if value == 0:
                        break
                    funcs.append(cstr(value + 2))
                    thunk += 8
                imports.append((cstr(name_rva), funcs))
                off += 20
            machine = _struct.unpack_from(
                "<H", img, pe + 4)[0]
            magic = _struct.unpack_from("<H", img, opt)[0]
            return machine, magic, names, imports

        machine, magic, sec_names, imports = \
            pe_imports(win_tls_bins["server"])
        check("native tls windows PE structure",
              win_tls_bins["server"][:2] == b"MZ"
              and machine == 0x8664 and magic == 0x20B
              and sec_names == [b".text", b".rdata",
                                b".reloc"],
              f"machine {machine:#x} magic {magic:#x} "
              f"sections {sec_names}")
        dlls = [dll for dll, _f in imports]
        funcs = [f for _d, fs in imports for f in fs]
        check("native tls windows PE imports runtime loaded",
              set(dlls) == {"kernel32.dll", "ws2_32.dll",
                            "bcrypt.dll"}
              and "secur32.dll" not in dlls
              and "crypt32.dll" not in dlls
              and "ncrypt.dll" not in dlls
              and "advapi32.dll" not in dlls
              and "LoadLibraryA" in funcs
              and "GetProcAddress" in funcs
              and "CreateFileA" in funcs
              and "BCryptGenRandom" in funcs
              and "WSAStartup" in funcs
              and "socket" in funcs
              and "accept" in funcs,
              f"dlls {dlls} funcs {funcs}")
        win_tls_strings = [
            b"secur32.dll", b"crypt32.dll", b"ncrypt.dll",
            b"advapi32.dll",
            b"AcquireCredentialsHandleA",
            b"InitializeSecurityContextA",
            b"AcceptSecurityContext",
            b"CertGetCertificateChain",
            b"CertVerifyCertificateChainPolicy",
            b"NCryptImportKey", b"NCryptDeleteKey",
            b"CryptAcquireContextA",
            b"Microsoft Unified Security Protocol Provider",
            b"Microsoft Software Key Storage Provider",
            b"http/1.1", b"-----BEGIN CERTIFICATE-----",
            b"-----BEGIN RSA PRIVATE KEY-----",
            b"v5 tls-params alpn strong",
            b"v5 no-params strong",
            b"v4 tls1.2 flags0",
            b"pfx no-persist v5 tls-params",
            b"pfx persisted v5 tls-params",
            b"capi v4 tls1.2 flags0",
            b"capi v5 tls-params",
            b"tls: native TLS needs an IP literal host",
            b"tls: operating system TLS library unavailable",
            b"machina: --tls-cert or --tls-key is bad"]
        check("native tls windows strings in TLS binaries",
              all(t in win_tls_bins["client"]
                  and t in win_tls_bins["server"]
                  for t in win_tls_strings),
              "tls string missing from a TLS PE binary")
        win_baseline = {
            "hello":
                "c44dab133937eb0a1c4a09cf606ef0b0181f6be2eb48f017208acb7ad90b5101",
            "fib":
                "a2fcbbca34f67650b29f2f0137881fb3181b816dcb2ca79747aebf64a0ae5ced",
            "window":
                "d826d990eb994db6df6cea2f2c4e385cd0dcf3078ce858d175f73ee30b4dabb4",
            "server":
                "6d81b2bf9f8fa3f353a1960ff7488133bc4dd67a33cbbece271bedfdb5a184f6",
            "audio":
                "e866972a9ffeb38c2e53193a1c20b3fc586018797ea418503b6094acbf73b65c"}
        for name, want in win_baseline.items():
            out = tmp / f"baseline-{name}.exe"
            got = run(["emit-bin", "--target", "windows-x64",
                       str(ROOT / "examples" / f"{name}.machina"),
                       str(out)])
            data = out.read_bytes() if out.exists() else b""
            check(f"non-tls windows {name} byte identical",
                  got.returncode == 0
                  and _hashlib46.sha256(data).hexdigest() == want
                  and b"secur32.dll" not in data
                  and b"AcquireCredentialsHandleA" not in data
                  and b"LoadLibraryA" not in data,
                  f"{name} hash "
                  f"{_hashlib46.sha256(data).hexdigest()}")
        got = run(["verify",
                   str(ROOT / "examples" / "tls-server.machina")])
        check("native tls windows verify verdict pending",
              "windows-x64 PE Schannel" in got.stdout
              and "GitHub" in got.stdout
              and "Actions verdict pending" in got.stdout
              and "MacBook verdict pending" in got.stdout
              and "linux-arm64" in got.stdout
              and "refuses TLS_ACCEPT (964) with E300"
                  in got.stdout
              and "verify: PASS" in got.stdout, got.stdout)
        got = run(["emit-bin", "--target", "linux-arm64",
                   str(ROOT / "examples" / "tls.machina"),
                   str(tmp / "tls-arm64.bin")])
        check("native tls linux-arm64 still E300",
              got.returncode != 0
              and "E300" in got.stderr
              and "TLS_CONNECT (963)" in got.stderr,
              got.stdout + got.stderr)
        win_script = (ROOT / "tests" /
                      "windows-tls-check.py").read_text()
        check("native tls windows check script cases",
              "native_cases" in win_script
              and '"emit-bin", "--target",' in win_script
              and '"windows-x64"' in win_script
              and "native-ungranted" in win_script
              and "native-no-ca" in win_script
              and "native-with-ca" in win_script
              and "native-server-encrypted" in win_script
              and "native-server-plain" in win_script
              and "native-server-ungranted" in win_script
              and "keyEncipherment" in win_script
              and "shutil.rmtree" in win_script
              and "os.remove" in win_script,
              "native tls windows check script incomplete")

        # Feature-split native runtime (iteration 31): programs
        # carry only the helpers they use. Scalar fib has no heap
        # trap messages, string hello has no map or channel trap
        # messages, a sin-only program is far smaller than the
        # full power demo, and a date-only CLI program is far
        # smaller than the full CLI demo.
        def emit_size(name, source, target="linux-x64"):
            out = tmp / f"split-{name}-{target}.bin"
            got = run(["emit-bin", "--target", target,
                       str(source), str(out)])
            data = out.read_bytes() if out.exists() else b""
            return got, data
        got, hello_bin = emit_size(
            "hello", ROOT / "examples" / "hello.machina")
        check("split hello exact 1616 static, no traps",
              got.returncode == 0 and len(hello_bin) == 1616
              and b"ld-linux" not in hello_bin
              and b"R011: allocation budget" in hello_bin
              and b"R015: map capacity" not in hello_bin
              and b"R030: channel capacity" not in hello_bin,
              f"len {len(hello_bin)} {got.stderr}")
        got, fib_bin = emit_size(
            "fib", ROOT / "examples" / "fib.machina")
        check("split fib exact 1152 static, no heap traps",
              got.returncode == 0 and len(fib_bin) == 1152
              and b"ld-linux" not in fib_bin
              and b"R004: call depth" in fib_bin
              and b"R011: allocation budget" not in fib_bin,
              f"len {len(fib_bin)} {got.stderr}")
        sin_path = tmp / "split-sin.machina"
        sin_path.write_text(program(
            [[102, 0, 1, 0], [831], [702], [705], [505]]))
        run(["seal", str(sin_path)])
        got, sin_bin = emit_size("sin", sin_path)
        _, power_bin = emit_size(
            "power", ROOT / "examples" / "power.machina")
        check("split sin-only smaller than power demo",
              got.returncode == 0
              and len(sin_bin) < len(power_bin) // 2,
              f"sin {len(sin_bin)} power {len(power_bin)}")
        date_path = tmp / "split-date.machina"
        date_path.write_text(program(
            [push_int(0), [736], [703], [705], [704], [705],
             [105], [505]]))
        run(["seal", str(date_path)])
        got, date_bin = emit_size("date", date_path)
        _, cli_bin = emit_size(
            "cli", ROOT / "examples" / "cli.machina")
        check("split date-only smaller than cli demo",
              got.returncode == 0
              and len(date_bin) < len(cli_bin) // 2,
              f"date {len(date_bin)} cli {len(cli_bin)}")
        got, maps_bin = emit_size(
            "maps", ROOT / "examples" / "maps.machina")
        check("split hello smaller than maps",
              len(hello_bin) < len(maps_bin),
              f"hello {len(hello_bin)} maps {len(maps_bin)}")


        # Incremental checking (iteration 32): body edits reuse
        # callers, signature and shape edits recheck dependents,
        # and a poisoned cache can never pass a bad program.
        import hashlib as _hashlib

        def seal_tokens(tokens):
            body = [v for i, v in enumerate(tokens)
                    if not 5 <= i < 9]
            h = _hashlib.sha256()
            h.update(b"machina-v3-seal\0")
            h.update((len(tokens) - 4).to_bytes(8, "little"))
            for v in body:
                h.update(v.to_bytes(8, "little"))
            digest = h.digest()
            for i in range(4):
                tokens[5 + i] = int.from_bytes(
                    digest[i * 8:(i + 1) * 8], "big")
            return " ".join(map(str, tokens)) + "\n"

        def multi_program(funcs, shapes=()):
            tokens = [1001, 3, 1, len(funcs), len(shapes), 0, 0, 0, 0]
            for shape_id, fields in shapes:
                tokens += [3001, shape_id, len(fields)] + list(fields)
            for fid, params, locals_, ret, effects, body in funcs:
                tokens += [2001, fid, len(params)] + list(params) + \
                    [locals_, ret, effects, len(body)]
                for ins in body:
                    tokens += list(ins)
                tokens += [2999]
            return seal_tokens(tokens)

        cache_dir = tmp / "check-cache"
        helper = (2, (1,), 0, 1, 0,
                  [[401, 0], push_int(1), [201], [504]])
        entry = (1, (), 0, 0, 1,
                 [push_int(41), [503, 2, 1], [701], [705], [505]])
        cache_prog = tmp / "cache-prog.machina"
        cache_prog.write_text(multi_program([entry, helper]))
        first = run(["check", "--cache-dir", str(cache_dir),
                     "--check-stats", str(cache_prog)])
        check("cache first check rechecks all",
              first.returncode == 0
              and "2 rechecked, 0 reused" in first.stderr,
              first.stderr)
        second = run(["check", "--cache-dir", str(cache_dir),
                      "--check-stats", str(cache_prog)])
        check("cache second check reuses all",
              second.returncode == 0
              and "0 rechecked, 2 reused" in second.stderr
              and second.stdout == first.stdout,
              second.stderr)
        helper2 = (2, (1,), 0, 1, 0,
                   [[401, 0], push_int(2), [201], [504]])
        cache_prog.write_text(multi_program([entry, helper2]))
        edited = run(["check", "--cache-dir", str(cache_dir),
                      "--check-stats", str(cache_prog)])
        check("cache body edit reuses caller",
              edited.returncode == 0
              and "1 rechecked, 1 reused" in edited.stderr,
              edited.stderr)
        got = run(["run", "--cache-dir", str(cache_dir),
                   str(cache_prog)])
        check("cache reused program runs same",
              got.stdout == "43\n", repr(got.stdout))
        helper3 = (2, (1, 1), 0, 1, 0,
                   [[401, 0], [401, 1], [201], [504]])
        cache_prog.write_text(multi_program([entry, helper3]))
        sig = run(["check", "--cache-dir", str(cache_dir),
                   "--check-stats", str(cache_prog)])
        check("cache signature edit rechecks caller and fails",
              sig.returncode != 0
              and "0 reused" in sig.stderr,
              f"rc={sig.returncode} {sig.stderr!r}")
        no_cache = run(["check", "--no-cache", "--check-stats",
                        str(cache_prog)])
        check("cache opt out rechecks all",
              no_cache.returncode != 0
              and "reused" in no_cache.stderr
              and "0 reused" in no_cache.stderr,
              no_cache.stderr)

        # Shape change invalidates users, not unrelated functions.
        shape_cache = tmp / "shape-cache"
        unrelated = (3, (), 0, 1, 0, [push_int(9), [504]])
        reader = (2, (101,), 0, 1, 0,
                  [[401, 0], [621, 0], [504]])
        shape_entry = (1, (), 0, 0, 1,
                       [push_int(7), [620, 1], [503, 2, 1],
                        [701], [705], [505]])
        shape_prog = tmp / "shape-prog.machina"
        shape_prog.write_text(multi_program(
            [unrelated, reader, shape_entry], shapes=[(1, (1,))]))
        run(["check", "--cache-dir", str(shape_cache),
             str(shape_prog)])
        shape_prog.write_text(multi_program(
            [unrelated, reader, shape_entry], shapes=[(1, (2,))]))
        shaped = run(["check", "--cache-dir", str(shape_cache),
                      "--check-stats", str(shape_prog)])
        check("cache shape edit invalidates users only",
              shaped.returncode != 0
              and "1 reused" in shaped.stderr,
              f"rc={shaped.returncode} {shaped.stderr!r}")

        # Poisoned cache: garbage, forged lines, and a transplant
        # from a good program all fail to pass a bad program.
        bad_entry = (1, (), 0, 0, 1,
                     [push_int(1), [104, 1, 65], [201], [105],
                      [505]])
        bad_prog = tmp / "bad-prog.machina"
        bad_prog.write_text(multi_program([bad_entry]))
        poison_dir = tmp / "poison-cache"
        poison_dir.mkdir()
        for shard in range(256):
            (poison_dir / f"check-cache-{shard:02x}.txt").write_text(
                "garbage line here\n" + "0" * 64 + " 1 0 - - "
                + "0" * 64 + "\n")
        poisoned = run(["check", "--cache-dir", str(poison_dir),
                        str(bad_prog)])
        check("cache garbage cannot pass bad program",
              poisoned.returncode != 0, poisoned.stderr)
        transplant = run(["check", "--cache-dir", str(cache_dir),
                          str(bad_prog)])
        check("cache transplant cannot pass bad program",
              transplant.returncode != 0, transplant.stderr)
        good_again = run(["check", "--cache-dir", str(poison_dir),
                          "--check-stats",
                          str(ROOT / "examples" / "fib.machina")])
        check("cache recovers after poison",
              good_again.returncode == 0, good_again.stderr)

        # Cached verdict equals full verdict on shipped examples,
        # and the manifest path reuses too.
        equiv_ok = True
        for name in ("hello", "fib", "records", "maps", "power",
                     "threads", "server"):
            path = ROOT / "examples" / f"{name}.machina"
            full = run(["check", "--no-cache", str(path)])
            run(["check", "--cache-dir", str(cache_dir), str(path)])
            cached = run(["check", "--cache-dir", str(cache_dir),
                          str(path)])
            if (full.returncode, full.stdout, full.stderr) != \
                    (cached.returncode, cached.stdout,
                     cached.stderr):
                equiv_ok = False
        check("cache verdict equals full check on examples",
              equiv_ok)
        manifest = ROOT / "examples" / "modules" / "demo.manifest"
        run(["check", "--cache-dir", str(cache_dir), str(manifest)])
        linked = run(["check", "--cache-dir", str(cache_dir),
                      "--check-stats", str(manifest)])
        check("cache manifest check reuses functions",
              linked.returncode == 0
              and "0 reused" not in linked.stderr,
              linked.stderr)

        # Property tests and shrinking (iteration 33). Properties
        # are bool functions with ids 8000 to 8999; inputs are
        # seeded and deterministic; failures shrink to the
        # smallest case with the same failure class.
        prop_entry = (1, (), 0, 0, 1, [[505]])
        demo = run(["prop", "--seed", "42", "--count", "50",
                    str(ROOT / "examples" / "property.machina")])
        check("prop example passes",
              demo.returncode == 0
              and "prop: PASS 5 properties, 50 cases each, "
                  "seed 42" in demo.stdout,
              demo.stdout + demo.stderr)

        def prop_program(name, prop):
            path = tmp / f"{name}.machina"
            path.write_text(multi_program([prop_entry, prop]))
            return path

        false_int = prop_program(
            "prop-false-int",
            (8001, (1,), 0, 3, 0,
             [[401, 0], push_int(10), [303], [504]]))
        got = run(["prop", "--seed", "7", str(false_int)])
        check("prop false int shrinks to 10",
              got.returncode == 1
              and "FAIL seed 7" in got.stdout
              and "smallest: 8001(10)" in got.stdout,
              got.stdout + got.stderr)
        again = run(["prop", "--seed", "7", str(false_int)])
        check("prop seed reproducible",
              again.stdout == got.stdout
              and again.returncode == got.returncode,
              again.stdout)
        false_str = prop_program(
            "prop-false-str",
            (8001, (4,), 0, 3, 0,
             [[401, 0], [605], [107], [105], push_int(3),
              [303], [504]]))
        got = run(["prop", "--seed", "7", str(false_str)])
        check("prop false string shrinks to aaa",
              got.returncode == 1
              and 'smallest: 8001("aaa")' in got.stdout,
              got.stdout + got.stderr)
        false_arr = prop_program(
            "prop-false-arr",
            (8001, (5,), 0, 3, 0,
             [[401, 0], [604], [107], [105], push_int(2),
              [303], [504]]))
        got = run(["prop", "--seed", "7", str(false_arr)])
        check("prop false array shrinks to two zeros",
              got.returncode == 1
              and "smallest: 8001([0, 0])" in got.stdout,
              got.stdout + got.stderr)
        trap_arr = prop_program(
            "prop-trap-arr",
            (8001, (5,), 0, 3, 0,
             [[401, 0], push_int(100), [602], [107], [105],
              push_int(0), [306], [504]]))
        got = run(["prop", "--seed", "7", str(trap_arr)])
        check("prop trap shrinks to empty array same class",
              got.returncode == 1 and "R006" in got.stdout
              and "smallest: 8001([])" in got.stdout,
              got.stdout + got.stderr)
        no_prop = tmp / "prop-none.machina"
        no_prop.write_text(multi_program([prop_entry]))
        got = run(["prop", str(no_prop)])
        check("prop none found explains convention",
              got.returncode == 1 and "8000 to 8999" in got.stderr,
              got.stderr)
        got = run(["prop", "--function", "1", str(false_int)])
        check("prop non-bool refused",
              got.returncode == 1 and "must return bool" in got.stderr,
              got.stderr)
        bad_param = prop_program(
            "prop-bad-param",
            (8001, (7,), 0, 3, 0, [[404, 0], [103, 1], [504]]))
        got = run(["prop", str(bad_param)])
        check("prop ungeneratable param refused",
              got.returncode == 1
              and "property inputs can be" in got.stderr,
              got.stderr)
        file_prop = prop_program(
            "prop-file-effect",
            (8001, (1,), 0, 3, 16,
             [[401, 0], [401, 0], [301], [504]]))
        got = run(["prop", str(file_prop)])
        check("prop effects gated like run",
              got.returncode == 1 and "E200" in got.stderr,
              got.stderr)
        got = run(["prop", "--allow-effects", "17",
                   str(file_prop)])
        check("prop granted effect passes",
              got.returncode == 0 and "PASS" in got.stdout,
              got.stdout + got.stderr)
        got = run(["prop", "--count", "0", str(false_int)])
        check("prop count validated",
              got.returncode == 2 and "--count" in got.stderr,
              got.stderr)

        # Fuzz shrink mode: a checker-rejected program shrinks
        # to fewer tokens rejected with the same error code.
        junk = (2, (), 0, 1, 0,
                [push_int(111), push_int(222), [201], [105],
                 push_int(333), [105], [504]])
        bad_entry2 = (1, (), 0, 0, 1,
                      [push_int(1), [104, 1, 65], [201], [105],
                       [505]])
        failing = tmp / "fuzz-failing.machina"
        failing.write_text(multi_program([bad_entry2, junk]))
        before = len(failing.read_text().split())
        got = subprocess.run(
            [sys.executable, str(ROOT / "tests" / "fuzz.py"),
             "--shrink", str(failing), "--bin", str(BIN)],
            capture_output=True, text=True, timeout=120)
        shrunk = pathlib.Path(str(failing) + ".shrunk.machina")
        after = len(shrunk.read_text().split()) \
            if shrunk.exists() else before
        verdict = run(["check", str(shrunk)]) \
            if shrunk.exists() else None
        check("fuzz shrink keeps class, fewer tokens",
              got.returncode == 0 and "class E140" in got.stdout
              and after < before and verdict is not None
              and "E140" in verdict.stderr,
              got.stdout + got.stderr)

        # Iteration 34: data power. String map, string array,
        # split and join, and a proper result type.
        def ps(text):
            return [104, len(text)] + [ord(ch) for ch in text]

        got = run(["verify", str(ROOT / "examples" / "data.machina")])
        check("verify data native parity PASS",
              got.returncode == 0
              and "native parity    PASS" in got.stdout,
              got.stdout + got.stderr)
        got = run(["explain", str(ROOT / "examples" / "data.machina")])
        check("explain data in words",
              got.returncode == 0
              and "split at every" in got.stdout
              and "ok result holding" in got.stdout
              and "error result" in got.stdout,
              got.stdout + got.stderr)

        # Split edges: empty string, trailing delimiter, empty
        # delimiter. Each prints the piece count.
        body = []
        for text, delim in (("", ","), ("a,", ","), ("abc", ""),
                            ("a,,b", ",")):
            body += [ps(text), ps(delim), [696], [695], [701],
                     [705], [105], [105], [105]]
        body += [[505]]
        _, got = seal_and_run(tmp, "split-edges", program(body))
        check("split edge cases",
              got is not None and got.stdout == "1\n2\n1\n3\n",
              got.stdout if got else "no run")

        # Join of an empty array is the empty string.
        body = [push_int(0), [690], ps("-"), [697], [605], [701],
                [705], [105], [105], [105], [505]]
        _, got = seal_and_run(tmp, "join-empty", program(body))
        check("join empty array",
              got is not None and got.stdout == "0\n",
              got.stdout if got else "no run")

        # String map replace, remove, tombstone reuse.
        body = [push_int(16), [680], [402, 0]]
        for key, value in (("a", "1"), ("b", "2"), ("a", "3")):
            body += [[401, 0], ps(key), ps(value), [681], [703],
                     [105], [402, 0], [705]]
        body += [[401, 0], ps("a"), [682], [703], [704], [105],
                 [105], [402, 0], [705]]
        body += [[401, 0], ps("a"), [683], [703], [105], [402, 0],
                 [705]]
        body += [[401, 0], ps("a"), [682], [703], [704], [105],
                 [105], [402, 0], [705]]
        body += [[401, 0], ps("a"), ps("4"), [681], [703], [105],
                 [402, 0], [705]]
        body += [[401, 0], ps("a"), [682], [703], [704], [105],
                 [105], [402, 0], [705], [404, 0], [505]]
        _, got = seal_and_run(tmp, "smap-ops",
                              program(body, locals_=1))
        check("string map replace remove tombstone",
              got is not None and got.stdout ==
              "false\nfalse\ntrue\ntrue3\ntrue\nfalse\nfalse\n"
              "true4\n",
              got.stdout if got else "no run")

        # Result wrong-side unwrap traps R031 both ways.
        for label, body in (
                ("result value on error",
                 [ps("bad"), [663, 1], [665], [701], [505]]),
                ("result error on ok",
                 [push_int(1), [662], [666], [704], [105], [505]])):
            path = tmp / (label.replace(" ", "-") + ".machina")
            path.write_text(program(body))
            run(["seal", str(path)])
            got = run(["run", str(path)])
            check(label + " traps R031",
                  got.returncode != 0 and "R031" in got.stderr,
                  got.stderr)

        # Checker refusals for the new operations.
        expect_seal_reject(
            tmp, "result value on int refused",
            program([push_int(1), [665], [701], [505]]), "E349")
        expect_seal_reject(
            tmp, "result err file type refused",
            program([ps("bad"), [663, 7], [105], [505]]), "E347")
        expect_seal_reject(
            tmp, "result of result refused",
            program([push_int(1), [662], [662], [105], [505]]),
            "E346")
        expect_seal_reject(
            tmp, "smap put int value refused",
            program([push_int(16), [680], ps("k"), push_int(1),
                     [681], [105], [105], [105], [505]]), "E353")
        expect_seal_reject(
            tmp, "split int refused",
            program([push_int(1), ps(","), [696], [105], [105],
                     [105], [505]]), "E362")
        expect_seal_reject(
            tmp, "result value or wrong default refused",
            program([push_int(1), [662], ps("x"), [667], [701],
                     [505]]), "E351")

        # Ownership nesting: a record holding a string array, a
        # string map, and a result clones deep, the original
        # drops, and the clone splits and drops clean.
        body = [push_int(4), [690], ps("x"), [691], [402, 2],
                push_int(16), [680], ps("k"), ps("v"), [681],
                [105], [105], [402, 3],
                ps("r"), [662], [402, 4],
                [401, 2], [401, 3], [401, 4], [620, 1], [402, 0],
                [401, 0], [108], [402, 1], [402, 0], [404, 0],
                [401, 1], [623], [105], [105], [105],
                [103, 1], [703], [705], [505]]
        _, got = seal_and_run(
            tmp, "data-nesting",
            program(body, locals_=5,
                    shapes=[(1, [5000004, 4000004, 6000004])]))
        check("record of data types clone drop nesting",
              got is not None and got.stdout == "true\n",
              (got.stdout + got.stderr) if got else "no run")

        # Property inputs refuse the new types by name.
        path = tmp / "prop-data.machina"
        path.write_text(
            "1001 3 1 2 0 0 0 0 0\n"
            "2001 1 0 0 0 1 1\n505\n2999\n"
            "2001 8001 1 5000004 0 3 0 3\n404 0\n103 1\n504\n2999\n")
        run(["seal", str(path)])
        got = run(["prop", str(path)])
        check("property refuses string array by name",
              got.returncode != 0
              and "string array" in got.stderr, got.stderr)

        # Effect swapping for tests (iteration 36): fake services
        # are deterministic, reset per run and per property case,
        # and never grant an effect by themselves.
        fake_args = ["run", "--allow-effects", "31",
                     "--fake-file", "seed.txt=hello seed\\nsecond\\n",
                     "--fake-clock", "1000",
                     "--fake-random", "42",
                     "--fake-stdin", "typed line\\n",
                     "--fake-env", "MACHINA_FAKE=fake-env-value",
                     str(ROOT / "examples" / "fake-services.machina")]
        fake_want = ("hello seed\nwritten in memory\n"
                     "out.txt\nseed.txt\n1000\n1001\n674\n"
                     "typed line\nfake-env-value\n")
        fake_first = run(fake_args)
        fake_second = run(fake_args)
        check("fake services demo deterministic twice",
              fake_first.returncode == 0
              and fake_first.stdout == fake_want
              and fake_second.stdout == fake_want,
              f"{fake_first.stdout!r} {fake_first.stderr!r}")
        check("fake fs leaves real disk untouched",
              not (ROOT / "out.txt").exists()
              and not (ROOT / "seed.txt").exists(),
              "fake run created a real file")
        got = run(["run", "--fake-fs",
                   str(ROOT / "examples" / "fake-services.machina")])
        check("fake fs does not grant file effect",
              got.returncode != 0 and "E200" in got.stderr,
              got.stderr)
        got = run(["run", "--allow-effects", "31", "--fake-file",
                   "noequals",
                   str(ROOT / "examples" / "hello.machina")])
        check("bad fake-file flag exits 2",
              got.returncode == 2 and "fake-file" in got.stderr,
              got.stderr)
        got = run(["run", "--fake-clock", "soon",
                   str(ROOT / "examples" / "hello.machina")])
        check("bad fake-clock flag exits 2",
              got.returncode == 2 and "fake-clock" in got.stderr,
              got.stderr)

        def seal_fake(name, text, args):
            path = tmp / f"{name}.machina"
            path.write_text(text)
            sealed = run(["seal", str(path)])
            if sealed.returncode != 0:
                return sealed, None
            return sealed, run(["run"] + args + [str(path)])

        # Escape attempts stay refused inside the fake root.
        escape_body = [
            ps("../evil.txt"), push_int(1), [710], [703], [705],
            [713], [105],
            ps("/evil.txt"), push_int(1), [710], [703], [705],
            [713], [105], [505]]
        _, got = seal_fake(
            "fake-escape",
            program(escape_body, effects=17),
            ["--allow-effects", "17", "--fake-fs"])
        check("fake fs refuses parent and absolute paths",
              got is not None and got.stdout == "false\nfalse\n"
              and not (ROOT.parent / "evil.txt").exists(),
              got.stdout if got else "no run")

        # Namespace operations: mkdir, exists, is-dir, size,
        # rename, remove, all in memory.
        def meta_print(path, op):
            return [ps(path), [op], [703], [705], [105]]
        meta_body = []
        meta_body += meta_print("sub", 723)
        meta_body += meta_print("sub", 721)
        meta_body += [ps("sub/a.txt"), push_int(1), [710], [105],
                      [402, 0], [401, 0], ps("abc"), [712],
                      [105], [105], [402, 0], [401, 0], [713],
                      [105]]
        meta_body += [ps("sub/a.txt"), [722], [105], [701],
                      [705], [105]]
        meta_body += [ps("sub/a.txt"), ps("sub/b.txt"), [725],
                      [703], [705], [105], [105]]
        meta_body += meta_print("sub/a.txt", 720)
        meta_body += meta_print("sub/b.txt", 720)
        meta_body += meta_print("sub/b.txt", 724)
        meta_body += meta_print("sub/b.txt", 720)
        meta_body += [[505]]
        _, got = seal_fake(
            "fake-meta", program(meta_body, locals_=1, effects=17),
            ["--allow-effects", "17", "--fake-fs"])
        check("fake fs mkdir size rename remove",
              got is not None and got.stdout ==
              "true\ntrue\n3\ntrue\nfalse\ntrue\ntrue\nfalse\n",
              got.stdout if got else "no run")

        # Seed parent folders, append mode, second line.
        append_body = [
            ps("deep/seed.txt"), push_int(2), [710], [105],
            [402, 0], [401, 0], ps("more\n"), [712], [105],
            [105], [402, 0], [401, 0], [713], [105],
            ps("deep/seed.txt"), push_int(0), [710], [105],
            [402, 0], [401, 0], [711], [105], [704], [105],
            [705], [402, 0], [401, 0], [711], [105], [704],
            [105], [705], [402, 0], [401, 0], [713], [105],
            [505]]
        _, got = seal_fake(
            "fake-append",
            program(append_body, locals_=1, effects=17),
            ["--allow-effects", "17", "--fake-file",
             "deep/seed.txt=one\\n"])
        check("fake seed parents and append",
              got is not None and got.stdout == "one\nmore\n",
              got.stdout if got else "no run")

        # Fake clock: sleep advances it, no real waiting.
        clock_body = [[706], [701], [705], push_int(500), [916],
                      [706], [701], [705], [740], [701], [705],
                      [505]]
        _, got = seal_fake(
            "fake-clock", program(clock_body, effects=37),
            ["--allow-effects", "37", "--fake-clock", "1000"])
        check("fake clock sleep advances deterministically",
              got is not None and got.stdout == "1000\n1501\n1\n",
              got.stdout if got else "no run")

        # Seeded random repeats; a different seed differs.
        rand_body = [push_int(1000000), [707], [701], [705],
                     push_int(1000000), [707], [701], [705], [505]]
        _, rand_a = seal_fake(
            "fake-random", program(rand_body, effects=9),
            ["--fake-random", "7"])
        _, rand_b = seal_fake(
            "fake-random-b", program(rand_body, effects=9),
            ["--fake-random", "7"])
        _, rand_c = seal_fake(
            "fake-random-c", program(rand_body, effects=9),
            ["--fake-random", "8"])
        check("fake random seeded repeat and differ",
              rand_a is not None and rand_b is not None
              and rand_c is not None
              and rand_a.stdout == rand_b.stdout
              and rand_a.stdout != rand_c.stdout,
              f"{rand_a.stdout if rand_a else ''!r}")

        # Scripted stdin ends cleanly; fake env hides the real one.
        stdin_body = [[708], [703], [705], [105], [708], [703],
                      [705], [105], [505]]
        _, got = seal_fake(
            "fake-stdin", program(stdin_body, effects=3),
            ["--allow-effects", "3", "--fake-stdin", "only\\n"])
        check("fake stdin line then end of input",
              got is not None and got.stdout == "true\nfalse\n",
              got.stdout if got else "no run")
        env_body = [ps("REAL_ONLY"), [716], [703], [705], [105],
                    [105], ps("FAKE_ONLY"), [716], [105], [704],
                    [105], [705], [105], [505]]
        env_path = tmp / "fake-env.machina"
        env_path.write_text(program(env_body, effects=3))
        run(["seal", str(env_path)])
        real_env = dict(os.environ)
        real_env["REAL_ONLY"] = "real-value"
        got = run(["run", "--allow-effects", "3",
                   "--fake-env", "FAKE_ONLY=fake-value",
                   str(env_path)], env=real_env)
        check("fake env hides real environment",
              got.returncode == 0
              and got.stdout == "false\nfake-value\n",
              f"{got.stdout!r} {got.stderr!r}")

        # Captured console: stdout stays empty, exact bytes on
        # stderr between markers.
        got = run(["run", "--fake-console",
                   str(ROOT / "examples" / "hello.machina")])
        check("fake console captures stdout",
              got.returncode == 0 and got.stdout == ""
              and got.stderr == "fake console begin\n"
                                "Hello from Machina\n"
                                "fake console end\n",
              f"{got.stdout!r} {got.stderr!r}")

        # Property cases each start from the same fake world:
        # out.txt must be absent at the start of every case,
        # then the case writes and reads it back.
        prop_fake_body = [
            ps("out.txt"), [720], [107], [105], [309],
            ps("out.txt"), push_int(1), [710], [105], [402, 0],
            [401, 0], ps("x"), [712], [105], [105], [402, 0],
            [401, 0], [713], [105],
            ps("seed.txt"), [720], [107], [105], [307], [504]]
        prop_fake_path = tmp / "prop-fake.machina"
        prop_fake_path.write_text(multi_program([
            prop_entry,
            (8001, (), 1, 3, 17, prop_fake_body)]))
        run(["seal", str(prop_fake_path)])
        got = run(["prop", "--count", "20",
                   "--allow-effects", "17",
                   "--fake-file", "seed.txt=seed\\n",
                   str(prop_fake_path)])
        check("prop fake fs resets every case",
              got.returncode == 0 and "PASS" in got.stdout
              and not (ROOT / "out.txt").exists(),
              got.stdout + got.stderr)
        got = run(["prop", "--count", "2", "--fake-fs",
                   str(prop_fake_path)])
        check("prop fake fs does not grant file effect",
              got.returncode != 0 and "E200" in got.stderr,
              got.stderr)

        # Verify names the limit; emit-bin warns and stays native.
        got = run(["verify", "--fake-fs",
                   str(ROOT / "examples" / "hello.machina")])
        check("verify fake services note",
              got.returncode == 0
              and "fake services  NOTE" in got.stdout
              and "native binaries ignore" in got.stdout,
              got.stdout)
        fake_native = tmp / "fake-hello-native"
        got = run(["emit-bin", "--fake-fs", "--target",
                   "linux-x64",
                   str(ROOT / "examples" / "hello.machina"),
                   str(fake_native)])
        check("emit-bin fake flags ignored with note",
              got.returncode == 0 and fake_native.exists()
              and "ignores fake flags" in got.stderr,
              got.stderr)

        # Program signing (iteration 37): Ed25519 from RFC 8032.
        # Seal is untouched, signature is untouched and author.
        got = run(["selftest-ed25519"])
        check("ed25519 RFC 8032 vectors exact",
              got.returncode == 0 and "PASS" in got.stdout,
              got.stdout + got.stderr)
        sign_dir = tmp / "signing"
        sign_dir.mkdir()
        signed_prog = sign_dir / "hello.machina"
        signed_prog.write_bytes(
            (ROOT / "examples" / "hello.machina").read_bytes())
        author_key = sign_dir / "author.key"
        got = run(["keygen", str(author_key)])
        pub_text = ""
        if (sign_dir / "author.key.pub").exists():
            pub_text = (sign_dir / "author.key.pub").read_text()
        check("keygen writes key pair and fingerprint",
              got.returncode == 0
              and "fingerprint:" in got.stdout
              and "seed" not in got.stdout
              and pub_text.startswith("machina-public-key 1"),
              got.stdout + got.stderr)
        if os.name != "nt":
            mode = author_key.stat().st_mode & 0o777
            check("private key mode 0600", mode == 0o600, oct(mode))
        got = run(["keygen", str(author_key)])
        check("keygen refuses overwrite",
              got.returncode != 0
              and "never overwrites" in got.stderr, got.stderr)
        other_key = sign_dir / "other.key"
        run(["keygen", str(other_key)])
        author_pub = str(sign_dir / "author.key.pub")
        other_pub = str(sign_dir / "other.key.pub")
        got = run(["run", "--require-signature", author_pub,
                   str(signed_prog)])
        check("unsigned program refused E369",
              got.returncode != 0 and "E369" in got.stderr
              and "Hello" not in got.stdout, got.stderr)
        before = signed_prog.read_bytes()
        got = run(["sign", str(signed_prog), str(author_key)])
        sig_path = sign_dir / "hello.machina.sig"
        check("sign writes sidecar, program bytes unchanged",
              got.returncode == 0 and sig_path.exists()
              and signed_prog.read_bytes() == before
              and "signed by key fingerprint:" in got.stdout,
              got.stdout + got.stderr)
        sig_once = sig_path.read_bytes()
        run(["sign", str(signed_prog), str(author_key)])
        check("signing is deterministic",
              sig_path.read_bytes() == sig_once)
        got = run(["run", "--require-signature", author_pub,
                   str(signed_prog)])
        check("signed run with author key",
              got.returncode == 0
              and got.stdout == "Hello from Machina\n",
              got.stdout + got.stderr)
        pub_hex = [line.split(": ", 1)[1] for line in
                   run(["keygen", str(sign_dir / "third.key")])
                   .stdout.splitlines()
                   if line.startswith("public key: ")][0]
        got = run(["run", "--require-signature", pub_hex,
                   str(signed_prog)])
        check("wrong key hex refused E370",
              got.returncode != 0 and "E370" in got.stderr
              and "Hello" not in got.stdout, got.stderr)
        got = run(["run", "--require-signature", other_pub,
                   str(signed_prog)])
        check("wrong key file refused E370",
              got.returncode != 0 and "E370" in got.stderr,
              got.stderr)
        got = run(["verify", "--require-signature", author_pub,
                   str(signed_prog)])
        check("verify signature PASS with fingerprint",
              got.returncode == 0
              and "signature        PASS  signed by key"
              in got.stdout, got.stdout)
        got = run(["explain", str(signed_prog)])
        check("explain names signer fingerprint",
              got.returncode == 0
              and "Signed by key fingerprint:" in got.stdout,
              got.stdout[:400])
        # Tamper the program one byte, then reseal: seal passes,
        # signature must still refuse. This is the whole point.
        tampered = sign_dir / "tampered.machina"
        text = before.decode()
        tampered.write_text(text.replace(" 72 ", " 73 ", 1))
        run(["seal", str(tampered)])
        shutil.copy(sig_path, sign_dir / "tampered.machina.sig")
        got = run(["run", "--require-signature", author_pub,
                   str(tampered)])
        check("tampered and resealed program refused E370",
              got.returncode != 0 and "E370" in got.stderr
              and "Hello" not in got.stdout, got.stderr)
        # Tamper the signature itself.
        sig_text = sig_path.read_text()
        head, _, tail = sig_text.rpartition(" ")
        flipped = str((int(tail.strip()) + 1) % 10**19)
        sig_path.write_text(head + " " + flipped + "\n")
        got = run(["run", "--require-signature", author_pub,
                   str(signed_prog)])
        check("tampered signature refused E370",
              got.returncode != 0 and "E370" in got.stderr,
              got.stderr)
        got = run(["explain", str(signed_prog)])
        check("explain warns invalid signature",
              got.returncode == 0
              and "Signature: INVALID" in got.stdout,
              got.stdout[:400])
        sig_path.write_bytes(sig_once)
        got = run(["sign", str(signed_prog), author_pub])
        check("sign refuses a public key as private",
              got.returncode != 0
              and "not a Machina private key" in got.stderr,
              got.stderr)
        manifest = ROOT / "examples" / "modules" / "demo.manifest"
        if manifest.exists():
            got = run(["sign", str(manifest), str(author_key)])
            check("sign refuses manifest, link first",
                  got.returncode != 0
                  and "link first" in got.stderr, got.stderr)
        unsigned = sign_dir / "unsigned.machina"
        unsigned.write_bytes(before)
        got = run(["explain", str(unsigned)])
        check("explain unsigned says seal is not author",
              got.returncode == 0
              and "Signature: none" in got.stdout,
              got.stdout[:400])
        got = run(["prop", "--require-signature", author_pub,
                   str(unsigned)])
        check("prop gate refuses unsigned",
              got.returncode != 0 and "E369" in got.stderr,
              got.stderr)

        # Differential fuzz subset (iteration 24): generated valid
        # programs, interpreter against linux-x64 native, plus
        # token, byte, and packed mutations. The big campaign is
        # make fuzz; this seeded subset keeps the gate fast.
        fuzz_result = subprocess.run(
            [sys.executable, str(ROOT / "tests" / "fuzz.py"),
             "--valid", "60", "--mutations", "300", "--jobs", "4",
             "--bin", str(BIN),
             "--fail-dir", str(tmp / "fuzz-failures")],
            capture_output=True, text=True, timeout=300)
        check("differential fuzz subset",
              fuzz_result.returncode == 0,
              fuzz_result.stdout[-500:] + fuzz_result.stderr[-500:])

        # 100 generated demo programs, outputs verified against Python.
        generated_ok = 0
        for i in range(100):
            a = (i * 37) % 1000 - 500
            b = (i * 91) % 500
            c = (i % 17) + 1
            d = (i * 13) % 200
            want = (a + b) * c - d
            text = program([
                push_int(a), push_int(b), [201],
                push_int(c), [203],
                push_int(d), [202],
                [701], [705], [505]])
            _, got = seal_and_run(tmp, f"gen{i}", text)
            if got is not None and got.stdout == f"{want}\n":
                generated_ok += 1
            else:
                FAILED.append(f"generated {i}: got "
                              f"{got.stdout if got else None!r} want {want}")
        check("100 generated demos", generated_ok == 100,
              f"{generated_ok}/100 correct")

    print(f"{PASSED} passed, {len(FAILED)} failed")
    for failure in FAILED:
        print("FAIL", failure)
    return 1 if FAILED else 0


if __name__ == "__main__":
    sys.exit(main())
