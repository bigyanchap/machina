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
- **Compile-time ownership.** Strings and arrays have exactly one
  owner, proven by the checker before the program runs. No garbage
  collector, no reference counting, no use after move, no leak at
  return, no double free. Cloning is explicit and visible in the
  program.
- **No unsafe, no FFI.** Version 0.3 has no unsafe instruction and no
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
- **Ownership covers strings, arrays, builders, and records.**
  Record nesting is capped at depth 256 so drop and clone recursion
  cannot overflow the stack. When maps or file handles arrive, they
  must enter as owned or linear types under the same checker, or the
  guarantee weakens.
- **The checker is young.** It verifies types, stack shape, definite
  assignment, effects, and call contracts. It does not yet verify
  ownership, refinement ranges, or program logic. A checked program
  can still compute the wrong answer.
- **Granted effects are trusted.** Granting file or network access
  gives the program that access with your privileges. The grant is
  the decision; make it deliberately.
- **No audit.** Machina has not been independently audited. The test
  suite includes fuzz mutations and an AddressSanitizer and
  UndefinedBehaviorSanitizer build (`make test-asan`), which is a
  floor, not a proof.

## Reporting

Report vulnerabilities privately to the repository owner through
GitHub security advisories, not in a public issue. Include the
smallest program that shows the problem and what an attacker could
do with it.
