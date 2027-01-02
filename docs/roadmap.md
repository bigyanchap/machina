# Machina roadmap

The goal: a programming language in full numbers basically made for AI agents to understand it quickly and the compiled code is fast, memory efficient, lightweight software, with strong checking mechanisms. 

It is built in iterations through demo programs until the compiler is error-free by proof.
The full blueprint is in [blueprint.md](blueprint.md).

Machina is a general-purpose language useful for everything Python and Rust are useful for. The beautiful car racing game as a Mac desktop app is a proof demo, not the limit. Roadmap domains, named
honestly as future work and not claimed as done: CLI and
automation, data and text processing, servers under the locked
network rule below, JSON and dates, GUI, and
systems programs.

## Done so far

- Numeric source form, fixed dictionary, SHA-256 integrity seal
- Packed distribution form, effect grants, fuzz and sanitizer tests
- Checker: types, stack shape, definite assignment, declared effects,
  call contracts, returns, ranges
- Stack virtual machine in one dependency-free C file
- Ints, floats, bools, strings, int arrays, functions, recursion
- Console, clock, and random host effects
- Records with numbered fields and a string builder (iteration 4)
- Input and confined files behind effect grants, linear file
  handles (iteration 5)
- Maps with keyed hashing, growable arrays, float arrays
  (iteration 6)
- Refinement ranges and contracts with constant tracking in the
  checker (iteration 7)
- Native ARM64 assembly emission bypassing C, core subset,
  macos-arm64 and linux-arm64 targets (iteration 8). Machina must
  work on Mac, Linux, and Windows; Mac is only where Bigyan
  develops it today.
- Rangular guardrails: machina verify one-gate verdict, nearest
  valid number on a wrong opcode, stranger-agent test passed
  first attempt, GUARDRAILS.md (iteration 9)
- Direct numeric machine code: emit-bin computes every ARM64
  instruction word and writes a complete Linux ELF executable,
  no assembly letters, no assembler, no linker (iteration 10).
  Encodings verified against clang word by word; native run not
  yet verified on ARM64.
- Mach-O for the Mac: emit-bin --target macos-arm64 writes a
  complete Mach-O ARM64 executable with an ad-hoc code signature
  computed by Machina itself, no codesign tool (iteration 11).
  Structure and every page hash verified in tests; run verdict
  pending Bigyan's MacBook.
- PE for Windows: emit-bin --target windows-x64 writes a
  complete PE32+ x86-64 executable itself, hand-written headers
  and a kernel32 import table, no assembler, no linker
  (iteration 13). PE structure, imports, and encodings verified
  in tests; run verdict pending a Windows machine.
- Native heap types: owned strings, int arrays, float arrays,
  and the builder compile on all three emit-bin targets, with
  an allocator written in emitted instructions over mmap and
  VirtualAlloc, the interpreter allocation budget, and named
  traps (iteration 14).
- Native records and maps: nested records, owned fields, deep
  clone, recursive drop, open-addressing maps with tombstones
  and growth, and operating system hash seeds compile on all
  three emit-bin targets (iteration 15).
- Native input, files, clock, and random compile on all three
  emit-bin targets (iteration 16). Native files are confined
  to the current directory subtree always: an openat
  component walk with O_NOFOLLOW on Linux and macOS, final
  path checks on Windows. Native random is seeded by the
  operating system; the interpreter stays deterministic.
- Graphics framebuffer (iteration 17): owned framebuffer,
  clipped drawing, PPM save through file confinement, native
  on all three emit-bin targets. The race demo draws a sleek
  supercar on a detailed sunset highway.
- Mac window presentation (iteration 18): linear window
  type, open, present, poll key, close, sleep. The
  interpreter opens a real macOS AppKit window; the demo
  animates the highway and steers with the arrow keys.
- Native Mac window binding (iteration 19): a window-using
  macos-arm64 binary binds exactly _dlopen and _dlsym from
  libSystem through a hand-written dyld bind stream, with a
  __DATA segment for GOT slots and window globals, and the
  emitted runtime mirrors the interpreter window. Non-window
  Mac programs keep the exact old layout. Structure, bind
  stream, and signature hashes verified in tests; run
  verdict pending Bigyan's MacBook.
- Float printing parity (iteration 20): PRINT_FLOAT compiles
  on all three emit-bin targets and in emit-asm. One exact
  integer formatter in the interpreter, mirrored in emitted
  ARM64 and x86-64 code, prints byte-identical %.15g text
  for every double. The types example verifies native
  parity PASS. The formatter is emitted only when
  PRINT_FLOAT is used.
- Linux and Windows window (iteration 21): window opcodes
  open a real window in the interpreter and in native
  binaries on all three platforms. Linux speaks the X11
  wire protocol over the Unix socket with no X library, in
  the interpreter and in emitted ARM64 code over raw
  syscalls; the ELF stays static. Windows calls user32 and
  gdi32, imported only for window programs. No DISPLAY, an
  unsupported host, or a server demanding an authentication
  cookie returns a dummy, because no cookie is ever read.
  The interpreter Linux window is run-verified under Xvfb:
  open, present pixels, keyboard poll, and close by
  WM_DELETE_WINDOW. Native ARM64 and Windows runs are not
  verified yet; the Windows interpreter build is proved
  in CI (2027-01-01, both jobs green). Verify
  reports native parity PASS for the window program.
- Audio (iteration 22): linear audio device type 12, opcodes
  920 to 924, effect 128 explicit grant only. Queued PCM
  write, queue space, generated sine tone with envelope,
  close that waits for queued sound. Interpreter and native
  binaries on all three platforms: AudioQueue on macOS
  through the same dlopen and dlsym binding, OSS /dev/dsp
  on Linux over raw syscalls with the ELF staying static,
  waveOut winmm imports only for audio programs on Windows.
  The interpreter speaks ALSA through dlopen with OSS
  fallback; native Linux binaries are OSS only, and verify
  names that limit. The demo revs
  like an engine and prints false headless. No sound device
  on the build machine, so the dummy path is what is proved
  here; the Mac hearing verdict is pending. Non-audio
  binaries keep their exact old bytes.
- linux-x64 native target and first native run proof
  (iteration 23): emit-bin --target linux-x64 writes a static
  ELF64 x86-64 executable, raw syscalls, no libc, no imports,
  every opcode native including X11 window and OSS audio.
  The build machine is x86_64 Linux, so the test suite now
  emits every example for linux-x64 and runs it, comparing
  stdout, exit code, and files with the interpreter, plus
  crafted heap, map, record, IO, graphics, confinement, and
  trap programs. Running caught bugs no encoding check could:
  a divide helper that destroyed a divisor held in rdx, a
  display number zeroed by a scratch register, and graphics
  argument loads clobbering the height register, which also
  affected the Windows target. Mac, ARM64 Linux, and Windows
  native runs are still unverified on real hardware.
- Differential fuzzing (iteration 24): tests/fuzz.py generates
  seeded valid programs across the whole language and runs each
  in the interpreter and as a linux-x64 native binary, stdout
  and exit code exact, plus pack roundtrip and explain. Token,
  byte, and packed mutations go through check, run, explain,
  verify, and every emit target and must exit cleanly, never
  crash, never hang, with an AddressSanitizer subset. Resealed
  mutations that pass the checker get the same differential run.
  make test carries a fast subset; make fuzz runs 2000 valid
  programs and 10000 mutations. The first campaign found and
  fixed four real bugs: verify segfaulted on a file that does
  not lex, the x64 framebuffer clone copied 2 bytes per pixel
  instead of 3, float-to-int skipped its range trap in native
  code, and native call depth had no limit, so deep recursion
  segfaulted instead of trapping R004 at 256 frames like the
  interpreter. ARM64 and Windows native code still cannot run
  on the build machine; those paths keep encoding and structure
  checks.
- String, math, and set power (iteration 25): slice, find,
  starts-with, ends-with, trim, ASCII upper and lower, parse
  int and float with ok, float-to-string through the exact
  formatter, repeat, and replace (650 to 661), an owned int
  set type 13 with add, remove, has, length, and clear (670
  to 675), and math 820 to 836: abs, min, max, floor, ceil,
  round, trunc, sqrt, sin, cos, atan2, exp, log, and pow.
  Math is one definition shared by the interpreter and the
  emitted ARM64 and x86-64 code, no libm transcendental
  anywhere, bit-identical on every backend, accuracy
  measured against libm in tests. Sets use open addressing
  with a keyed splitmix64 hash and growth on used entries
  including tombstones; the same used-based growth fixed a
  map bug where tombstones could fill the table. Repeat and
  replace results over 100000000 bytes trap R017 before
  allocating. Native in emit-bin on all four targets;
  emit-asm refuses the new power by name. Graphics triangle
  and gradient primitives were skipped in this batch rather
  than rushed.
- Statistics and calculus (iteration 26): float array sum,
  mean, min, max, range, population and sample variance and
  standard deviation, median, percentile with exact linear
  interpolation, mode, correlation, and least squares
  regression (840 to 853), int array sum with checked overflow
  answering ok false, mean as float, min, max, and range (854
  to 858), and calculus by function number: derivative and
  partial derivative by central difference with a magnitude
  scaled step, gradient, Simpson integral, bisection root,
  and golden section minimize (860 to 865). The checker proves
  callee signature and effects like CALL. Two-pass variance
  and correlation, sorted copies that count one allocation and
  never move the caller array, NaN and infinity rules defined
  per statistic, accuracy measured against Python statistics
  and known calculus values in the suite. Native in emit-bin
  on all four targets, helper emitted only for statistics
  users; emit-asm refuses by name. Examples stats and
  calculus, 19 examples.
- CLI power (iteration 27): command line arguments and
  environment under the input effect (714 to 716), standard
  error printing (717, 718), confined folder listing and file
  metadata, mkdir, remove, and rename without overwrite (719
  to 725), strict JSON text access with raw slices, duplicate
  keys first wins, depth and size limits (726 to 735), and
  pure UTC dates plus Unix time (736 to 740). Runner user
  arguments after `--`; native argv on Linux, Mac, and
  Windows with documented quote rules. Native in emit-bin on
  all four targets; emit-asm refuses by name. Example cli,
  20 examples, 191 opcodes.
- Modules and local packages (iteration 28): a module is a
  numeric 1002 file with its own seal, exports, and imports by
  placeholder number; a text manifest lists module files and
  local package folders with exact version match. The linker
  verifies module seals, refuses private imports by name,
  renumbers functions and shapes, rewrites call, calculus, and
  record references, checks the merged whole with effects
  across boundaries, strips dead code, and seals one ordinary
  program. Circular module imports work; circular package
  dependencies refuse. Run, check, verify, explain, pack, and
  emit-bin accept a manifest directly, and explain shows the
  module structure. No registry and no downloading: hosting
  and installation stay end work. Example
  examples/modules/demo.manifest prints the greeting, 81, 42,
  interpreter and linux-x64 native identical.
- Concurrency (iteration 29): real threads and typed bounded
  channels, data-race-free by ownership, no shared mutable
  state and no locks exposed. Spawn moves arguments in, join
  returns the result plus ok, a trapped thread is reported by
  join. One producer and one consumer per channel, ends
  linear, sendable types checked, effect 256 explicit grant
  only. Limits 64 live threads, 1024 live channels, capacity
  1 to 1024, 8 MiB stack each. Native on all four targets:
  clone and futex on Linux, pthread through libSystem on
  Mac, CreateThread and condition variables on Windows, only
  in concurrency programs. Example threads prints 385,
  interpreter and linux-x64 native identical over repeated
  runs. 21 examples, 201 opcodes.
- Human-readable explain (iteration 12): plain summary of what a
  program can and cannot do, seal and checker status, visible
  text, contracts, then readable pseudocode folded by rule from
  the checked program. Prominent at the top of the README, where
  a seasoned developer looks first. Exact disassembly kept as
  explain --raw. Explain refuses an unchecked program.
- Demo programs and a test suite with 100 generated, verified demos
- Human README, agent documentation in Markdown
- Compile-time ownership for strings and arrays: moves, explicit
  clone, borrows, drops, no garbage collector, no reference counting
- Allocation budget and run stats; pack strips dead functions;
  byte-packed checker state; single-allocation strings and arrays

- Data power (iteration 34): string maps with string values,
  string arrays, split and join, and a proper result type
  holding a value or an error string, checker-proved and
  native on all four targets. Example data splits CSV-like
  text, joins it back, looks up a string map, and walks both
  result paths. 24 examples, 229 opcodes.

## Next iterations

1. **General-purpose power, continued.** Data and text
   processing, GUI depth, systems programs, and servers only
   under the locked network rule in item 3. A package registry
   and version ranges wait for the hosting end work.
2. **Stronger checking, continued.** Guard-based refinement
   on paths. Effect swapping for tests landed in iteration
   36: fake in-memory file system, fixed clock, seeded
   random, scripted stdin, fixed environment, and captured
   console in run and prop, resetting per run and per
   property case, never widening a grant, native binaries
   unchanged. Property tests written in Machina itself landed
   in iteration 33: bool functions with ids 8000 to 8999,
   seeded inputs, failures shrink to the smallest case with
   the same failure class, and the fuzzer shrinks a failing
   program while its error code persists. Incremental
   rechecking landed in iteration 32: unchanged
   functions are reused from an authenticated cache, body
   edits recheck one function, signature edits recheck direct
   callers, shape edits recheck shape users, and a corrupt
   cache falls back to a full check.
3. **Window presentation, keyboard, and audio.** The
   framebuffer core landed in iteration 17, windows open on
   macOS, Linux, and Windows in the interpreter and in
   native binaries since iterations 18, 19, and 21, and
   audio landed in iteration 22, and ALSA in the interpreter
   in iteration 35. Locked network landed in iteration 30,
   UDP and IPv6 in iteration 35, TLS client in iteration 39:
   TCP, UDP, and encrypted TLS,
   never a general unrestricted socket like Node or Go. The
   program declares network effect 64, the runner grants only
   an approved host, port, and protocol with `--allow-net` or
   `--allow-listen`, explain shows the permission in plain
   words before running, and time, response size, and
   connection count have limits. A program without that grant
   cannot use the network at all. TLS design landed in
   iteration 38, docs/tls-design.md: grant word tls:,
   mandatory certificate verification, no insecure bypass
   ever, client first, operating system TLS loaded at run
   time. The maintainer approved Route A, and iteration 39
   built the Linux interpreter client through OpenSSL dlopen:
   grant word tls:, mandatory chain, expiry, and hostname
   verification, runner-only --tls-ca, no insecure bypass.
   Iteration 40 adds the macOS interpreter client through
   SecureTransport dlopen, proved on the maintainer MacBook
   on 2027-01-01: ungranted blank, self-signed rejected,
   `--tls-ca` accepted, pong received. Iteration 41 adds
   the Windows interpreter client through Schannel
   (secur32.dll) and the certificate chain API
   (crypt32.dll), loaded at run time, manual credential
   validation, SSL chain policy naming the granted host.
   Proved on a GitHub Actions Windows runner on
   2027-01-01, commit f020b6ec, both jobs green. Iteration 42
   adds the TLS server, Linux first, macOS in iteration
   43: NET_LISTEN
   under a tls listen grant, TLS_ACCEPT 964, runner
   --tls-cert and --tls-key, plain TCP refused, proved by
   make tls-server-test with curl, one command on Linux
   or Mac. Mac server proof pending a real Mac run.
   Windows server proved in GitHub Actions 2027-01-02.
   Native TLS landed for linux-x64 in iteration 45 as a
   dynamic ELF needing libc only, importing dlopen and
   dlsym, resolving OpenSSL at run time, IP literal hosts
   only. Iteration 46 builds native TLS for macos-arm64:
   Mach-O binding for dlopen and dlsym only, SecureTransport
   and Security resolved at run time, identity in memory
   with no keychain, non-TLS Mac binaries byte for byte
   unchanged. Built, MacBook verdict pending, proved
   there by make native-tls-mac-test. Iteration 47 builds
   native TLS for windows-x64: PE importing kernel32,
   ws2_32, and bcrypt only, secur32, crypt32, ncrypt, and
   advapi32 loaded at run time, Schannel client and server
   with the iteration 44 identity ladder, non-TLS Windows
   binaries byte for byte unchanged. Built, GitHub Actions
   verdict pending, proved there by the native PE cases in
   tests/windows-tls-check.py, no workflow change.
   Linux-arm64 still refuses with E300. Program signing landed in iteration 37:
   Ed25519 from RFC 8032 in the tool, private key mode 0600
   and never overwritten, sidecar signature over the exact
   program bytes, and a require-signature gate that refuses
   unsigned, wrong-key, and tampered programs before anything
   runs. Seal is untouched, signature is untouched and
   author.
4. **Native compilation, continued.** emit-bin writes Linux ARM64
   ELF (iteration 10), Mac Mach-O with ad-hoc signing
   (iteration 11), and Windows PE32+ (iteration 13) directly,
   heap types compile on all three (iteration 14), records
   and maps compile on all three (iteration 15), and input,
   files, clock, and random compile on all three
   (iteration 16), the graphics framebuffer compiles on
   all three (iteration 17), window opcodes compile native
   on all three (iterations 19 and 21), and float printing
   compiles on all three with exact %.15g parity
   (iteration 20), and linux-x64 runs natively with run proof
   (iteration 23). Iteration 31 split the native runtime by
   feature, so a string program carries no map or record
   helpers and a scalar program carries no heap runtime, and
   added a benchmark suite measuring binary size, memory use,
   and speed against Python and C on the same workloads, plus
   Rust when rustc is installed. Next: run the other targets
   on real hardware to prove parity with the interpreter, and
   optimizer work measured by that suite.
5. **Window, audio, and the racing game.** Graphics draws
   into a framebuffer, saves PPM frames, and presents in a
   real window with keyboard polling on macOS, Linux, and
   Windows, in the interpreter and in native binaries. Audio
   instructions come next. Final proof: a beautiful car
   racing game as a Mac desktop app, written in Machina numbers,
   in its own separate GitHub repository, never in this repo,
   sealed, checked, and shipped.

## Iterations: quality gate, not count

Each iteration is one turn of the loop: check the language, write demo
programs, look at the output, adjust again. Iterations are counted
honestly as they happen. Generated demo batches verify authenticity;
they are not counted as design iterations. Bigyan clarified on
2026-12-31: the 100 number was a quality signal, a way to say do not
ship a compiler with errors. It is not a quota. Iterate until the
compiler is error-free by proof. Faster is welcome, batch related
work freely, never ship known errors to hit a number, and never pad
iterations to reach a number.

## End todo

- Research very easy free hosting, like npm for other projects.
  GitHub Releases is one candidate. Users must download easily.
- Very easy installation on Mac, Linux, and Windows. One download,
  no build steps, no dependency chain. Stranger-test the install
  route itself on a fresh machine, timed.
