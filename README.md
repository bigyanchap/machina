# Machina

**A programming language understood and maintained by AI.**

Machina source code is written in full numbers, such that AI only
understands it. This programming language is not for humans to write
code, but for machines. The goal is fast, memory efficient, lightweight
software.

Humans read this README. AI agents learn Machina from the Markdown
documentation in [docs/](docs/), starting with
[docs/AGENT-GUIDE.md](docs/AGENT-GUIDE.md).

## What a Machina program looks like

This is `examples/hello.machina`. It prints `Hello from Machina`.

```text
1001 3 1 1 0 7767166167242305876 17994570565426817518 12602910870119194846 8809032250881157535

2001 1 0 0 0 1 5
  104 18 72 101 108 108 111 32 102 114 111 109 32 77 97 99 104 105 110 97
  704
  105
  705
  505
2999
```

Every number has one fixed meaning, defined in
[docs/language.md](docs/language.md). `104` pushes a string, the next
number is its length, then one number per character. `704` prints a
string and borrows it, so it stays on the stack; `105` drops it,
freeing its memory; `705` prints a newline, `505` halts. The long number in the
first line is a SHA-256 integrity seal: change any number in the
program and the checker refuses to run it until an agent seals it again.

## Why numbers

Human programming languages carry a century of human reading habits:
names, keywords, punctuation, formatting. None of that helps a machine.
Machina removes it. What remains is a small, fixed dictionary of numbers
that an AI agent can learn from documentation, write exactly, and check
mechanically. There is one way to write each instruction, so there is
nothing to argue about in review.

## The checker

Machina has checking mechanisms in the spirit of the Blood programming
language. Before a program runs, the checker verifies:

- the source is numbers only, and the SHA-256 seal matches
- every opcode is known and every operand is in range
- types agree on every path through every function
- the stack has the same shape wherever paths merge
- no local is read before it is written on every path
- every function declares the effects it uses (console, clock,
  randomness, and later file, graphics, network, audio), and a caller
  must declare everything its callees use
- calls match the callee's parameter count and types
- returns match the declared return type, with nothing left on the stack
- strings and arrays have exactly one owner: no use after move, no
  leak at return, no double free, and cloning is explicit
- jump targets stay inside the function

A program that fails any check does not run. It cannot be sealed either.
See [docs/checker.md](docs/checker.md).

## Quick start

You need a C compiler and `make`. On a Mac, that is the Xcode command
line tools.

```sh
make
./machina run examples/hello.machina
./machina run examples/fib.machina
./machina check examples/loop.machina
./machina explain examples/fib.machina
./machina pack examples/fib.machina fib.machbin
./machina run fib.machbin
make test
```

`explain` decodes a numeric program back into human words, for review.
It is a reading tool. Machina code is still written in numbers.

## Status

Version 0.10 is a working reference implementation: lexer, parser,
checker, and stack virtual machine in one dependency-free C file
(`src/machina.c`). It has integers, floats, booleans, strings, integer
arrays, records with numbered fields, a string builder, functions,
recursion, loops, compile-time ownership with no
garbage collector and no reference counting, declared effects with
explicit run-time grants, instruction and allocation budgets, a
SHA-256 integrity seal, and a packed distribution form about 2.4
times smaller than the decimal text that strips dead functions. The test suite
runs the examples, checker rejection cases, packed tamper cases, fuzz
mutations, and 100 generated demo programs verified against known
answers, and passes under AddressSanitizer and
UndefinedBehaviorSanitizer (`make test-asan`). Security limits are
stated plainly in [SECURITY.md](SECURITY.md).

Native output now exists in two forms. emit-asm writes ARM64
assembly for macOS and Linux. emit-bin goes further: Machina
computes every ARM64 instruction word itself and writes the whole
executable itself, no assembly letters, no assembler, no linker.
For Linux it writes ELF; the hello program is an 825 byte
executable. For the Mac it writes Mach-O with an ad-hoc code
signature computed by Machina itself, no codesign tool, because
Apple Silicon will not run an unsigned binary. Native run is not
yet verified on ARM64 hardware or a Mac; the encodings are
verified word by word against clang's assembler in the test
suite, and every signature page hash is recomputed and checked.
PE for Windows is later. Fast, memory efficient, lightweight is the
direction; the roadmap in
[docs/roadmap.md](docs/roadmap.md) says how Machina gets there,
ending with the final proof: a beautiful car racing game as a Mac
desktop app, made using Machina.

Machina is built by iteration: check the language, check the code's
authenticity by writing demo programs, look at the output, adjust
again, at least 100 times. The log is in
[ITERATIONS.md](ITERATIONS.md).

## Layout

- `src/machina.c`: the whole reference implementation
- `examples/`: demo programs in Machina numbers
- `docs/`: documentation. Humans read this README; agents learn here
- `tests/`: the test suite, `make test`
- `ITERATIONS.md`: the iteration log
