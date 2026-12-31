# Machina roadmap

The goal, in the founder's words: a programming language in full
numbers such that AI only understands it, fast, memory efficient,
lightweight software, with checking mechanisms like Blood, iterated at
least 100 times through demo programs, ending with a beautiful car
racing game as a Mac desktop app made using Machina. The full
blueprint is in [blueprint.md](blueprint.md).

## Done: version 0.8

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
- Demo programs and a test suite with 100 generated, verified demos
- Human README, agent documentation in Markdown
- Compile-time ownership for strings and arrays: moves, explicit
  clone, borrows, drops, no garbage collector, no reference counting
- Allocation budget and run stats; pack strips dead functions;
  byte-packed checker state; single-allocation strings and arrays

## Next iterations

1. **Richer data, continued.** String slicing and search, sets,
   map values beyond int.
2. **Stronger checking, continued.** Property tests written in
   Machina itself, incremental rechecking of only the functions
   that changed, guard-based refinement on paths.
3. **Graphics and audio.** The reserved effects the racing game
   needs, behind the same declared-effects discipline.
4. **Native compilation.** Compile checked Machina to native code for
   the Mac first. This is where fast, memory efficient, lightweight
   stops being a direction and becomes a measurement: binary size,
   memory use, and speed against Python, Rust, and Blood on the same
   demo programs.
5. **Graphics, audio, and the racing game.** The reserved graphics and
   audio effects get instructions. Final proof: a beautiful car
   racing game as a Mac desktop app, written in Machina numbers,
   sealed, checked, and shipped.

## The 100 iterations

Each iteration is one turn of the loop: check the language, write demo
programs, look at the output, adjust again. Iterations are recorded in
[../ITERATIONS.md](../ITERATIONS.md) as they happen, honestly counted.
Generated demo batches verify authenticity; they are not counted as
design iterations.
