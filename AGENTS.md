# For AI agents working on Machina

Machina is a programming language in full numbers, understood and
maintained by AI. It is not for humans to write code, but for machines.

Before writing or changing any Machina program, read:

1. [docs/AGENT-GUIDE.md](docs/AGENT-GUIDE.md): how to write, seal,
   check, and run Machina programs.
2. [docs/language.md](docs/language.md): the fixed dictionary of every
   number in the language.
3. [docs/checker.md](docs/checker.md): what the checker verifies and
   what each error code means.
4. [docs/DETAILED-DOCUMENTATION.md](docs/DETAILED-DOCUMENTATION.md):
   the complete manual, book, and dictionary. Update it every
   iteration. Its opcode dictionary must stay complete against the
   opcode table in the source; check programmatically that every
   opcode appears, and name every new example in it.

Rules that never change:

- Machina source files contain digits and whitespace only. No letters,
  no comments, no symbols.
- The README stays human readable. Everything an agent needs to learn
  the language lives in Markdown docs.
- The README opening is the maintainer's own wording and stays
  exactly as written: the tagline "A programming language by AI,
  for AI." and the heading "Nevertheless, Humans can make it!
  Backwards! : `explain`". Never reword, retitle, or overwrite
  them. Sync from the maintainer's commits before any job.
- Every program is sealed with `machina seal` after any change, and
  verified with `machina check` before it is run or shared.
- Iterate: check the language, write demo programs, look at the output,
  adjust again. Record each iteration in the maintainer private log,
  never in this repository. The iteration log is private. Do not
  create or push ITERATIONS.md here.
- Keep going until the whole goal is met: Mac, Linux, and
  Windows, ending with the racing
  game built in Machina, in its own separate GitHub
  repository that Bigyan creates himself, never in this
  repo. One iteration or one verify PASS is
  not done. Stop only at the goal, at Bigyan's word, or at a
  named blocker that needs his decision. See GUARDRAILS.md.
  Quality gate, not count: iterate until the compiler is
  error-free by proof. The 100 number was a quality signal,
  not a quota. Faster is welcome, batch related work freely,
  never ship known errors to hit a number, and never pad
  iterations to reach a number. Count iterations honestly.
- No version numbers for the tool. This is building, not releases.
  Track progress by iteration count only. The language format number
  inside programs stays, it is part of the sealed format.
