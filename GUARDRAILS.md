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
  are a NOTE, never a silent difference. emit-bin encodings are
  checked against clang's assembler word by word in the test
  suite, and every Mac signature page hash is recomputed and
  checked; until the binary runs on ARM64 and on a Mac and
  matches interpreter output, parity is a target with partial
  proof, not a claim.
- **Stranger test.** A fresh agent, given only the guide and the
  dictionary, writes a working sealed program. Iteration 9 passed
  on the first attempt: sum of squares, printed 385. Its
  confusion list fixed the docs, which is the point.
- **Release gate.** No version ships unless the full test suite,
  the demo programs, and verify on every example pass together.

## The goal is not done until it is met

An agent working on Machina keeps going until the whole goal is
met, not until one task feels finished. The goal, from Bigyan's
blueprint: a numeric language only AI understands, fast, memory
efficient, lightweight, checking like Blood, working on Mac,
Linux, and Windows, iterated at least 100 times with demo
programs proving each step, ending with a beautiful car racing
game built in Machina on a MacBook. The racing game lives in
its own separate GitHub repository, never in this repo.
Bigyan creates that repository himself; agents build the game
using Machina, the language, and upload it into that repository.
Agents never create the repository for him. This repo is
the language only.

- One iteration done is not the goal done. Record it, then take
  the next one.
- Verify PASS on one program is not the goal done. It is one
  gate inside the loop.
- Stop only when the goal is met, when Bigyan says stop, or when
  a real blocker needs his decision. Name the blocker plainly.
  Never stop silently, and never call partial work complete.
- This rule lives here and in AGENTS.md, not in the language.
  A programming language cannot make an agent persistent. The
  rulebook the agent reads before working can.

## What the guardrails do not claim

- The seal is integrity, not author authenticity. Anyone can
  reseal. Signing is roadmap work.
- Contracts trap; they are not proofs for unknown values.
- The native binary has no instruction budget and no effect
  grants. The interpreter stays the safe default for untrusted
  programs.
- Windows native is planned, not built. Asking for it is refused
  by name until it exists. The Mac signature is ad-hoc only: no
  identity, not Developer ID, not notarization.
