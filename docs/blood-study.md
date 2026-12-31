# Studying Blood: how it is made, and how Machina goes lighter

Studied 2026-12-31 from Blood's own repository (anomalyco/blood):
README, AGENTS.md, the ownership and effects guides, the ownership
specification, architecture invariants, compiler workflow, runtime
defaults, performance guide, WebAssembly benchmark, and security
policy. Blood is early pre-alpha, self-hosting, and changing fast, so
this study records mechanisms, not version trivia.

## How Blood is made

**One goal drives everything.** Blood's own agent instructions state
it plainly: seconds from edit to complete verdict, meaning types,
ownership, and the tests an edit reaches, through Blood only. Every
mechanism below serves that verdict loop for coding agents.

**Self-hosting compiler, native output.** The compiler is written in
Blood itself, millions of lines with the standard library, and
compiles to native code and WebAssembly through LLVM and Clang. It is
batteries included: native UI, SQL, HTTP, and more live in the same
repository as the compiler.

**Incremental checking through a store.** Checking is built on pure,
tracked queries over a content-addressed store. Results are keyed by
full 256-bit digests with length-framed, variant-tagged fields, never
truncated, never raw concatenation. `blood check` reuses earlier
results and `blood test` skips tests whose results cannot have
changed; their reported figure is about 0.2 seconds to recheck a
one-line change in their own 3.6 million lines. The cache is real
infrastructure: it lives outside the project and auto-prunes once it
passes 10 GiB.

**Ownership without lifetimes.** One writer or many readers, like
Rust, but nobody writes a lifetime. The checker deduces where each
view came from (its origins) and ends each loan at the holder's last
use. Parameters declare access: read borrow, `mut` exclusive borrow,
`move` takes ownership. There is no garbage collector and no hidden
reference counting; copies are explicit with `.clone()`. Strings of
up to 23 bytes are stored inline with no allocation. Linear types
must be consumed exactly once, which covers file descriptors and
tasks. Their security policy is honest that the ownership checker
still accepts some unsafe programs in pre-alpha.

**Effects and failures in the signature.** A function lists the
services it needs and the errors it can raise. Tests and roots supply
implementations with `provide`, so a test swaps the real file system
for an in-memory one with no mock framework. Service calls resolve at
compile time. Downloaded packages get no host service and no unsafe
code unless explicitly granted; native code, once granted, is fully
trusted and is not a sandbox.

**Verification built in.** Property-based testing generates inputs and
shrinks failures to small examples. A verify library model-checks
every reachable state of a finite model. Refinement types carry a
range rule, such as a month from 1 to 12, checked by the compiler.
Contracts exist but are runtime checks, and Blood says so plainly:
they are not proofs.

**Agent-first tooling.** Syntax, formatting, and diagnostics changes
are tested on agent evaluations. The repository ships an agent skill
and an offline guide inside the binary. Diagnostics carry stable
codes. The benchmark discipline is strict: identical workloads,
pinned answers, interleaved timing, sizes reported for the exact
bytes that ran. Their WebAssembly benchmark module is 25 to 27
percent smaller than the Rust version after gzip, on six workloads,
with the limits of that comparison stated.

**Security posture.** Unsafe operations are gated to the standard
library, the compiler, and local packages that declare FFI.
Cryptography and TLS are unaudited and labeled as such. Hash maps for
untrusted keys use a separate secure map. Vulnerabilities are
reported privately. The scope includes compiler crashes on untrusted
source, which is the right bar for a tool agents feed code into.

## What Machina adopts

- The verdict loop: check everything before run, with stable error
  codes an agent can act on.
- Declared effects, and the grant model: a program declares what it
  touches, the person running it grants what is allowed. Machina
  grants console, clock, and random by default; file, graphics,
  network, and audio need an explicit grant.
- Ownership as the memory model, in Machina's simpler shape: owned
  strings and arrays, explicit clone, linear resources later. This
  replaced reference counting in iteration 3.
- Small-string storage and headerless values when the native backend
  lands.
- Property tests and model checking as language-level verification,
  after the core data types exist.
- Benchmark honesty: same workload, pinned answer, exact bytes,
  limits stated.
- The security bar: crashes on untrusted source are vulnerabilities,
  fuzzing is part of the test suite, and limits are stated plainly.

## What Machina refuses

- **Batteries included.** Blood carries a huge standard library and
  package set in one repository. Machina keeps the core tiny and
  makes every library opt-in, reached only if the entry function can
  reach it. Unused code costs zero bytes.
- **A human syntax surface.** Blood still parses names, keywords,
  generics, traits, closures, and formatting variants, then tests
  that surface on agents. Machina has no surface to test: one fixed
  dictionary of numbers, one way to write each instruction.
- **Cache infrastructure as a starting cost.** Blood's store is
  excellent and heavy. Machina programs are flat number streams, so
  hashing a function for incremental checking is hashing its numbers.
  The same mechanism costs almost nothing here.
- **LLVM as the first backend.** Blood needs Clang and LLVM. Machina
  starts with a small interpreter and will emit native code through
  the C compiler already on the machine, then direct code generation
  if measurements demand it.

## Where numbers genuinely help, and where they do not

Honest accounting, because the goal is lighter and more memory
efficient than Blood, and that claim must be measured, not asserted.

Numbers help:

- **No front end.** No lexer for names and keywords, no parser
  ambiguity, no name resolution, no interning, no abstract syntax
  tree allocation. The checker works directly on the flat number
  stream, which is already close to bytecode.
- **Identity is free.** Functions are numbers. A function's contract
  and body hash directly from its numbers, so incremental checking
  and dead-code elimination are simple graph walks.
- **Packed distribution.** The same numbers, varint packed, are about
  2.4 times smaller than the decimal text in our examples, and the
  checker verifies the packed form exactly as it verifies the text.
- **A tiny toolchain.** The whole Machina tool, checker and virtual
  machine and SHA-256 seal included, is one C file and a roughly
  50 KB binary. Blood's compiler and cache are measured in millions
  of lines and gigabytes.

Numbers do not help:

- **Decimal text is not small.** An opcode costs three or four
  characters in source, and a string costs two to four characters per
  character. Source size is a readability-for-agents choice, not a
  size win. The packed form is the size win.
- **Agent token cost is real.** Long digit streams cost an agent
  tokens to read and write. The dictionary is small and fixed, which
  helps, but this must be measured against Blood syntax on the same
  programs, not assumed.
- **Safety is not automatic.** Numbers remove syntax errors, not
  logic errors, memory errors, or security holes. The checker,
  ownership, effect grants, resource limits, and fuzzing carry that
  weight, exactly as in Blood.

## Lightness budget

Targets Machina holds itself to, measured each iteration:

- Toolchain binary stays in tens of kilobytes until the native
  backend, and the reason for every growth is recorded.
- Checking memory scales with actual stack depth and slot count, not
  with worst-case constants. Iteration 2 cut checking a
  50001-instruction program from about 207 MB and 0.27 seconds to
  about 12.5 MB and 0.024 seconds on the build machine.
- A program's packed size, peak memory, and run time are reported
  beside Python, Rust, and Blood on the same demo programs before
  any "lighter" claim is made in public.
- No garbage collector, no hidden reference counting in the final
  memory model, no allocation for small strings.
- Standard library code ships only when reached from the entry
  function.

## Revisit, iteration 3: performance and defaults

Blood's performance guide and runtime defaults were revisited before
the ownership iteration, and four mechanisms were applied in numeric
form:

- **Measure first, interleaved.** Old and new binaries were run in
  alternating pairs on the same programs. Run speed was unchanged
  within noise, which is the point: ownership is proven at check
  time and costs nothing at run time. Checking a
  50001-instruction, 200-slot program went from about 64 ms and
  58 MB to about 29 ms and 19 MB, because checker state is now
  byte-packed: one byte per stack entry, one byte per local slot.
- **Budgets.** Blood caps steps, allocations, and copies. Machina
  already capped steps; it now caps heap allocations too
  (`--max-allocs`, error R011), and `--stats` reports steps,
  allocations, and bytes, a small numeric echo of Blood's profiler.
- **Replace scans with a map.** Function lookup by numeric id is now
  a hash probe instead of a linear scan. Identity being numeric
  makes the map tiny.
- **One allocation per value.** Strings and arrays store header and
  payload in a single allocation, one malloc and one free, in the
  spirit of Blood's small values. Small-string inline storage
  remains future work.
- **Dead code costs zero.** Packing strips functions unreachable
  from the entry over the numeric call graph and reseals exactly
  what ships.

Not adopted yet: Blood's per-thread free lists and slabs, profile
guided optimization, and CPU targeting. Those belong to the native
backend iteration, measured then, not guessed now.

## Revisit, iteration 4: language and text

Blood's language reference was revisited for richer data. Three
mechanisms were applied in numeric form:

- **Build text in place.** Blood builds a `str` with push and
  push_i64 and has no `+` on strings; its Bytes buffer is the
  growable hot-loop form. Machina gained a builder type with reused
  capacity (610-614) beside an explicit concat (607). Measured:
  building 10000 characters took the builder 1 allocation and about
  1.8 ms; concat in a loop took 20001 allocations, about 50 MB
  copied, and about 3.6 ms.
- **Structs with declared fields.** A Blood struct declares fields
  once; copy versus affine is declared once per type. Machina
  shapes are declared once in the sealed program (3001), fields are
  numbers, and a record is affine: move it, clone it explicitly, or
  split it to take owned fields out.
- **No hidden copies.** Blood borrows views and clones explicitly.
  Machina record reads borrow and copy only copy fields; taking an
  owned field out requires splitting the record, so the move is
  visible in the numbers.

## Revisit, iteration 5: services and failures

Blood's services and failures sections were revisited for input and
files. Three mechanisms were applied in numeric form:

- **Narrowest capability.** Blood functions name services in needs,
  provide supplies the layer, and the guidance is to prefer the
  narrowest service a function actually uses. Machina effects are
  already declared per function; the runner grant now also narrows
  files to one directory subtree, so granting effect 16 is not
  granting the filesystem.
- **Failures are values.** Blood declares failures in a fails row
  and propagates them explicitly. Machina host operations return an
  ok bool beside the value, so end of input, an unparsable int, and
  a refused path are handled in the program, not crashes.
- **Linear resources.** Blood linear types are consumed exactly
  once, file descriptors named as the example. A Machina file is
  linear: closed exactly once, never copied, cloned, or discarded,
  including inside a record.

## Revisit, iteration 6: collections

Blood's collections and its security guidance were revisited for
maps and richer arrays:

- **Replace scans with a map.** Blood's perf guidance says replace
  loop scans with Map or Set. Machina gained a string-to-int map
  (630-634), open addressing, power-of-two capacity, growth at 70
  percent load. Measured at 1000 keys, same answer both ways: map
  insert and lookup about 2.3 ms, array scan about 85 ms.
- **Secure hash for untrusted keys.** Blood warns hash maps need a
  secure variant for untrusted keys. Machina map hashing is keyed
  with a per-process seed, so collisions cannot be precomputed.
  Iteration order is not exposed, so program output stays
  deterministic.
- **Growable buffers.** Blood Vec wraps a growable buffer with
  capacity beside length. Machina arrays and float arrays now carry
  capacity and double on push (615-617, 640-645).

## Revisit, iteration 7: refinement and contracts

Blood's refinement and contract rules were revisited:

- **Refinement traps at the constructor, literals are proven.**
  Blood's where clause traps when broken, and the checker proves
  the rule for a literal or a guarded value. Machina REFINE_RANGE
  (813) traps outside its range, and the checker rejects a known
  value outside the range before the program runs.
- **Contracts blame.** Blood requires traps blaming the caller,
  ensures traps blaming the callee, and neither is a general proof
  system. Machina REQUIRE (811) and ENSURE (812) carry the same
  blame in their trap messages, beside ASSERT (810).
- **Known values feed the checker.** The checker now tracks known
  constants through arithmetic, comparisons, logic, locals, and
  path merges. A constant survives a merge only if both paths
  agree. Division by a literal zero and a provably false contract
  are check errors, not run-time surprises.

## Revisit, iteration 8: native code without C

Blood compiles to native code through LLVM. Machina first reached
for the simpler path, emitting C, and Bigyan challenged it on
security grounds: is C not a flaw? The honest answer shaped the
iteration. C moves trust into a compiler and its undefined
behavior. So Machina bypasses C altogether: checked numbers become
ARM64 assembly directly, every instruction chosen by the emitter,
traps explicit. The assembler and linker only translate. Writing
the Mach-O binary ourselves, dropping even the assembler, is a
later iteration; Apple Silicon code signing is part of that work.
The toolchain itself is still C today; self-hosting is the
long-term answer.

## Revisit, iteration 10: numeric machine code

Blood trusts LLVM and Clang to turn its checked program into
native code. Machina now trusts less: emit-bin computes every
ARM64 instruction word itself and writes the ELF executable
itself, no assembler, no linker. The lesson taken from Blood is
not the toolchain, it is the verdict discipline: every encoding
the emitter produces is checked against clang's assembler in the
test suite, so trust in our own encoder is measured, not assumed.
That check caught real bugs (pair load/store offsets, a swapped
multiply-subtract operand, a shift overflow in the ELF writer).
Native run on ARM64 is still unverified; encoding proof is not
run proof.

## Revisit, iteration 11: signing without the platform tool

Blood's native path trusts the platform toolchain end to end.
Machina now writes even the Mac code signature itself: an ad-hoc
CodeDirectory of SHA-256 page hashes, no codesign tool, because
Apple Silicon will not run an unsigned binary. The lesson is the
same as iteration 10: trust less, verify more. The test suite
parses the Mach-O, walks the load commands, and recomputes every
page hash from the file bytes. Honest limit: ad-hoc is not
Developer ID and not notarization, and the binary has not run on
a Mac yet.
