# Guardrails for AI agents writing Machina

Machina is written by AI, for machines. There is no human fallback
who can read the numbers and spot the mistake. So the guardrails
are the safety story. This discipline comes from Bigyan's Rangular
framework: rulebook, coded diagnostics, verify gate, fix, parity,
stranger test.

## The loop

1. Read docs/AGENT-GUIDE.md and docs/language.md. They are the
   rulebook. A program written from them alone must work; if it
   does not, the docs failed, not the agent.
2. Write numbers only. Seal with `machina seal`.
3. Run `machina verify <file.machina>`. One gate, one verdict:
   seal and format, checker, effects, native parity readiness.
   Ship only on PASS.
4. On FAIL, fix the named stage. A wrong opcode number is refused
   with the nearest valid number named. Never guess silently.
5. Verify again. Ship only on clean.

## The guardrails

- **Seal.** Every program carries a SHA-256 seal. Change one digit
  and verification fails. Sealing refuses a program the checker
  rejects, so sealed means checked.
- **Checker.** Types, stack shape, definite assignment, ownership,
  linear files, declared effects, contracts, and known constants
  are verified on every path before anything runs. Every refusal
  carries a code, E022 to E302 and R002 to R023.
- **Effects.** A function declares what it may touch. The runner
  grants it. Files stay inside one allowed folder.
- **Ownership.** One owner per value, no reference counting, no
  hidden copies. Leaks and use-after-move are check errors.
- **Parity.** A program that runs in the interpreter must produce
  identical output natively, on Mac, Linux, and Windows. Verify
  reports native readiness by name; interpreter-only operations
  are a NOTE, never a silent difference.
- **Stranger test.** A fresh agent, given only the guide and the
  dictionary, writes a working sealed program. Iteration 9 passed
  on the first attempt: sum of squares, printed 385. Its
  confusion list fixed the docs, which is the point.
- **Release gate.** No version ships unless the full test suite,
  the demo programs, and verify on every example pass together.

## What the guardrails do not claim

- The seal is integrity, not author authenticity. Anyone can
  reseal. Signing is roadmap work.
- Contracts trap; they are not proofs for unknown values.
- The native binary has no instruction budget and no effect
  grants. The interpreter stays the safe default for untrusted
  programs.
- Windows native is planned, not built. Asking for it is refused
  by name until it exists.
