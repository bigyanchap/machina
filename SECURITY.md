# Machina security

Machina programs are written by AI agents and may come from anywhere.
Treat every Machina file as untrusted input until it is checked, and
treat the checker itself as attack surface. A crash on untrusted
source is a security bug, not a cosmetic bug.

## What Machina protects

- **Integrity seal.** Every program carries a SHA-256 digest of its
  body in its header, written by `machina seal`. Change any number
  and the checker refuses the program. Sealing refuses any program
  the checker rejects, so a sealed program is a checked program.
- **Declared effects, explicit grants.** A function declares what it
  touches: console, input, clock, random, file, graphics, network,
  audio. The checker enforces the declaration through every call. A
  run grants console, clock, and random by default. Stronger effects
  run only with an explicit `--allow-effects` grant from the person
  running the program.
- **Native code bypasses C.** emit-asm turns checked numbers into
  ARM64 assembly directly. No C semantics and no undefined behavior
  enter the program; overflow, division, contract, and refinement
  traps are explicit instructions, and unsupported operations are
  refused by name. The assembler and linker only translate the
  chosen instructions. Honest limits: the native binary has no
  instruction budget and no effect grants, deep recursion uses the
  machine stack, and an emitter bug could corrupt memory where the
  interpreter would trap cleanly. The interpreter stays the safe
  default for untrusted programs; native is opt-in for trusted
  ones. The toolchain itself is still written in C today.
- **emit-bin trusts only our own encoder.** No assembler and no
  linker touch the output: Machina computes every ARM64
  instruction word and writes the executable file itself, ELF for
  Linux and Mach-O for the Mac. Trust moves into our encoder and
  file writers, so the test suite checks every instruction form
  it emits against clang's assembler, word for word, and decodes
  branch and address targets in the emitted binary. That check
  caught real encoding bugs before they shipped. Honest limit:
  the binary has not run on ARM64 or on a Mac yet, so encoding
  proof is not run proof. The interpreter stays the safe default
  for untrusted programs.
- **The Mac signature is ad-hoc, and Machina writes it.** Apple
  Silicon refuses to run an unsigned binary, so emit-bin for
  macos-arm64 embeds a code signature superblob with a
  CodeDirectory of SHA-256 page hashes, computed by Machina with
  no codesign tool. Ad-hoc means no identity: it proves the pages
  are the pages that were signed, nothing about who signed them.
  It is not Developer ID signing and not notarization. A binary
  downloaded from the internet can still carry a quarantine flag,
  and Gatekeeper can still refuse it; a binary you build locally
  does not get that flag. Do not treat the ad-hoc signature as
  trust in the program.
- **Contracts trap, and literals are proven.** ASSERT, REQUIRE, and
  ENSURE trap at run time with blame in the message; REFINE_RANGE
  traps outside its range. The checker tracks known constants
  through arithmetic, comparisons, locals, and path merges, and
  rejects a provably false contract, a literal outside its refined
  range, and division by a literal zero before the program runs.
  Contracts are not proofs for unknown values.
- **Map hashing is keyed.** Map keys hash with a per-process seed,
  so untrusted keys cannot be precomputed to collide and degrade
  lookups. Iteration order is not exposed, so outputs stay
  deterministic.
- **Files are confined.** Granting the file effect reaches only the
  `--allow-dir` subtree, default the current directory. Absolute
  paths, parent components, embedded NULs, and symlink escapes are
  refused; the parent directory and any existing file are resolved
  inside the root before opening. A race between check and open by
  another local process is a known limit. File handles are linear:
  closed exactly once, never copied or discarded, including inside
  a record. Input lines are capped at 1 MiB and invalid UTF-8 is
  sanitized, never echoed raw.
- **Compile-time ownership.** Owned values have exactly one
  owner, proven by the checker before the program runs. No garbage
  collector, no reference counting, no use after move, no leak at
  return, no double free. Cloning is explicit and visible in the
  program.
- **No unsafe, no FFI.** Version 0.10 has no unsafe instruction and no
  foreign function interface. There is no way for a Machina program
  to create or dereference a raw pointer.
- **Checked arithmetic.** Integer overflow, division by zero, and
  out-of-bounds array and string access are errors, never silent
  wraps or memory reads.
- **Resource limits.** File size, token count, function count,
  instruction count, stack depth, call depth, array length, an
  instruction budget, and an allocation budget are all bounded. A hostile program stops with
  an error instead of consuming the machine.
- **Strict packed parser.** The packed distribution form rejects
  non-canonical encodings, overlong numbers, truncated data, and
  token floods. Error messages report byte values, never raw bytes,
  so untrusted input cannot inject terminal escapes into logs.
- **Checked allocation.** Memory exhaustion is a clean refusal,
  never a null dereference.

## What Machina does not protect yet

Stated plainly, so nobody over-trusts it:

- **The seal is not a signature.** Anyone can change a program and
  reseal it. The seal proves the numbers that run are the numbers
  that were checked; it does not prove who wrote them. Author
  signing is roadmap work and will use a standard signature scheme,
  not a home-made one.
- **Ownership covers strings, arrays, builders, records, files,
  maps, and float arrays.** Record nesting is capped at depth 256 so drop and clone
  recursion cannot overflow the stack. When maps or network handles
  arrive, they must enter as owned or linear types under the same
  checker, or the guarantee weakens.
- **The checker is young.** It verifies types, stack shape, definite
  assignment, effects, ownership, and call contracts. It does not
  yet verify refinement ranges or program logic. A checked program
  can still compute the wrong answer.
- **Granted effects are trusted within their confinement.**
  Granting file access gives the program read and write inside the
  allow-dir with your privileges. The grant is the decision; make
  it deliberately, and point --allow-dir at a narrow directory.
- **No audit.** Machina has not been independently audited. The test
  suite includes fuzz mutations and an AddressSanitizer and
  UndefinedBehaviorSanitizer build (`make test-asan`), which is a
  floor, not a proof.

## Reporting

Report vulnerabilities privately to the repository owner through
GitHub security advisories, not in a public issue. Include the
smallest program that shows the problem and what an attacker could
do with it.
