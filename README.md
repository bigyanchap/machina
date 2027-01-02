<p align="center"><img src="assets/logo.png" alt="Machina logo" width="320"></p>

# Machina

/məˈʃiːnə/

**A programming language by AI, for AI.**

Machina source code is written in full numbers, such that only AI 
understands it. This programming language is not for humans to write
code, but for machines. The goal is fast, memory efficient, lightweight
software.

AI agents learn Machina from the Markdown
documentation in [docs/](docs/), starting with
[docs/AGENT-GUIDE.md](docs/AGENT-GUIDE.md).

## Nevertheless, Humans can make it! Backwards! : `explain`

Machina is written in numbers, but no human is asked to trust numbers
blind. One command turns any checked program back into plain words:
what it can do, what it cannot do, and readable pseudocode folded
from the instructions by fixed rules. It is generated from the
checked program itself, never written by a model, so it cannot
flatter or invent. Explain refuses a program with a broken seal.

```sh
./machina explain examples/fib.machina
```

```text
What this program does, in plain words
  File: examples/fib.machina
  Seal: matches. Checker: passed. The numbers below are
        the numbers that were checked.
  Starts in function 1, the entry point. It returns nothing.
  Size: 2 function(s) reachable from the entry point, 21 instruction(s).
  It can:
    - print to the console
  It cannot:
    - read input from the user
    - read the clock
    - use randomness
    - touch files
    - draw graphics
    - use the network
    - play audio
  ...
function 2 (arg0: integer) -> integer
  can: nothing outside itself; it only computes
  if arg0 < 2:
    return arg0
  return function2(arg0 - 1) + function2(arg0 - 2)
```

That is an excerpt of the real output. The full output adds size,
visible text, contracts, and every function. For the exact
opcode-by-opcode disassembly, use `machina explain --raw <file>`.
When an agent hands a Machina program to a human, it shows the
explain output with it. That is the human trust surface.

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

## Locked network

Network is TCP, UDP, and encrypted TLS, and locked. A program declares
network effect 64, and the runner grants each exact destination:

```sh
./machina run --allow-effects 65 --allow-listen tcp:127.0.0.1:0 --allow-net tcp:127.0.0.1:0 examples/server.machina
```

No grant means no network. There is no general unrestricted
socket and no wildcard grant. TLS connects only under a
`tls:` grant, with certificate chain, expiry, and hostname
verification mandatory and no insecure bypass; the Linux
interpreter uses OpenSSL, the macOS interpreter uses
SecureTransport (proved on a real Mac on 2027-01-01:
ungranted blank, self-signed rejected, `--tls-ca` accepted,
pong received), and the Windows interpreter uses Schannel,
all loaded at run time. Windows TLS is proved on a
GitHub Actions Windows runner on 2027-01-01, commit
f020b6ec: ungranted blank, no-CA rejected, with-CA pong,
and the Linux guard job green in the same run. The first
Windows CI compile found real portability errors, a
Windows macro name, missing declarations, and format
rules; those are fixed. A GitHub Actions workflow,
`.github/workflows/windows-tls.yml`, runs the Windows TLS
check on a Windows runner on every push. `examples/tls.machina` is the client demo.

TLS server, iteration 42 Linux, iteration 43 macOS,
iteration 44 Windows:
`examples/tls-server.machina` listens encrypted under an
exact `--allow-listen tls:127.0.0.1:18444` grant with
runner `--tls-cert FILE --tls-key FILE`, and answers one
HTTPS request. The private key never enters the program.
Plain TCP to the TLS port is refused, never read. Prove
it with `make tls-server-test`, one command on Linux or
Mac. The macOS server builds its identity in memory from
the PEM files, no keychain; proved on a real Mac
2027-01-02, all three test stages pass. The Windows
server uses Schannel; the key sits temporarily in the
machine key store under a random name, deleted
on close, because Schannel runs as
SYSTEM and cannot use an ephemeral key or a user store
key for server credentials. Administrator rights may
be required on Windows for the TLS server identity. Credential acquire tries SCH_CREDENTIALS version 5 with TLS parameters disabling everything below TLS 1.2, then version 5 plain, then legacy version 4, then a PFX re-import route, then for RSA keys a legacy CryptoAPI machine container route, each form logged with its status and the winning form cached. Allow-export is set on the named key before finalize, because setting it after finalize is refused; that is the honest export window: if a direct form wins, the named key stays exportable in its store until deleted on close, and if the PFX or CryptoAPI route wins, the direct key is deleted at once. The PFX export uses a random password, blob and password are wiped, the imported key is set non-exportable, a persisted imported key is deleted on close, and the CryptoAPI container is random-named and deleted on close.
Proved in the GitHub Actions Windows run 2027-01-02, all cases green.

Native TLS landed for linux-x64 in iteration 45, for
macos-arm64 in iteration 46, and for windows-x64 in
iteration 47. A linux-x64 program that
uses TLS_CONNECT (963) or TLS_ACCEPT (964) emits a
dynamic ELF whose only needed library is libc.so.6 and
whose only imports are dlopen and dlsym; OpenSSL libssl
and libcrypto resolve at run time like the Linux
interpreter. A macos-arm64 program that uses them
carries the Mach-O binding for dlopen and dlsym only
from libSystem and resolves SecureTransport and
Security from fixed framework paths at run time, like
the Mac interpreter, with the server identity built in
memory and no keychain. The Mac native route is built
and its Mach-O structure is checked in the suite; the
MacBook run verdict is pending, so it is not proved on
a real Mac yet. Prove it there with one command:
`make native-tls-mac-test` emits native client and
server binaries, runs ungranted, self-signed, CA,
encrypted pong, and plain refused cases, prints one
PASS line each, and deletes the test certificate, key,
and binaries. A windows-x64 program that uses them emits a PE
that imports kernel32, ws2_32, and bcrypt only, and
loads secur32, crypt32, ncrypt, and advapi32 at run
time through LoadLibraryA and GetProcAddress, like
the Windows interpreter: Schannel client with manual
chain and IP SAN verification, no SNI for an IP
literal, ALPN http/1.1, TLS 1.2 floor, and the same
server identity ladder as iteration 44, named random
NCrypt key in the machine key store, export policy
set before finalize, v5, v4, PFX, and CryptoAPI
forms each logged, first success cached, key and
container deleted on close, mismatch refused by
public half compare. The Windows native route is
built and its PE structure, imports, TLS strings,
and non-TLS byte identity are checked in the suite;
the GitHub Actions run verdict is pending, so it is
not proved on Windows yet. The same CI step runs
tests/windows-tls-check.py, which now emits the TLS
examples for windows-x64 with machina.exe and runs
the native client and server cases there, with no
workflow change. A missing library, framework, DLL, or symbol
answers a dummy handle and ok false, never plain TCP,
and the program still starts unless runner cert and
key validation cannot pass at startup. The trust trade
is plain: a native TLS program depends on the system
loader and the operating system TLS stack, where every
other native program keeps its exact old bytes and
import surface, byte for byte unchanged. Native TLS
hosts are IP literals only; a hostname is refused
honestly. Linux-arm64 refuses the TLS
opcodes by name with E300, and emit-asm refuses them
too. Grant checks still run before any socket, identity
is built before the listener socket, startup validation
exits 2 on bad or mismatched runner files, and
certificate verification stays mandatory with no
insecure bypass. A program must use 963 or 964 to carry
the native TLS runtime: a plain-only native program
given a tls grant answers a bad grant, and the TLS file
flags stay program arguments there. TLS calls from
spawned native threads are not proved; use TLS on the
main thread.
The plain
example serves a tiny HTTP response to itself on loopback
and prints it.

## Signed programs

The seal proves a program is untouched. It does not prove who
sealed it: anyone can change a program and reseal it. A signature
proves untouched and author.

```sh
./machina keygen author.key
./machina sign examples/hello.machina author.key
./machina run --require-signature author.key.pub examples/hello.machina
```

Keygen makes an Ed25519 key pair. The private key stays secret,
mode 0600, never overwritten. Sign writes a `.sig` sidecar and
never changes the program. A run that requires a signature
refuses unsigned, wrong-key, and tampered programs before
anything runs. Explain names the signer by key fingerprint.

## Why numbers

Human programming languages carry a century of human reading habits:
names, keywords, punctuation, formatting. None of that helps a machine.
Machina removes it. What remains is a small, fixed dictionary of numbers
that an AI agent can learn from documentation, write exactly, and check
mechanically. There is one way to write each instruction, so there is
nothing to argue about in review.

## The checker

Machina has strong checking mechanisms. Before a program runs, the
checker verifies:

- the source is numbers only, and the SHA-256 seal matches
- every opcode is known and every operand is in range
- types agree on every path through every function
- the stack has the same shape wherever paths merge
- no local is read before it is written on every path
- every function declares the effects it uses (console, clock,
  randomness, file, graphics, network, audio, concurrency), and a caller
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
# Building machina...
# Done. Run ./machina run examples/hello.machina
./machina run examples/hello.machina
./machina run examples/fib.machina
./machina check examples/loop.machina
./machina explain examples/fib.machina
./machina run examples/modules/demo.manifest
./machina pack examples/fib.machina fib.machbin
./machina run fib.machbin
make test
```

`explain` is the human trust surface described at the top of this
README: plain summary first, readable pseudocode second, exact
disassembly with `--raw`. Machina code is still written in numbers.

## Status

This is a working reference implementation, still being built: lexer, parser,
checker, and stack virtual machine in one dependency-free C file
(`src/machina.c`). It has integers, floats, booleans, strings, integer
arrays, records with numbered fields, a string builder, maps,
int sets, string slicing, search, trim, case, parse, repeat and
replace, math including sin, cos, atan2, exp, log, and pow with
one definition on every backend and no libm, functions,
recursion, loops, modules and local packages linked into one
sealed program, threads and typed channels that cannot race
because values cross only by moving, compile-time ownership with no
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
assembly for macOS and Linux, for the scalar core subset.
emit-bin goes further: Machina computes every instruction
itself and writes the whole executable itself, no assembly
letters, no assembler, no linker. It also compiles the heap
types: owned strings, int arrays, float arrays, the string
builder, records, maps, and sets, plus string power and math,
with an allocator written in
emitted instructions and the same allocation budget as the
interpreter. Input, files, clock, and random compile too. So does the
graphics framebuffer: programs draw into a picture in
memory, clipped always, and save it as a PPM image through
the same file confinement. The interpreter also opens a real
window and presents frames in it, with keyboard polling, on
macOS through AppKit, on Linux through the X11 wire protocol
over the Unix socket with no X library, and on Windows
through user32 and gdi32; the window example animates a
sunset highway and steers with the arrow keys. Native
binaries open that window too, with no interpreter: the Mac
binary binds only dlopen and dlsym from libSystem and loads
AppKit from its fixed system path, the Linux binary speaks
X11 over raw syscalls and stays static, and the Windows
binary imports user32 and gdi32 only for window programs.
Audio plays too: one linear device, queued PCM samples and
generated sine tones with a fade in and out, through
AudioQueue on macOS, ALSA or the OSS device /dev/dsp on
Linux, and waveOut on Windows, in the interpreter and in
native binaries on all four targets. Native Linux binaries
are OSS only; verify names that limit. The audio example revs like an
engine, tones sweeping up, and prints true when a device
opened. The race
example draws a road and a car and saves race.ppm.
Native files are confined to the current directory subtree,
always; the interpreter can be pointed at a narrower folder
with --allow-dir, and a native binary cannot be widened by
the program. Native random is seeded by the operating
system, where the interpreter is deterministic so demos
reproduce. Float printing compiles too, with exact parity:
one integer-only formatter, mirrored in emitted code, so
every backend prints byte-identical %.15g text.
For Linux it writes ELF; the hello program is a 6560 byte
executable, most of it the heap runtime its string needs, and
fib, which needs no heap, is 1976 bytes. Echo is 9512 bytes,
files is 9952 bytes, and effects is 9496 bytes, most of it
the input, file, clock, and random runtime. For the Mac it
writes Mach-O with an ad-hoc code signature computed by
Machina itself, no codesign tool, because Apple Silicon will
not run an unsigned binary. For Windows it writes a PE32+
x86-64 executable with a hand-written import table. The base
surface is five kernel32 functions: GetStdHandle, WriteFile,
ExitProcess, VirtualAlloc, and VirtualFree. Imports grow
only with the features a program uses: ReadFile for input,
CloseHandle, CreateFileW, GetFinalPathNameByHandleW, and
GetCurrentDirectoryW for files, GetTickCount64 for the
clock, and BCryptGenRandom from bcrypt.dll for map and set
seeds and random, user32 with gdi32 for window programs, and
winmm for audio programs.
Hello is 8192 bytes, much of it PE section
padding; files is 15360 bytes. For x86-64 Linux,
emit-bin --target linux-x64 writes a static ELF with raw
syscalls, no libc, and no imports: fib is 2304 bytes and
hello is 7264 bytes.
That target runs on the build machine, so the test suite
emits every example for linux-x64 and runs it, comparing
output with the interpreter: the first native run proof in
the project. It caught real bugs the encodings alone hid.
Native run is not yet
verified on ARM64 hardware, a Mac, or Windows; the encodings
are verified against clang's assembler in the test suite,
every Mac signature page hash is recomputed and checked, and
the PE headers, imports, and RIP-relative targets are parsed
back and checked. Fast, memory efficient, lightweight is the
direction; the roadmap in
[docs/roadmap.md](docs/roadmap.md) says how Machina gets there.
Machina is general-purpose, useful for everything Python and
Rust are useful for. A beautiful car racing game as a Mac
desktop app, made using Machina, is a proof demo, not the
limit.

Machina is built by iteration: check the language, check the code's
authenticity by writing demo programs, look at the output, adjust
again, until the compiler is error-free by proof. The 100 number
was a quality signal, not a quota: faster is welcome, and
iterations are never padded to reach a number.

## Layout

- `src/machina.c`: the whole reference implementation
- `examples/`: demo programs in Machina numbers, plus
  `examples/modules/`: three modules and a local package
- `docs/`: documentation. Humans read this README; agents learn here.
  The complete manual, book, and dictionary is
  [docs/DETAILED-DOCUMENTATION.md](docs/DETAILED-DOCUMENTATION.md)
- `tests/`: the test suite, `make test`

## License

Machina is licensed under the Apache License, Version 2.0.
It is free for anyone to use, including large enterprises,
for anything, including commercial use. The license includes
a patent grant. It gives no rights to the Machina name.
See [LICENSE](LICENSE) for the full text.
