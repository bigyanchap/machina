# Iteration log

Machina is built by iterating: check the language, check the code's
authenticity by writing demo programs, look at the output, adjust
again. At least 100 iterations. Each one is recorded here as it
happens.

## Iteration 1: 2026-12-31, first build

Checked the blueprint and made three design decisions, recorded so
they can be struck and changed:

- Whitespace separates numbers. Source is digits and whitespace only,
  no letters or symbols. One instruction per line is the house style.
- Interpreter first, native compilation later. The checker and the
  dictionary are the language; the virtual machine is only its first
  engine. Fast iteration now, measured speed when the native backend
  lands.
- The racing game target is a beautiful original in the style of a
  classic car racing game, unless a specific game to clone is named.

Built: lexer, parser, checker, stack virtual machine, and the
`check`, `run`, `explain`, and `seal` commands in one C file with no
dependencies. Wrote six demo programs in Machina numbers (hello, fib,
loop, array, types, effects), sealed them, and verified every output.
Wrote the test suite: examples, checker rejections, runtime errors,
checksum tampering, and 100 generated demo programs verified against
known answers. The generated batch is authenticity checking, not 100
design iterations. The design iteration count stands at 1 of 100.

Adjusted during the iteration: sealing refuses any program the
checker rejects, so a sealed program is always a checked program.
Randomness uses a fixed seed in version 1 so demo outputs reproduce
exactly.

Next iteration candidates: string building, float arrays, records,
input effect, refinement types. See docs/roadmap.md.

## Iteration 2: 2026-12-31, study prior art, go lighter, harden security

Studied prior art privately, from its own repository: the verdict loop,
incremental checking over a content-addressed store, ownership
without lifetimes, effects and failures in signatures, built-in
property testing and model checking, agent-tested syntax, and an
honest security policy. Full study kept in private notes, including
where numbers genuinely help Machina be lighter than prior art and where
they do not. Decimal text is not small; the packed form is the size
win. Agent token cost must be measured, not assumed.

Adjusted from the study, with security treated as a first-class
requirement:

- The seal is now SHA-256 over a canonical, length-framed encoding,
  stored as four header numbers. The earlier 64-bit checksum was
  forgeable by collision crafting; that was a vulnerability, fixed
  before first publication while the format could still change.
- Packed distribution form: same numbers, canonical varints, strict
  parser. About 2.4 times smaller than the decimal text.
- Effect grants: a run grants console, clock, and random by default.
  File, graphics, network, and audio need an explicit
  `--allow-effects` grant from the person running the program.
- Resource limits on file size and token count, checked allocation
  everywhere, and error messages that never echo raw untrusted bytes.
- Checker and virtual machine memory now scale with actual stack
  depth. Checking a 50001-instruction program dropped from about
  207 MB and 0.27 seconds to about 12.5 MB and 0.024 seconds.
- Tests grew to 39, including packed tamper cases, effect grant
  refusal, and 300 fuzz mutations that must never crash the tool.
  The suite passes under AddressSanitizer and
  UndefinedBehaviorSanitizer.
- SECURITY.md states what is protected and what is not: the seal is
  not a signature, ownership is not implemented yet, granted effects
  are trusted, and there has been no independent audit.

Toolchain binary is now about 50 KB, up from 42 KB, for SHA-256 and
the packed form. Recorded here per the lightness budget.

## Iteration 3: 2026-12-31, ownership, no reference counting

Prior art was revisited first, as ordered: the performance guide and
runtime defaults this time. Measure first with interleaved old and
new runs, budgets on steps and allocations, replace scans with a
map, avoid hidden clones, small values in one allocation. The
revisit is recorded in private notes.

Ownership landed, and reference counting is gone:

- Strings and arrays are owned types with exactly one owner. Store,
  call, and return move ownership. Loading an owned local moves it
  out and empties the slot. DUP cannot copy an owned value (E210);
  CLONE (108) deep-copies at explicit cost. POP and DROP_LOCAL (404)
  free immediately. Reads borrow: the owner stays on the stack below
  the result. At RETURN or HALT no owned local may still be held
  (E212). Where paths merge, ownership must agree (E213). Use after
  move is E214.
- The checker proves all of it before the program runs, so the
  virtual machine has no garbage collector, no reference counts,
  and no ownership cost at run time. Interleaved old and new runs
  of the loop and fib demos were equal within noise.
- This broke language version 1 semantics, so the language is now
  version 2. The seal now also covers the
  header fields, closing a gap where the version number itself was
  outside the digest.
- Efficiency, measured: checker state is byte-packed, one byte per
  stack entry and one per local slot. Checking a
  50001-instruction, 200-slot program went from about 64 ms and
  58 MB to about 29 ms and 19 MB. Strings and arrays are single
  allocations. Function lookup by numeric id is a hash probe.
  Packing strips dead functions and reseals what ships.
- Budgets and stats: `--max-allocs` caps heap allocations (R011),
  `--stats` reports steps, allocations, and bytes.
- New demo: examples/ownership.machina clones a string, moves an
  array clone into a function, drops the original. Tests grew to
  52, including use-after-move, leak at halt, merge disagreement,
  alloc budget, and dead-function stripping, passing under
  AddressSanitizer and UndefinedBehaviorSanitizer with leak checks.

Toolchain binary is now about 55 KB, up from 50 KB, for ownership,
the function index, budgets, and pack stripping. Recorded here per
the lightness budget.

## Iteration 4: 2026-12-31, richer data, string building and records

The prior art language reference was revisited first: build text in place
with push, no plus on strings, a growable Bytes buffer for hot
loops, structs with fields declared once, copy versus affine
declared once per type.

- String building: STRING_CONCAT (607) consumes both strings,
  STRING_PUSH (608) appends a codepoint, INT_TO_STRING (609), and a
  builder type (6) with BUILDER_NEW, PUSH_STRING, PUSH_INT, PUSH_CP,
  and FINISH (610-614). Builder capacity is reused across pushes and
  finishing turns the same allocation into the string. Measured
  building 10000 characters: builder 1 allocation, about 16 KB,
  about 1.8 ms; concat in a loop 20001 allocations, about 50 MB
  copied, about 3.6 ms, interleaved runs on the build machine.
- Records: shapes declared in the program (3001, field types as
  numbers, record type token 100 + shape id). RECORD_NEW (620)
  moves fields in, RECORD_GET (621) copies copy fields and borrows,
  RECORD_SET (622) replaces and drops the old value, RECORD_SPLIT
  (623) consumes the record and moves every field out. Records are
  owned: clone is deep and explicit, leaks and use after move are
  checker errors, nesting is capped at depth 256 so drop and clone
  recursion cannot overflow the stack. Packing strips dead shapes
  as well as dead functions.
- The header gained a shape count, so the language is version 3.
  Checker local state widened to two bytes per slot
  to carry record type codes.
- New demo: examples/records.machina builds a name with a builder,
  stores it in a record, reads a field, splits the record. Tests
  grew to 64, passing under AddressSanitizer and
  UndefinedBehaviorSanitizer.

Toolchain binary is now about 67 KB, up from 55 KB, for shapes,
builder, and records. Recorded here per the lightness budget.

## Iteration 5: 2026-12-31, input and files behind effect grants

Prior art services and failures sections were revisited first:
narrowest capability, failures declared and propagated as values,
linear types consumed exactly once with file descriptors as the
example.

- Input: READ_LINE (708) and READ_INT (709) return the value and an
  ok bool. Lines are capped at 1 MiB, invalid UTF-8 is sanitized to
  the replacement character, never echoed raw.
- Files: a linear file type (7). FILE_OPEN (710) takes a path and
  mode (0 read, 1 write, 2 append) and returns the file and an ok
  bool; FILE_READ_LINE (711), FILE_WRITE_STRING (712), FILE_CLOSE
  (713) consumes the file exactly once. The checker forbids POP,
  CLONE, and record-set over a file, including a file inside a
  record, and a held file at halt is a leak error.
- Confinement: granting the file effect reaches only the
  --allow-dir subtree, default the current directory. Absolute
  paths, parent components, embedded NULs, and symlink escapes are
  refused, verified by test including a symlink pointing outside.
  The check-then-open race with another local process is recorded
  as a known limit in SECURITY.md.
- Input and file effects are not granted by default: a run needs
  --allow-effects with bits 2 and 16, on top of the function
  declaring them. New demos: examples/echo.machina and
  examples/files.machina. Tests grew to 74, passing under
  AddressSanitizer and UndefinedBehaviorSanitizer. Language stays
  version 3; the new numbers are additions.

Toolchain binary is now about 71 KB, up from 67 KB. Recorded here
per the lightness budget.

## Iteration 6: 2026-12-31, maps and richer arrays

Prior art collections and security guidance were revisited first:
replace scans with a map, secure hashing for untrusted keys,
growable buffers with capacity beside length. Recorded in
private notes.

- Map type (8): string keys to int values, MAP_NEW, PUT, GET,
  REMOVE, LEN (630-634). Open addressing, power-of-two capacity,
  tombstones, growth at 70 percent load, owned key copies, explicit
  deep clone. Hashing is keyed with a per-process seed so untrusted
  keys cannot be precomputed to collide; iteration order is not
  exposed, so output stays deterministic. Measured at 1000 keys,
  same answer both ways: map insert plus lookup about 2.3 ms,
  array scan about 85 ms, interleaved runs.
- Arrays grow: ARRAY_PUSH (615) doubles capacity, ARRAY_POP (616)
  returns value and ok bool, ARRAY_SORT (617) sorts in place.
- Float arrays (type 9, operations 640-645): new, get, set, len,
  push, pop, same borrow and ownership discipline.
- New demo: examples/maps.machina. Tests grew to 80, passing under
  AddressSanitizer and UndefinedBehaviorSanitizer. Language stays
  version 3.

Toolchain binary is now about 96 KB, up from 71 KB. The jump is
recorded here per the lightness budget; a size pass is owed before
native compilation claims are made.

## Iteration 7: 2026-12-31, stronger checking, refinement and contracts

Prior art refinement and contract rules were revisited first: where
traps at the constructor while the checker proves literals,
requires blames the caller, ensures blames the callee, contracts
are not a general proof system.

- Contracts: ASSERT (810), REQUIRE (811), ENSURE (812) take a bool
  and trap with blame in the message. REFINE_RANGE (813) refines an
  int to a range and traps outside it; CHECK_RANGE (814) answers a
  bool instead.
- The checker tracks known constants through arithmetic,
  comparisons, logic, dup, swap, locals, and path merges. A
  constant survives a merge only if both paths agree. A literal or
  folded value outside its refined range, a provably false
  contract, and division by a literal zero are now check errors
  (E251-E253), proven before the program runs. Unknown values still
  trap at run time; contracts are not proofs.
- The constant tracking caught a real bug during development: an
  uninitialized checker state field segfaulted at -O2 while the
  sanitizer build passed. The test suite caught it, the field is
  initialized, and both builds pass.
- New demo: examples/contracts.machina. Tests grew to 89, passing
  under AddressSanitizer and UndefinedBehaviorSanitizer. Language
  stays version 3. Binary about 92 KB.

## Iteration 8: 2026-12-31, native ARM64 bypassing C

This iteration first reached for C emission, the simplest native
path. Bigyan challenged it: C programming, is that not a security
flaw? He was right to ask. C moves trust into a compiler and its
undefined behavior. At his direction the C emitter was dropped
before any push, and Machina now bypasses C altogether.

- emit-asm turns a sealed, checked program into ARM64 assembly for
  macOS on Apple Silicon. Numbers straight to machine numbers.
  Every instruction is chosen by the emitter; overflow, division,
  contract, and refinement traps are explicit. Unsupported
  operations are refused by name (E300); the interpreter runs
  those. Build on a Mac with clang -o program file.s, where clang
  acts only as assembler and linker.
- Supported subset: ints, floats, bools, string literals, calls,
  jumps, locals, contracts, refinement. Heap types, input, files,
  and float printing are not yet supported.
- Verified here: hello, fib, loop, and contracts emit assembly
  that assembles cleanly for arm64-apple-darwin. Running the
  native binary needs Bigyan's Mac; that verdict is pending and
  is not claimed. Tests grew to 92, passing under
  AddressSanitizer and UndefinedBehaviorSanitizer.
- Honest limits, recorded in SECURITY.md: no instruction budget
  or effect grants in the native binary, deep recursion uses the
  machine stack, an emitter bug could corrupt memory where the
  interpreter traps cleanly. Interpreter stays the safe default
  for untrusted programs. Toolchain itself is still C today;
  self-hosting is the long-term answer. Language stays version 3. Binary about 108 KB.

Cross-platform note, same day: Bigyan clarified Machina must work
on Mac, Linux, and Windows, not only Mac; Mac examples are only
because he develops there today. The interpreter already runs on
all three. Native targets now include linux-arm64 beside
macos-arm64, both assembling cleanly here. Windows x64 and Linux
x64 native targets are planned work, refused by name until built.

## Iteration 9: 2026-12-31, Rangular guardrails

Bigyan asked whether his Rangular framework guardrails could
inspire Machina, or whether that is superfluous since Machina is
not a framework. Answer: the discipline transfers, the framework
parts do not. Machina's author is always an AI, so guardrails are
the safety story.

- machina verify: one gate, one verdict, like rangular verify.
  Stages: seal and format, checker, effects, native parity
  readiness. Ship only on PASS. Interpreter-only operations and
  stronger effects are named NOTEs, never silent differences.
- A wrong opcode number is refused with the nearest valid number
  named, like rangular fix, but never applied silently.
- Stranger-agent test: a fresh agent read only AGENT-GUIDE.md and
  language.md, wrote a sum-of-squares loop, sealed, checked, and
  ran it. Output 385, first attempt, no failures. Its confusion
  list fixed real doc faults: seal position in the dictionary
  table, no loop example, no jump-if-true unstated, HALT versus
  RETURN implied. The stranger program is now
  examples/squares.machina and the guide's loop example.
- GUARDRAILS.md records the loop and the honest limits.
- Tests grew to 98, passing under AddressSanitizer and
  UndefinedBehaviorSanitizer. Language stays
  version 3.

## Iteration 10: 2026-12-31, direct numeric machine code

Bigyan chose: no assembly letters. emit-bin computes every ARM64
instruction word itself and writes a complete ELF64 AArch64
executable itself. No assembler, no linker, no letters anywhere
in the output path. Same core subset as emit-asm, same E300
refusal by name; value stack in the frame, checked arithmetic
with explicit traps, print helpers and Linux syscalls as numeric
instructions, branch, call, and ADR fixups computed numerically.

Honest staging: ELF for linux-arm64 first. macos-arm64 needs
Mach-O plus Apple code signing and is refused E302 until built;
windows-x64 PE comes later. Native run is NOT verified: no
qemu-aarch64 here and no ARM64 machine at hand. Encoding proof is
not run proof.

Verification is the point of this iteration:

- Tests emit hello, fib, loop, contracts, and squares, parse the
  ELF header and program header (magic, AArch64 machine 183,
  entry inside the load segment), decode the entry branch-link
  to its prologue, and decode an ADR to the greeting bytes.
- A coverage program exercises the remaining encoder forms.
  Every instruction form emitted is assembled by clang for
  aarch64-linux-gnu and must appear word for word in an emitted
  binary. Branch and ADR forms carry offsets, so those are
  verified by decoding targets instead.
- The clang comparison caught real bugs before shipping: pair
  load/store immediate scaling, a swapped multiply-subtract
  operand in print-int and modulo, and UBSan caught a shift
  overflow in the ELF header writer.
- ELF sizes: hello 833 bytes, fib 1182, loop 1030, contracts
  1062, squares 1086.
- Tests grew to 109, passing under AddressSanitizer and
  UndefinedBehaviorSanitizer. Language stays
  version 3.

## Iteration 11: 2026-12-31, Mach-O for the Mac, signed by Machina

emit-bin --target macos-arm64 writes a complete Mach-O 64 ARM64
executable itself: mach header, __TEXT segment with a __text
section holding code and data, __LINKEDIT holding only the
signature, LC_LOAD_DYLINKER, LC_UUID derived from the code bytes,
LC_BUILD_VERSION (macOS 11 minimum, the first Apple Silicon
release), LC_MAIN entry, LC_CODE_SIGNATURE. No assembler, no
linker, no codesign tool, no imported libraries: the program
talks to the kernel with syscalls (number in x16, svc #0x80),
parameterized against the Linux form (x8, svc #0) in one helper.
Entry exits by syscall with the entry return as exit code on both
systems, matching the interpreter; HALT exits 0.

Apple Silicon will not run an unsigned binary, so Machina writes
the ad-hoc signature itself: an embedded signature superblob with
one CodeDirectory (version 0x20400, CS_ADHOC flag, identifier
machina, no CMS blob), SHA-256 hashes of every 16384 byte page
before the signature. 16384 is the Apple Silicon page size, so
hash pages match mapped pages. codeLimit is the signature offset;
execSegLimit covers __TEXT with the main-binary flag. Ad-hoc is
not Developer ID and not notarization, and Gatekeeper quarantine
on downloaded files is a separate matter; both stated plainly in
SECURITY.md.

Verification:

- Tests emit hello, fib, loop, contracts, and squares for
  macos-arm64, parse the header (magic, ARM64 CPU, execute
  filetype), walk all seven load commands, check __TEXT and
  __text geometry, LC_MAIN entry inside __text, __LINKEDIT and
  LC_CODE_SIGNATURE agreement, superblob and CodeDirectory
  fields, identifier, ad-hoc flag, codeLimit, and recompute
  every page hash from the file bytes.
- The macOS syscall instruction forms are assembled by clang for
  arm64-apple-darwin and must appear word for word in an emitted
  binary, same discipline as the Linux forms.
- Mach-O sizes: 16540 bytes for each of the five demos. The size
  is one 16384 byte __TEXT page plus a 156 byte signature; the
  page is the cost of the format, stated plainly.
- Honest limit: the binary has NOT run on a Mac here. Run
  verdict pending Bigyan's MacBook; exact steps and expected
  outputs are in docs/AGENT-GUIDE.md. Structure proof and hash
  proof are not run proof.
- Tests grew to 115, passing under AddressSanitizer and
  UndefinedBehaviorSanitizer. Language stays
  version 3.

## Iteration 12: 2026-12-31, human-readable explain, prominent

Bigyan's words: "I want the explaination to be more readable. And I
want you to put explanation feature in prominent place where the eye
of seasoned developer falls immediately."

Explain was disassembly: PUSH_INT, CALL, effects 17. A programmer
could read it; a human could not get the sense of it, and a seasoned
developer had to decode a mask to learn what a program may touch.
That is a trust problem at the center of a language only AI reads.

Now `machina explain <file>` leads with a plain summary, then
readable pseudocode:

- Summary first: seal matches, checker passed, entry point and
  return, reachable size, what the program can do and cannot do as
  plain bullet lists (effects always in words, never a bare mask),
  file and input grant notes, visible text inside the program,
  contracts present, ownership proved by the checker.
- Pseudocode second: stack instructions folded into expressions by
  fixed rules from the dictionary, deterministic, never written by
  a model, so it cannot flatter or invent. Locals are arg0, local0,
  temp1. Plain if and while shapes are recognized; anything else
  shows labeled steps and go-to lines exactly as written, with no
  structure claimed that is not there. Borrowed owners, ignored
  ok flags, clones, drops, and contracts are said in words.
  Fib reads as: if arg0 < 2, return arg0; return
  function2(arg0 - 1) + function2(arg0 - 2). Files reads as open,
  write, close, open, print line, close, with the allowed-folder
  limit in the summary and the network in the cannot list.
- The old opcode disassembly stays as `machina explain --raw`.
- Explain refuses any program the checker refuses, broken seal
  included. A summary of an unchecked program would mislead.
- README puts explain at the top, right after the opening lines,
  before the numeric example: numbers in, plain words out, with a
  real captured excerpt. AGENT-GUIDE and GUARDRAILS now say agents
  must show explain output when handing a program to a human, and
  must not replace it with their own summary. SECURITY.md states
  the limit plainly: explain shows what the numbers do, not
  whether the program is wise, correct, or wanted.

Verification:

- Tests: fib summary and pseudocode with no opcode names and no
  bare mask, files in words with no network, loop as while,
  contracts in words, raw keeps PUSH_INT, all 13 examples explain
  cleanly with no unknown values, tampered program explain refused
  with E100 and no summary printed.
- Writing the renderer caught a real reading bug before shipping:
  CLONE keeps the original below the copy, and the first renderer
  popped it, producing unknown values in the ownership demo. The
  all-examples test now guards that.
- Tests grew to 122, passing under AddressSanitizer and
  UndefinedBehaviorSanitizer. Language stays
  version 3. Not pushed; Bigyan judges readability himself first.

## Iteration 13: 2026-12-31, Windows PE numeric binary

The third operating system. `machina emit-bin --target
windows-x64` writes a complete PE32+ x86-64 executable itself.
No assembler, no linker. Language stays format 3.

- A second numeric encoder: x86-64 this time, same core subset
  as the ARM64 emitter, same E300 refusal by name. Checked
  integer arithmetic traps on overflow (add, sub, imul set the
  overflow flag; division checks zero and INT64_MIN / -1),
  float arithmetic and comparison through SSE2 with NaN masked
  to match the interpreter, contracts and refinement trap with
  blame, print helpers for int, bool, string, and newline.
  Value stack frame mirrors ARM64: rbx stack base, r12 count,
  r13 locals, all callee-saved in the Windows ABI. Machina
  functions use their own register convention between
  themselves; only kernel32 calls follow the Windows ABI, and
  those happen inside helpers that rebuild alignment from rbp
  and reserve the 32 byte shadow space.
- Windows has no stable raw syscall surface for console
  output, so the honest route is imports: a hand-written PE
  import directory, lookup and address tables, and hint/name
  entries for exactly three kernel32 functions, GetStdHandle,
  WriteFile, and ExitProcess. That is the whole surface. Trust
  in kernel32 is stated in SECURITY.md.
- PE32+ headers written byte by byte: DOS stub, PE signature,
  COFF header, optional header, .text, .rdata, and .reloc
  sections, console subsystem, DYNAMIC_BASE and NX_COMPAT set.
  Every address in the code is RIP-relative, so the image
  needs no relocation fixups and loads at any base under ASLR;
  the .reloc block carries one ABSOLUTE padding entry and zero
  fixups, which is what makes DYNAMIC_BASE honest.
- Sizes: hello 2048 bytes, fib, loop, contracts, and squares
  2560 bytes each. Most of it is PE section padding at 512
  byte file alignment; the code itself is under a kilobyte.
  The format tax is stated, not hidden.
- One known numeric difference: converting an out-of-range
  float to int gives the x86 indefinite value on Windows,
  where the interpreter and ARM64 behave differently. Noted
  in SECURITY.md; that corner is not yet parity.

Verification:

- Tests emit hello, fib, loop, contracts, and squares for
  windows-x64 and parse the PE back: MZ, PE signature, machine
  0x8664, three sections, entry point inside .text, console
  subsystem, DYNAMIC_BASE and NX_COMPAT, import directory
  naming kernel32.dll with GetStdHandle, WriteFile, and
  ExitProcess, null descriptor, relocation block with zero
  fixups, entry call landing inside .text, every IAT call
  landing on an import slot, and a RIP-relative lea in hello
  landing exactly on the greeting bytes.
- Instruction forms assembled by clang for x86_64-windows-msvc,
  one at a time, each encoding required verbatim in an emitted
  binary; relative and RIP-relative forms verified by decoding.
  The coverage program grew swap and int and float comparisons
  so both encoders are exercised on them.
- The system file command recognizes the output as PE32+
  executable (console) x86-64, and objdump disassembles it
  cleanly, entry, helpers, recursion, and traps.
- Honest limit: the binary has not run on Windows. There is no
  Windows machine and no wine here. Structure proof and
  encoding proof are not run proof. Exact test steps for a
  Windows machine are in docs/AGENT-GUIDE.md, expected output
  6765 for fib, with the SmartScreen note for downloaded
  unsigned executables.
- Tests grew to 129, passing under AddressSanitizer and
  UndefinedBehaviorSanitizer. Not pushed.

## Iteration 14: 2026-12-31, native heap types

Strings and arrays go native. `machina emit-bin` compiles owned
string, int array, float array, and builder on all three
targets: linux-arm64, macos-arm64, windows-x64. Language stays
format 3. emit-asm stays the scalar scaffolding and still
refuses heap types by name.

- One object layout for every heap type: length, capacity,
  codepoint length, kind, then data. String length is bytes,
  codepoint length is characters, array length is elements.
  Builder finish turns the same allocation into a string in
  place. Clone is a deep copy with capacity equal to length,
  matching the interpreter.
- The allocator is written in emitted instructions, not a
  library: first-fit free list with splitting, then bump
  allocation inside arena chunks. Linux and macOS chunks come
  from the mmap syscall (222 and 197). Windows chunks come
  from VirtualAlloc, and blocks above 512 KiB go direct and
  are released with VirtualFree; those two imports join
  GetStdHandle, WriteFile, and ExitProcess as the whole
  kernel32 surface, documented in SECURITY.md. Allocator
  state lives in the first page of the first chunk, pointed
  to by a callee-saved register (x22, r14), so no writable
  data section was needed in any format. Scalar programs emit
  no heap runtime and stay small.
- Ownership is the checker proof, executed: free exactly at
  POP, DROP_LOCAL, storing over a held local, string equality
  consuming both sides, concat and push consuming their
  inputs, and growth replacing a block. Borrow reads leave
  the owner. Heap locals start null and a moved-from slot is
  zeroed, so no frame garbage is ever freed. Local types now
  come from the checker for every slot, fixing the old native
  guess that a non-parameter local was an int; that guess
  would have leaked heap locals and misread float locals.
  The three emitters share one stack-type propagation now,
  sized by the checker depth, not a fixed buffer.
- Same budget, same traps: every allocation event counts
  against 10000000 and traps R011 past it, growth counts only
  when it grows, operating system chunk requests do not
  count. Allocation failure traps R016 by name, never a null
  dereference. Bounds trap R006 and R007, array length R005,
  builder capacity R013, bad codepoint R012, all matching the
  interpreter codes. PRINT_STRING prints byte length from the
  heap object, embedded zero codepoints included.
- PRINT_FLOAT stays refused by name. The interpreter prints
  with %.15g; a native formatter with exact parity is its own
  piece of work, and a wrong digit is worse than an honest
  refusal. Records, maps, files, input, clock, and random
  also remain interpreter only, refused E300 by name.
  `machina verify` now names every distinct interpreter-only
  instruction in the program, and heap programs pass native
  parity.
- Float MOD review: the checker rejects it (E141), so it is
  unreachable in a checked program. Both native emitters used
  to fall into the float divide path there; they now trap
  instead of silently dividing, so even an emitter bug cannot
  turn it into wrong output.
- Known differences, stated: the free list does not
  coalesce, array sort is insertion sort where the
  interpreter sorts faster, and the out-of-range float to int
  corner from iteration 13 is still not parity.
- Sizes: Linux hello 4136 bytes with heap runtime, fib 1557
  without, ownership 5163, array 5245. Mac binaries stay
  16540 bytes, one signed page plus signature. Windows hello
  6144, fib 3584, ownership and array 7168, much of it PE
  section padding.

Verification:

- Tests emit ownership and array examples plus a crafted heap
  program covering builder, concat, push, len, get, equality,
  int to string, store overwrite, array push, sort, set, pop,
  clone, float array, and drop local, for all three targets.
  ELF, Mach-O, and PE structure checks still parse; trap
  messages R005, R006, R007, R011, R012, R013, and R016 are
  present in the emitted bytes; Windows imports name all five
  kernel32 functions. Records, maps, files, echo, and types
  are refused by name. Bounds and capacity trap programs are
  pinned in the interpreter and emit native cleanly. The
  crafted program output is pinned exactly.
- New instruction forms are checked against clang assemblers
  for both architectures: allocator state loads and stores,
  byte loads and stores, shifts, masks, mmap syscall numbers
  and flags on Linux and macOS, r14 preservation and heap
  addressing on Windows.
- Honest limit: no native binary has run on real hardware
  yet. There is no qemu-aarch64 and no wine on this machine,
  and no Mac or Windows run has happened. Encoding proof,
  structure proof, and signature proof are not run proof.
  Exact steps with expected outputs, ownership and array
  included, are in docs/AGENT-GUIDE.md.
- Tests grew from 129 to 156, passing under AddressSanitizer
  and UndefinedBehaviorSanitizer. Not pushed.

## Iteration 15: 2026-12-31, native records and maps

Records and maps compile to native code on all three emit-bin
targets: linux-arm64, macos-arm64, windows-x64. Language stays
format 3. emit-asm stays the scalar scaffolding and still
refuses heap types, records, and maps by name.

- One object layout again: length, capacity, third word, kind,
  then data. A record stores field count, field count, nesting
  depth, record kind, then one 8 byte slot per field. A map
  stores live count, capacity, live plus tombstone count, map
  kind, then capacity entries inline in the same allocation.
  Each map entry is a key pointer and an int value. Key 0 is
  empty and key 1 is a tombstone.
- Shape metadata is read-only data after the string literals:
  72 bytes per shape, one field count byte, then one type byte
  per field, padded. Clone and drop read it to walk owned
  fields through any nesting: records holding strings, arrays,
  builders, float arrays, maps, and nested records. RECORD_GET
  borrows and copies a copy field. RECORD_SET drops the old
  field through any nesting, then stores the new value.
  RECORD_SPLIT moves fields out and frees only the shell.
  RECORD_NEW computes depth from nested record fields and
  traps R014 past 256, matching the interpreter.
- Maps keep interpreter semantics: capacity hint 0 to
  100000000, internal power-of-two capacity at least 16 and at
  least twice the hint, open addressing with linear probing,
  first tombstone reused, owned key copies, replace returns
  true, absent get returns 0 and false, remove frees the key
  and leaves a tombstone, clone keeps capacity and drops
  tombstones, drop frees live keys and the table. Growth
  doubles before lookup at 70 percent. Native code counts
  live plus tombstone entries for that rule, so a remove and
  insert cycle cannot fill the table with tombstones.
  Iteration order is still not exposed.
- Hash seed comes from the operating system when a program
  hashes map keys: getrandom on Linux, getentropy on macOS,
  BCryptGenRandom on Windows. The Windows import is added
  surface, weighed in SECURITY.md: one bcrypt function, only
  in map programs, for one 8 byte seed. Programs without maps
  import only the five kernel32 functions. A failed seed call
  falls back to mixing process and address values, with the
  time stamp counter on Windows; that fallback is weaker and
  is stated plainly.
- Allocation counting matches the interpreter. Record new and
  map new count one. A deep clone counts one at the top;
  nested record fields and map keys use the raw allocator.
  Map growth and new key copies count without trapping,
  because the interpreter counts those events without checking
  the result. Allocation failure still traps R016. Map
  capacity traps R015.
- ARM64 emit-bin now uses the shared stack-type propagation.
  Its old inline copy knew only the scalar subset and guessed
  int for non-parameter locals. That guess could have
  misread heap, float, record, and map locals. Record get and
  split now propagate exact field types on both architectures.
- The maps example key changed to a neutral five-letter key
  and the example was resealed. Output is unchanged: 3, 2, 10.
  Explain now shows only neutral text for that example.
- Sizes grew because the whole heap runtime is emitted when a
  program uses any heap type. Linux hello 6096, fib 1672,
  records 6808, maps 7024, ownership 7136, array 7200. Mac
  binaries stay 16540, one signed page plus signature.
  Windows hello 8192, fib 3584, records 8704, maps 9216,
  ownership and array 9216, much of it PE section padding.
  Splitting the heap runtime by feature is roadmap work.

Verification:

- Records and maps examples emit for linux-arm64,
  macos-arm64, and windows-x64 with ELF, Mach-O, and PE
  structure checks. The Windows maps binary parses with two
  import descriptors, kernel32 and bcrypt, BCryptGenRandom in
  the second, null descriptor after it, and every IAT call
  landing on a known slot. Non-map Windows binaries still
  parse with one kernel32 descriptor and five imports.
- A crafted nested program is pinned in the interpreter:
  twenty map inserts with growth, replace, remove, absent get,
  tombstone reuse, map length, a record holding a nested
  record, the map, and an array, deep clone, scalar record set, record get,
  record set dropping an old map and an old nested record,
  split through clone fields, store over a held record, drop
  local, and pop. Output is pinned exactly. It emits for all
  three targets, with R014 and R015 trap text in the bytes.
- New instruction forms are checked against clang assemblers
  for both architectures: multiply, xor, shifts, byte loads,
  metadata addressing, getrandom and getentropy syscall
  numbers, imul, seed loads, rdtsc, and BCryptGenRandom call
  arguments. Branch, ADR, RIP-relative, and import call forms
  are verified by decoding targets.
- Files, echo, and types still refuse emit-bin by name:
  FILE_OPEN, READ_LINE, PRINT_FLOAT. Verify reports native
  parity PASS for records and maps, and notes files and input
  by name. emit-asm still refuses maps by name.
- Honest limit: no native binary has run on real hardware
  yet. There is no qemu-aarch64 and no wine on this machine,
  and no Mac or Windows run has happened. Encoding proof,
  structure proof, and signature proof are not run proof.
  Exact steps with expected outputs, records and maps
  included, are in docs/AGENT-GUIDE.md.
- Tests grew from 156 to 174, passing under AddressSanitizer
  and UndefinedBehaviorSanitizer. Not pushed.

## Iteration 16: native input, files, clock, and random

Input, files, clock, and random now compile on all three
emit-bin targets. PRINT_FLOAT stays refused by name; a wrong
digit would be worse than an honest refusal. Language format
stays 3. No dictionary meaning changed silently: the two
backend differences below are written in the dictionary,
SECURITY.md, and the agent guide.

What was built:

- READ_LINE and READ_INT native on every target, with the
  interpreter line semantics exactly: newline and one
  trailing carriage return stripped, the same 1 MiB cap
  point (1048575 bytes stored, the next byte consumed and
  discarded), invalid UTF-8 sanitized to the replacement
  character, ok false only at end of input before any byte.
  READ_INT parses like the interpreter: leading blanks,
  optional sign, digits, nothing after, overflow clamped.
  A buffered reader (8192 bytes) sits behind stdin and every
  file, so line reads do not syscall per byte.
- Files native: the linear file type is a heap object whose
  header carries the operating system handle. Dropping it,
  including inside a record, closes the handle exactly once.
  A failed open returns a dummy file with ok false that must
  still be closed once. Modes read, write, and append;
  borrow reads and writes; write loops until every byte is
  out or reports false.
- Confinement design, the hard part. A native binary has no
  runner and no grant, so native files are confined to the
  current directory subtree, always. No baked allow-dir: a
  baked path would tie the binary to one machine folder and
  could be wider than the folder it runs in. The program
  cannot widen its own reach. On Linux and macOS the walk
  is component by component with openat and O_NOFOLLOW on
  every component, directories included, so a symlink
  anywhere in the path is refused, even one pointing inside
  the tree. Stricter than the interpreter, which allows a
  symlink resolving inside its allow-dir, and it removes the
  check-then-open race: each directory descriptor pins the
  next step. Absolute paths, parent components, embedded
  NULs, empty paths, and a trailing slash are refused. Hard
  links inside the tree still reach the linked file, exactly
  as under the interpreter. On Windows the emitted code
  converts the path to UTF-16, refuses absolute, drive,
  device-name, parent, and trailing-dot or trailing-space
  forms lexically, resolves the parent directory and the
  current directory to final paths, requires the parent
  inside, and resolves an existing final component inside
  too before any truncating open. A race remains between
  that check and the real open, the same shape as the
  interpreter race, stated in SECURITY.md.
- Clock native: monotonic milliseconds. Linux uses the
  clock_gettime syscall with CLOCK_MONOTONIC, macOS reads
  the ARM counter registers cntvct_el0 and cntfrq_el0
  directly because it has no clock_gettime syscall, Windows
  uses GetTickCount64. Epochs differ; only differences mean
  anything, and the dictionary says so.
- Random native: seeded by the operating system on every
  call, getrandom on Linux, getentropy on macOS,
  BCryptGenRandom on Windows, with a weaker mixing fallback
  only if that call fails. The interpreter stays
  deterministic so demos reproduce. That difference is
  documented, never silent. A bound at or below zero traps
  R008 on every backend, with the interpreter message in
  the native bytes.
- Windows imports grow only with the features used. Base
  five kernel32 names always. ReadFile for input.
  CloseHandle, CreateFileW, GetFinalPathNameByHandleW, and
  GetCurrentDirectoryW for files. GetTickCount64 for the
  clock. BCryptGenRandom from bcrypt.dll for map seeds and
  random. Slots are assigned per program; the test suite
  parses the import table back and checks the exact name
  list per feature. A plain program still imports exactly
  the base five.
- Sizes: Linux echo 9456, files 9896, effects 9440, hello
  6168, fib 1728. Mac binaries stay 16540, one signed page
  plus signature. Windows echo 14336, files 15360, effects
  14336, hello 8192. The IO runtime is emitted whole when
  any host service is used; splitting it by feature joins
  the heap runtime split on the roadmap.

Verification:

- Echo, files, and effects emit for linux-arm64,
  macos-arm64, and windows-x64 with ELF, Mach-O, and PE
  structure checks. Verify reports native parity PASS for
  all three; types still notes PRINT_FLOAT by name.
- A crafted IO program is pinned in the interpreter: clock
  non-negative, random in range, read int 42, read line,
  write, a record holding a file dropped by DROP_LOCAL
  closing it, reopen and read back, append, read back, and
  four confinement refusals (parent path, absolute path,
  writing the directory itself, missing file) each returning
  ok false with the dummy closed true. Output is pinned
  exactly and the sandbox file content checked. It emits
  for all three targets with the R008 trap text in the
  bytes.
- Confinement is checked in the emitted ARM64 code: the
  openat, read, write, and close syscall number words are
  present in the Linux and macOS files binaries. Windows
  import lists are parsed and checked exactly per feature.
- New instruction forms are checked against clang
  assemblers: counter register reads, unsigned divide and
  multiply-subtract, negative immediates, openat syscall
  numbers, byte loads and stores, and on Windows word loads
  and stores for UTF-16, unsigned divide, negate, and rdtsc.
- Two bugs were caught by the tests before shipping: stack
  type propagation for FILE_WRITE_STRING and FILE_CLOSE had
  the wrong depth change, and the macOS AT_FDCWD constant
  encoded -3 instead of -2. The clang form check caught the
  second; the sanitizer build caught the first.
- Honest limit: no native binary has run on real hardware
  yet. There is no qemu-aarch64 and no wine on this machine,
  and no Mac or Windows run has happened. Encoding proof,
  structure proof, import proof, and signature proof are
  not run proof. Exact steps with expected outputs, echo,
  files, and effects included, are in docs/AGENT-GUIDE.md.
- Tests grew from 174 to 198, passing under
  AddressSanitizer and UndefinedBehaviorSanitizer. Not
  pushed.

## Iteration 17: graphics framebuffer, the racing game door

- A real software framebuffer a racing game can render into,
  in the interpreter and native on all three emit-bin
  targets. Honest scope: no operating system window yet.
  Raw numeric binaries link no libraries, so window
  presentation is a later iteration per platform. Frames
  are observable and testable today by saving them as PPM
  images through the existing file confinement.
- New owned type 10, framebuffer, with the same ownership
  discipline as every heap type: one owner, moves, explicit
  CLONE deep copy, drop frees exactly once, borrow reads
  leave the owner. It can live in records; clone and drop
  walk it there. Checker errors E254 to E259 continue the
  sequence. Allocation counting matches the other heap
  types: creation and clone count one allocation each,
  drawing counts none.
- New opcodes 901 to 911: GFX_NEW, GFX_CLEAR, GFX_SET,
  GFX_RECT, GFX_LINE (Bresenham), GFX_DISC, GFX_GET,
  GFX_WIDTH, GFX_HEIGHT, GFX_SAVE_PPM, and GFX_BLIT.
  Colors are packed ints, 0xRRGGBB, masked to 24 bits.
  Each side is 1 to 4096, at most 16777216 pixels. A
  refused size returns a zero dummy and ok false, the same
  shape as a refused file open; drawing on it does
  nothing, reading gives -1, saving fails.
- Drawing clips always, on every backend: coordinates
  clamp to a fixed window first, then clip to the
  framebuffer, so hostile coordinates cannot write
  outside the picture or make a line or disc loop without
  bound. The test suite draws with coordinates at plus and
  minus a trillion and checks pixels exactly.
- The graphics effect (32) must be declared. The
  interpreter grants it only explicitly; it is not in the
  default mask. GFX_SAVE_PPM also needs the file effect
  (16) declared, because it writes a file, and it obeys
  the same confinement as FILE_OPEN: the interpreter
  allow-dir, and the current directory subtree always in
  native code. Native code has no runner grant, and the
  framebuffer itself touches no operating system except
  when saving. No new Windows imports: saving reuses the
  file imports, and WriteFile is already a base import.
- Demo: examples/race.machina, sealed, 2361 instructions
  in 15 functions. A sunset desert highway in a 960 by 540
  framebuffer: gradient sky with stars, clouds, and sun
  glow, layered mountains with snow caps, a town
  silhouette with lit windows, a perspective road with
  asphalt speckle, red and white rumble strips, dashed
  lane markings, skid marks, guardrails, street lamps,
  road signs, and cacti. The car is a sleek lime wedge
  supercar seen from behind: low and wide, angular
  haunches with gradient shading, glass canopy, vented
  engine cover, rear wing on struts, glowing Y-shaped
  taillights, mesh panel, diffuser with fins, twin
  exhausts, wide tires with rim detail, mirrors, ground
  shadow, and reflection streaks. Loops and helper
  functions do the gradients, perspective, and repeated
  shapes. Saved as race.ppm, printing true. Verify
  reports native parity PASS. Explain names the graphics
  and file effects in plain words. Run it with
  --allow-effects 49 and open race.ppm.
- Native sizes for the race demo: Linux 62056 bytes, Mac
  65788 bytes, Windows 80384 bytes. The graphics and IO
  runtimes are emitted
  whole when used; splitting runtimes by feature stays on
  the roadmap.
- Tests grew from 198 to 219, passing under
  AddressSanitizer and UndefinedBehaviorSanitizer:
  pixel-exact drawing, hostile clipping, clone
  independence, blit, PPM header and bytes, save
  confinement refusal, grant refusal, checker rejections,
  the race demo drawn and saved, emission for all three
  targets, and new instruction forms checked against
  clang assemblers.
- Honest limit: no native binary has run on real hardware
  yet, and no window opens yet. The picture was rendered
  by the interpreter and checked pixel by pixel in tests.
  Not pushed.

## Iteration 18: Mac window presentation

- Honest scope: the window API joins the language, and the
  interpreter opens a real macOS window, so a Machina program
  can animate on a MacBook, take arrow keys, and close
  cleanly. Native emit-bin window binding, dyld binding to
  AppKit and libobjc inside hand-written Mach-O and the
  Linux and Windows equivalents, is a later iteration.
  Window opcodes refuse E300 by name in emit-bin and
  emit-asm, and verify names them interpreter-only. Nothing
  is faked.
- New linear type 11, window, with the file discipline: one
  owner, consumed exactly once by GFX_WINDOW_CLOSE or a
  drop, never cloned, never POP-discarded, held at exit is
  E212, and a record holding one is linear too. A refused
  open returns a dummy that must still close once; present
  and poll on a dummy answer false and -1, close succeeds.
  Checker errors E260 to E264 continue the sequence.
- New opcodes 912 to 916: GFX_WINDOW_OPEN borrows the title
  string, GFX_PRESENT borrows window and framebuffer and
  pumps events, GFX_POLL_KEY borrows the window and never
  blocks, GFX_WINDOW_CLOSE consumes, GFX_SLEEP_MS clamps to
  0 to 60000. Sizes: each side 64 to 4096, at most
  16777216 pixels, one window at a time; a second open
  returns a dummy. Keys: escape 27, return 13, tab 9,
  backspace 8, space 32, letters and digits as lowercase
  ASCII, arrows 1001 to 1004, other keys 0. The graphics
  effect (32) is required for all five and granted only
  explicitly in the interpreter. Allocation counting
  matches the other heap types: open counts one allocation,
  present, poll, and sleep count none.
- macOS interpreter implementation loads AppKit,
  CoreGraphics, and libobjc with dlopen from fixed system
  paths, no framework link flags, plain make on Mac and
  Linux. Every symbol is resolved and checked; a missing
  symbol means a dummy window, never a crash. An NSView
  subclass and a window delegate are created at run time
  through the Objective-C runtime. drawRect turns the
  window pixel buffer into a CGImage and draws it into the
  view bounds, framebuffer row 0 at the top, scaled to the
  window including Retina. Present and poll pump events
  without blocking; key-down events are captured into a
  queue and consumed; the delegate records a user close so
  present answers false. objc_msgSend is cast to the exact
  signature of every message, which is the ARM64 ABI rule.
- Demo: examples/window.machina, sealed, 1889 instructions.
  A 960 by 540 animated sunset highway: gradient sky, sun,
  clouds, mountains, cacti, road bands rushing toward the
  viewer, rumble strips, lane dashes, guardrail posts, and
  the lime wedge supercar bobbing, steered by arrow keys
  or A and D, ESC or the close button quits, sleep 16
  milliseconds a frame. It prints true when the window
  opens. Where no window exists it prints false and exits
  cleanly, which is what the tests here run.
- Tests grew from 219 to 240, passing under
  AddressSanitizer and UndefinedBehaviorSanitizer: dummy
  behavior, platform open behavior, sleep clamp, checker
  rejections for clone, pop, held, double close, wrong
  types, missing effect, and records holding a window,
  verify naming the five interpreter-only opcodes, emit
  refusal by name, explain in plain words, grant refusal,
  and the headless demo run.
- Honest limit: the macOS window code has not run on a Mac
  yet. This machine is Linux. The AppKit block was checked
  by extracting it into a stub harness and syntax-checking
  it for the host and for ARM64 with clang, and by careful
  review of every message signature. That is not run proof.
  The verdict waits on Bigyan's MacBook: exact steps are in
  docs/AGENT-GUIDE.md. Linux and Windows windows, and
  native window binding, are next. Not pushed.

## Iteration 19: native Mac window binding

- Goal: the animated window with no interpreter.
  `machina emit-bin --target macos-arm64 examples/window.machina
  window` now writes a hand-written Mach-O that opens the same
  window on a Mac. Linux and Windows window opcodes still
  refuse by name (E300). Verify wording is per-target honest:
  window native on macos-arm64 only, interpreter-only on
  linux-arm64 and windows-x64.
- Smallest bind surface. Only a window-using Mac binary
  changes shape: LC_LOAD_DYLIB for /usr/lib/libSystem.B.dylib,
  a __DATA segment (read-write, never executable) with a
  two-slot __got section and the window globals, and an
  LC_DYLD_INFO_ONLY bind stream in __LINKEDIT before the
  signature. The stream is 24 bytes and binds exactly
  _dlopen and _dlsym into the GOT slots: set library ordinal
  1, set symbol, set type pointer, set segment __DATA offset
  0, do bind, set symbol, do bind, done. No other symbol is
  bound. A Mac program without window opcodes keeps the exact
  old layout, seven load commands, no dylib, no __DATA, and
  fib is byte-identical to before this iteration, proved in
  tests by shape and size.
- The emitted ARM64 runtime mirrors the interpreter window:
  dlopen AppKit, CoreGraphics, and libobjc from fixed system
  paths, every symbol and class resolved with a check, a
  runtime NSView subclass whose drawRect implementation is
  emitted code, a delegate that records the user close,
  event pumping in present and poll, the same 64-key queue
  and key mapping, present copying the framebuffer scaled
  nearest-neighbor, and sleep through usleep resolved from
  libSystem. Any dlopen, dlsym, or class failure returns a
  dummy window and ok false, never a crash. One window at a
  time; dummy close succeeds; present and poll on a dummy
  answer false and -1, exactly as the interpreter.
- ABI care in emitted code: objc_msgSend called with the
  exact shape of each message, NSRect in d0-d3, BOOL as a
  signed char, keyCode as an unsigned short, stack 16-byte
  aligned at every external call, x19 to x22 and the value
  stack preserved across calls. Globals are reached with
  ADRP to the __DATA page, so the binary stays position
  independent with no rebase data. The drawRect and delegate
  method addresses are taken with ADR to emitted code.
- Heap integration: the window is a native heap object with
  kind 11, pixel buffer inline, and dropping it closes
  exactly once through the heap drop dispatch, including
  nested inside a record. Clone and POP stay checker-refused.
  Allocation counting matches the interpreter: open counts
  one, present, poll, and sleep count none.
- Signature: page hashes recomputed over the new layout.
  codeLimit is the signature offset, covering __TEXT, the
  __DATA page as written, and the bind stream; the last
  page hash covers the partial page up to codeLimit.
  execSegLimit stays the __TEXT size. Output is
  deterministic: emitting twice gives identical bytes,
  checked in tests.
- Sizes: the window demo native Mac binary is 82268 bytes,
  most of it the whole heap, io, graphics, and window
  runtimes plus the demo itself, padded to pages. Splitting
  runtimes by feature stays on the roadmap. A framebuffer
  program now also emits the io runtime, because the
  graphics save helper calls the file helpers; before this
  iteration a framebuffer program without file use would
  have failed to emit.
- Tests grew from 240 to 254, passing under AddressSanitizer
  and UndefinedBehaviorSanitizer: the window Mach-O parsed
  back (load commands, __DATA protections, GOT section),
  the bind stream decoded by hand in Python asserting
  exactly _dlopen and _dlsym at GOT offsets 0 and 8 in
  __DATA, dyld info offsets inside the file before the
  signature, signature page hashes recomputed, entry inside
  __text, runtime strings present, non-window fib unchanged
  in shape, linux and windows refusal by name, a record
  holding a window emitting for the Mac, sleep alone
  emitting for the Mac and refusing on Windows by name,
  determinism, and new ARM64 forms (blr, scvtf, double
  load and store, fcmp, sxtb, uxth, sdiv, GOT load) checked
  verbatim against clang's assembler, with every ADRP
  decoded to the __DATA page.
- Honest limit: the native window binary has not run on a
  Mac yet. This machine is Linux, with no Apple SDK and no
  dyld. Structure, bind stream, encodings, and signature
  hashes are verified here; that is not run proof. The
  verdict waits on Bigyan's MacBook: exact steps are in
  docs/AGENT-GUIDE.md. Linux and Windows window binding is
  next. Not pushed.

## Iteration 20: float printing parity

PRINT_FLOAT (702) was the last interpreter-only operation
outside the window opcodes. It now compiles on linux-arm64,
macos-arm64, and windows-x64, and in emit-asm, with output
byte-identical to the interpreter for every double. The types
example verifies native parity PASS.

- One exact algorithm, defined once in the interpreter as
  format_float_g15, replacing printf %.15g there. No floating
  point arithmetic: decompose sign, mantissa m, binary
  exponent e. For e at least 0 the exact integer is m times
  2^e. For e below 0 it is m times 5^-e, scaled by 10^e. The
  integer is held in base 1000000000 limbs, at most 86,
  multiplied in chunks of 2^30 or 5^13 so each product fits
  in 64 bits. The exact digit string, up to 767 digits for
  the smallest subnormal, is rounded to 15 significant
  digits. Then %g layout: scientific when the decimal
  exponent is below -4 or at least 15, trailing zeros
  stripped, exponent with a sign and at least two digits.
  Zero keeps its sign; infinities and NaNs print inf, -inf,
  nan, -nan.
- Rounding ties go to even. Evidence: 32769/32768 is exactly
  1.000030517578125, a halfway case at the 15th digit with
  an even kept digit, and the C library prints
  1.00003051757812. 32771/32768 is exactly
  1.000091552734375, halfway with an odd kept digit, and it
  prints 1.00009155273438. The formatter matches both, and
  the crafted interpreter test pins both outputs.
- Proof of the algorithm: a hidden selftest entry compares
  the formatter against the C library %.15g over crafted
  edges, exact ties, powers of two and ten, 100000
  subnormals, arithmetic results, and 250000 random bit
  patterns: 858282 compared, 0 mismatches. The test suite
  runs it every time.
- Native helpers mirror the C function step for step in
  emitted ARM64 and x86-64 code, with the same stack layout:
  output, digits, limbs, reversed top digits, in a fixed
  2048 byte stack frame. No allocation, so the allocation
  budget does not move. The helper is emitted only when
  PRINT_FLOAT is used. emit-asm carries the same helper in
  assembly letters and assembles for macOS and Linux ARM64.
- Sizes: types was refused before; now linux-arm64 8120
  bytes, macos-arm64 16540 bytes (one signed page, as
  before), windows-x64 10752 bytes. Hello and fib, which do
  not print floats, keep their exact sizes on all three
  targets, pinned in tests: hello 6224, 16540, 8192; fib
  1728, 16540, 3584.
- Tests grew from 254 to 264, passing under
  AddressSanitizer and UndefinedBehaviorSanitizer: the
  selftest comparison, crafted float printing in the
  interpreter, types emitting on all three targets, verify
  types native parity PASS, pinned hello and fib sizes,
  emit-asm helper present only with PRINT_FLOAT and
  assembling on both ARM64 targets, and new ARM64 and
  x86-64 instruction forms checked verbatim against clang's
  assemblers.
- Honest limit: no native binary has run on ARM64, on a
  Mac, or on Windows yet. The algorithm is proved against
  the C library, and the emitted helpers mirror it with
  encodings checked against clang, but that is not run
  proof on real hardware. Not pushed.
