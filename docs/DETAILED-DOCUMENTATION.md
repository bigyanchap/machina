<p align="center"><img src="../assets/icon.png" alt="Machina icon" width="96"></p>

# Machina detailed documentation

The manual, book, and dictionary of Machina. One file. A stranger
agent or a human can learn all of Machina from this file alone.

This manual covers everything built through iteration 44. It is
updated every iteration. Its opcode dictionary is checked against
the opcode table in the source, so no opcode is missing. There are
236 opcodes.

Shorter companion documents still exist: the dictionary in
[language.md](language.md), the workflow in
[AGENT-GUIDE.md](AGENT-GUIDE.md), the checker in
[checker.md](checker.md), the roadmap in [roadmap.md](roadmap.md),
and the security model in [../SECURITY.md](../SECURITY.md). When
this manual and a companion disagree, the source and its tests are
the truth, and the document that is wrong gets fixed.

## Table of contents

- [1. What Machina is](#1-what-machina-is)
- [2. Quick start](#2-quick-start)
- [3. Program format](#3-program-format)
- [4. Types](#4-types)
- [5. Effects, grants, and confinement](#5-effects-grants-and-confinement)
- [6. Ownership and linear values](#6-ownership-and-linear-values)
- [7. Control flow patterns](#7-control-flow-patterns)
- [8. Complete opcode dictionary](#8-complete-opcode-dictionary)
- [9. The checker](#9-the-checker)
- [10. Error codes](#10-error-codes)
- [11. Data in depth](#11-data-in-depth)
- [12. Math, statistics, and calculus in depth](#12-math-statistics-and-calculus-in-depth)
- [13. Host services in depth](#13-host-services-in-depth)
- [14. Graphics, window, and audio](#14-graphics-window-and-audio)
- [15. Native compilation](#15-native-compilation)
- [16. Explain and human trust](#16-explain-and-human-trust)
- [17. Security model and honest limits](#17-security-model-and-honest-limits)
- [18. Testing, fuzzing, and the guardrails loop](#18-testing-fuzzing-and-the-guardrails-loop)
- [19. All examples](#19-all-examples)
- [20. How to extend Machina](#20-how-to-extend-machina)
- [21. Roadmap](#21-roadmap)
- [23. Modules and local packages](#23-modules-and-local-packages)
- [24. Concurrency: threads and channels](#24-concurrency-threads-and-channels)
- [25. Locked network: TCP, UDP, and TLS](#25-locked-network-tcp-udp-and-tls)
- [26. Glossary](#26-glossary)

## 1. What Machina is

Machina is a programming language in full numbers. A Machina
program is digits and whitespace only. No letters. No keywords. No
names. No comments. AI agents write Machina programs. Humans read
them back with the explain command, in plain words.

Machina is a general-purpose language. It should be useful for
everything Python and Rust are useful for: command line tools,
automation, data and text work, servers, systems programs, games,
and graphical apps. The beautiful car racing game on a Mac desktop
is a proof demo, not the limit. The racing game will live in its
own separate repository, created by the maintainer, and will be
built using Machina.

Design principles:

- Numbers only. Every number has one fixed meaning in the
  dictionary. There is no syntax to parse wrong, no name to
  resolve, no ambiguity.
- Checked before it runs. A checker proves types, stack shape,
  ownership, declared effects, and call contracts on every path,
  before any instruction executes.
- Sealed. Every program carries a SHA-256 integrity seal. Change
  one digit and the seal fails. The numbers that run are exactly
  the numbers that were checked.
- Effects are declared. A function header lists everything the
  function can touch outside itself: console, input, clock,
  random, files, graphics, network, audio. A caller must declare
  every effect its callees use.
- Ownership without a garbage collector. Every heap value has
  exactly one owner. Moves, explicit clones, and drops are proved
  at check time. There is no reference counting. Ownership costs
  nothing at run time.
- Fast, memory efficient, lightweight. The toolchain is one
  dependency-free C file. Native binaries are written by Machina
  itself: no assembler, no linker, no C compiler in the path.
- Honest limits. What is not proved is said plainly, in this
  manual and in the verify verdict. Nothing is faked.
- Humans can read it back. Explain turns numbers into a plain
  summary and readable pseudocode by fixed rules, never by a
  model, so it cannot flatter.

The language format inside sealed programs is format 3. The tool
has no version numbers. Progress is counted in iterations and
commits. Iterations are a quality signal, not a quota: iterate
until the compiler is error-free by proof, batch related work,
never ship known errors to hit a number, never pad iterations.

License: Machina is licensed under the Apache License, Version
2.0, Copyright 2026 Bigyan Chapagain. It is free for anyone to
use, including large enterprises, for anything, including
commercial use. The license includes a patent grant. It gives
no rights to the Machina name. The full text is in the LICENSE
file at the repository root.

## 2. Quick start

Build the tool. One command, no dependencies beyond a C compiler:

```text
make
Building machina...
Done. Run ./machina run examples/hello.machina
```

The compiler command line stays hidden on success. Warnings
still print. On failure the exact command and the compiler
error both print.

Run the first demo:

```text
./machina run examples/hello.machina
Hello from Machina
```

Check a program. Check verifies the seal, types, stack shape,
definite assignment, declared effects, ownership, and contracts:

```text
./machina check examples/fib.machina
OK: 2 function(s), 21 instruction(s), 0 warning(s)
```

Verify a program. Verify is one gate with one verdict: seal and
format, checker, effects, native parity readiness. Ship only on
PASS:

```text
./machina verify examples/fib.machina
machina verify examples/fib.machina
  seal and format  PASS
  checker          PASS  types, ownership, effects, contracts
  effects          PASS  within default grant
  native parity    PASS  emit-bin ready for linux-arm64, macos-arm64, windows-x64, and linux-x64
verify: PASS
```

Explain a program to a human:

```text
./machina explain examples/fib.machina
```

Explain leads with a plain summary: what the program can do, what
it cannot do, seal and checker status, visible text, contracts.
Then readable pseudocode. The exact opcode disassembly is:

```text
./machina explain --raw examples/fib.machina
```

Write a program, seal it, check it, run it:

```text
./machina seal program.machina
./machina check program.machina
./machina run program.machina
```

Sealing runs the full checker first. If the checker rejects the
program, sealing refuses and names the error. Seal again after
every change. One changed digit breaks the seal with error E100.

Pack a program for distribution, and unpack it back for audit:

```text
./machina pack program.machina program.machbin
./machina unpack program.machbin program.machina
```

The packed form is about 2.4 times smaller than the decimal text.
Check, run, and explain accept both forms and verify the seal
either way. Only a sealed, checked program can be packed.

A program can also be split across module files with a local
package dependency, chapter 23. Seal each module, then link, or
give the manifest to any command directly:

```text
./machina link examples/modules/demo.manifest demo.machina
./machina run examples/modules/demo.manifest
Hello from a package
81
42
```

Emit a native executable. Machina computes every machine
instruction and writes the file headers itself. No assembly
letters, no assembler, no linker:

```text
./machina emit-bin --target linux-x64 examples/fib.machina fib
./fib
6765
```

The four targets are linux-arm64 (the default), macos-arm64,
windows-x64, and linux-x64. On a Mac:

```text
./machina emit-bin --target macos-arm64 examples/fib.machina fib
chmod +x fib
./fib
6765
```

On Windows, emit with `--target windows-x64` to `fib.exe` and run
`.\fib.exe`. Expected output is `6765`.

Emit assembly text instead. This is scaffolding for review, scalar
core only:

```text
./machina emit-asm --target macos-arm64 examples/fib.machina fib.s
clang -o fib fib.s
./fib
6765
```

Emit-asm targets are macos-arm64 (the default) and linux-arm64.
Heap types, input, files, string power, sets, math, window, and
audio are refused by name with error E300. Use emit-bin for the
full language.

Run options:

```text
./machina run [--max-steps N] [--max-allocs N] [--stats]
              [--allow-effects MASK] [--allow-dir DIR] <file>
```

The default instruction budget is 100000000 steps. The default
allocation budget is 10000000 heap allocations. Stats reports
steps, allocations, and bytes allocated. Stronger effects need an
explicit grant mask. File access is confined to the allow-dir
subtree, default the current directory.

The full command list is printed by `./machina help`. The version
command prints the language format only:

```text
./machina version
machina (language format 3)
```

## 3. Program format

A Machina source file contains digits and whitespace only. Numbers
are unsigned decimal integers. Whitespace separates numbers and
carries no meaning. One instruction per line is the house style,
because it keeps programs diffable.

### 3.1 Header

Every program starts with a nine-number header:

```text
1001 3 <entry function id> <function count> <shape count> <seal: four numbers>
```

- `1001` is the format number. Every program starts with it.
- `3` is the language format.
- Entry function id: execution starts here.
- Function count: how many functions follow.
- Shape count: how many record shapes follow.
- Seal: four numbers holding the SHA-256 integrity digest. Write
  `0 0 0 0` before sealing. The seal command replaces them.

The seal covers the format, entry, function count, shape count,
and every number after the header. One changed digit anywhere
fails the check with E100.

### 3.2 Shapes

Record shapes come after the header, before the functions:

```text
3001 <shape id> <field count> <field types...>
```

Shape ids are unique. At most 240 shapes, at most 64 fields per
shape, at least one field. A field type is a base type number or
a record type `100 + shape id`. Forward references work: a shape
may name a shape declared later. Pack strips dead shapes and dead
functions, then reseals the shipped numbers.

### 3.3 Functions

```text
2001 <id> <parameter count> <parameter types...> <local count>
     <return type> <effect mask> <instruction count>
  <instruction>
  <instruction>
2999
```

- `2001` begins a function. `2999` ends it.
- Parameter types come right after the parameter count, one
  number per parameter.
- Locals are extra slots after the parameters. Slot numbers start
  at 0: parameters first, then locals. A slot has one type for the
  whole function, fixed by the parameter declaration or the first
  store.
- Return type is a type number. Void is 0.
- Effect mask is the sum of declared effects.
- Instruction count must match the number of instructions
  exactly. Nothing may follow the last function.

Limits: 1024 functions, 16 parameters per function, 256 slots per
function, 100000 instructions per function, stack depth 1024, call
depth 256. Emit-bin and emit-asm support at most 8 parameters and
refuse more by name with E301.

### 3.4 Entry and exit

The entry function takes no parameters and returns void or int.
An int return becomes the process exit code. HALT (505) ends the
program from the entry function with an empty stack. RETURN (504)
returns from a called function, and from an entry function that
returns an int exit code.

Exit codes: 0 on success or the entry int return. A checker
refusal, seal failure, or runtime trap exits nonzero and prints
the error code and message.

### 3.5 Worked example

Print the 20th Fibonacci number. Entry function 1 prints. Function
2 computes and declares no effects, because it touches nothing
outside itself:

```text
1001 3 1 2 0 0 0 0 0

2001 1 0 0 0 1 5
  101 0 20
  503 2 1
  701
  705
  505
2999

2001 2 1 1 0 1 0 16
  401 0
  101 0 2
  303
  502 6
  401 0
  504
  401 0
  101 0 1
  202
  503 2 1
  401 0
  101 0 2
  202
  503 2 1
  201
  504
2999
```

Reading function 2: `401 0` loads slot 0, the parameter. `101 0 2`
pushes the integer 2, sign 0 and magnitude 2. `303` is less-than.
`502 6` jumps to instruction 6 if the comparison is false. When
the parameter is below 2, the function loads it and returns it
with `504`. Otherwise it calls itself with parameter minus 1 and
parameter minus 2, adds the results with `201`, and returns. This
program is examples/fib.machina. It prints `6765`.

### 3.6 Literals

- Integer: `101 <sign> <magnitude>`. Sign 0 positive, 1 negative.
  Negative seven is `101 1 7`.
- Float: `102 <sign> <mantissa> <scale>` means sign times
  mantissa times ten to the power of minus scale. Scale at most
  18. 3.5 is `102 0 35 1`.
- Bool: `103 0` is false, `103 1` is true.
- String: `104 <length> <codepoint...>`. The string Hi is
  `104 2 72 105`. Codepoints must be valid Unicode.

### 3.7 Modules

A module file starts with 1002 instead of 1001 and declares
exports and imports by number. A text manifest lists the module
files and local package dependencies. Linking merges them into
one sealed program of the form above. The full rules are
chapter 23.

## 4. Types

| Number | Type | Owned | Notes |
|---|---|---|---|
| 0 | void | no | Return type only. |
| 1 | int | copy | Signed 64-bit. Overflow traps, never wraps. |
| 2 | float | copy | IEEE 754 double. |
| 3 | bool | copy | 0 or 1 when pushed. |
| 4 | string | owned | Unicode codepoints, stored as UTF-8. |
| 5 | array | owned | Growable array of ints, zero-filled at creation. |
| 6 | builder | owned | Growable string builder with reused capacity. |
| 7 | file | linear | File handle. Close exactly once. |
| 8 | map | owned | String keys to int values. Open addressing, keyed hash. |
| 9 | float array | owned | Growable array of floats. |
| 10 | framebuffer | owned | Picture in memory, red green blue bytes per pixel. |
| 11 | window | linear | Window handle. Close exactly once. |
| 12 | audio | linear | Audio device. Close exactly once. |
| 13 | set | owned | Set of distinct ints. Open addressing, keyed hash. |
| 14 | listener | linear | Network listener. Close exactly once. Not sendable. |
| 15 | connection | linear | Network connection. Close exactly once. Not sendable. |
| 100 + shape id | record | owned | Record of the declared shape. Fields numbered from 0. A record holding a linear value, directly or nested, is linear too. |
| 4000000 + value type | string map | owned | String keys to string values. Only the string value form exists today: 4000004. The token room is reserved so later value types need no renumbering. |
| 5000000 + element type | string array | owned | Growable array of strings. Only the string element form exists today: 5000004. |
| 6000000 + value type | result | owned | A value of the named type, or an error string. Exactly one side is live. The value type must be data: never void, linear, a thread or channel type, or another parameterized type. |

Copy types are int, float, and bool. They copy freely. Owned
types have exactly one owner at a time. Linear types must be
consumed exactly once by their close operation, or by a drop that
closes them.

Arithmetic needs two ints or two floats. There is no silent
mixing. Convert with 801 (int to float) and 802 (float to int).
Equality needs the same type on both sides and rejects arrays,
float arrays, maps, string maps, string arrays, results, sets,
builders, and records. String equality
compares bytes and consumes both sides.

## 5. Effects, grants, and confinement

A function declares what it touches outside itself, as a sum of:

| Number | Effect | Instructions |
|---|---|---|
| 1 | console | print int, float, bool, string, newline: 701 to 705 |
| 2 | input | read line, read int: 708, 709 |
| 4 | clock | clock milliseconds: 706 |
| 8 | random | random int: 707 |
| 16 | file | file open, read, write, close: 710 to 713; framebuffer save 910 also needs it |
| 32 | graphics | framebuffer, window, present, keys, sleep: 901 to 916 |
| 64 | network | connect, listen, accept, read, write, close, bound port: 950 to 957. Plain TCP only, only to a runner grant. |
| 128 | audio | audio open, write, space, close, tone: 920 to 924 |
| 256 | concurrency | thread spawn and join, channels, sleep, yield: 930 to 940 |

Rules:

- Using an effect the function did not declare is checker error
  E120.
- A caller must declare every effect its callees use, so a header
  is an honest list of everything the function can touch, directly
  or through calls. Missing a callee effect is E172.
- Declaring effects you do not use is allowed. Declare the
  smallest mask that covers the work.
- A run grants console, clock, and random by default, mask 13.
  Input, file, graphics, network, and audio need an explicit
  `--allow-effects` grant. Network also needs one exact
  `--allow-net` or `--allow-listen` grant per destination; both
  grants are required, and no destination grant means no
  network. A program that declares effects the run
  did not grant is refused before running with E200.
- Example grant masks: echo needs 3 (console plus input). Files
  needs 17 (console plus file). Window needs 33 (console plus
  graphics). Race needs 49 (console plus file plus graphics).
  Audio needs 129 (console plus audio). Server needs 65
  (console plus network) and grant flags, chapter 25.

File confinement: the interpreter confines file access to the
`--allow-dir` subtree, default the current directory. Absolute
paths, parent components, embedded zero codepoints, empty paths,
and symlinks resolving outside the subtree are refused. The open
answers ok false and returns a dummy file that must still be
closed once. Native binaries have no runner and no grant, so
native files are confined to the current directory subtree
always. The program cannot widen its own reach. Details are in
the native compilation chapter.

## 6. Ownership and linear values

Every owned value has exactly one owner at a time: a stack
position, a local slot, or a parameter. The checker proves this
before the program runs, so ownership costs nothing at run time.
There is no garbage collector and no reference counting. Dropping
frees memory immediately.

- Storing, calling, and returning move ownership.
- Loading an owned local moves it out. The slot is empty until
  stored again. Reading it again is error E214.
- DUP (106) cannot copy an owned value, error E210. CLONE (108)
  makes a deep copy. The cost is explicit in the program. CLONE
  of a copy type is E211. The original stays below the copy.
- POP (105) drops the top value. DROP_LOCAL (404) drops a slot.
  Storing over a held owned local drops the old value.
- Reads borrow. Array, string, map, set, framebuffer, and print
  reads leave the owner on the stack below the result. Store it
  back or drop it. Equality consumes both sides; clone first if a
  side is needed again.
- At RETURN or HALT, no owned local may still be held, error
  E212. Move it out, return it, or drop it first.
- Where paths merge, an owned slot must be held on every path or
  empty on every path, error E213. Disagreement would leak on one
  path or double-free on the other.
- Deep clone and recursive drop walk nested records, maps, sets,
  strings, arrays, builders, float arrays, and framebuffers.

Linear values are files (7), windows (11), audio devices (12),
listeners (14), and connections (15). Each must be closed
exactly once: FILE_CLOSE (713), GFX_WINDOW_CLOSE (915),
AUDIO_CLOSE (923), NET_CLOSE_CONN (955), or
NET_CLOSE_LISTENER (956). Dropping a linear
local, or a record holding one, also closes it exactly once.
Linear values are never cloned and never discarded with POP.
POP or CLONE of a linear value, or of a record holding one
directly or nested, is E228 or E229. RECORD_SET over a linear
field is E228. A linear value still held at return or halt is
E212. A failed open returns a dummy with ok false. The dummy is
still linear and must be closed once. Closing a dummy succeeds.

Allocation counting: heap creation and clone count against the
allocation budget, default 10000000, error R011 when exceeded.
Growth of arrays, maps, and sets counts soft allocations as
documented per operation. The budget matches in the interpreter
and in native binaries. Run with `--stats` to see steps,
allocations, and bytes.

## 7. Control flow patterns

There are no if, while, or for keywords. There are two jumps:

- 501 jumps to an instruction index in the same function.
- 502 pops a bool and jumps if it is false.

There is no jump-if-true. Invert the comparison.

If-else: push the test, 502 to the else part, then part, 501 past
the else part, else part.

While: loop top, push the test, 502 to after the loop, body, 501
back to the loop top.

For: initialize a counter local, then a while loop whose body ends
with the increment. Break is a 501 to after the loop. Continue is
a 501 to the loop top or the increment. Short-circuit and and or
are jumps around the second test.

The checker proves jump targets exist, and that stack depth,
stack types, local types, definite assignment, and ownership
agree where paths merge. A loop that leaves one more value each
time around is rejected before running. Native code turns 501 and
502 into real CPU branches with fixups computed by Machina itself.

Recursion works through CALL (503). Call depth is at most 256
frames in the interpreter and in native code. Deeper recursion
traps R004 instead of crashing the machine stack.

## 8. Complete opcode dictionary

All 236 opcodes. Stack effect is written as `before -> after`,
top of stack rightmost. Operands follow the opcode number in the
instruction. Borrow means the owner stays on the stack below the
result. Native means emit-bin support on linux-arm64, macos-arm64,
windows-x64, and linux-x64, plus emit-asm support where named.
Almost every opcode is native in emit-bin on all four
targets. TLS_CONNECT (963) and TLS_ACCEPT (964) are
native on linux-x64 since iteration 45 and on
macos-arm64 since iteration 46, built with the MacBook
verdict pending, and refuse E300 named on linux-arm64,
windows-x64, and in emit-asm.

#### Constants and stack

| Opcode | Name | Operands / stack | Meaning | Effect | Native |
|---|---|---|---|---|---|
| 101 | PUSH_INT | sign, magnitude ; `-> int` | Push integer. Sign 0 positive, 1 negative. | none | emit-bin all 4; emit-asm yes |
| 102 | PUSH_FLOAT | sign, mantissa, scale ; `-> float` | Push sign x mantissa x 10^-scale. Scale at most 18. | none | emit-bin all 4; emit-asm yes |
| 103 | PUSH_BOOL | 0 or 1 ; `-> bool` | Push boolean. | none | emit-bin all 4; emit-asm yes |
| 104 | PUSH_STRING | length, codepoints ; `-> string` | Push string of the given codepoints. | none | emit-bin all 4; emit-asm yes |
| 105 | POP | `a ->` | Pop and drop. Dropping an owned value frees it. | none | emit-bin all 4; emit-asm yes |
| 106 | DUP | `a -> a a` | Duplicate top. Copy types only; owned values use CLONE. | none | emit-bin all 4; emit-asm yes |
| 107 | SWAP | `a b -> b a` | Swap top two. | none | emit-bin all 4; emit-asm yes |
| 108 | CLONE | `owned -> owned owned` | Clone: deep copy of a string or array. The explicit cost of a second owner. | none | emit-bin all 4; emit-asm E300 |

#### Arithmetic

| Opcode | Name | Operands / stack | Meaning | Effect | Native |
|---|---|---|---|---|---|
| 201 | ADD | `a b -> a+b` | Add. | none | emit-bin all 4; emit-asm yes |
| 202 | SUB | `a b -> a-b` | Subtract. | none | emit-bin all 4; emit-asm yes |
| 203 | MUL | `a b -> a*b` | Multiply. | none | emit-bin all 4; emit-asm yes |
| 204 | DIV | `a b -> a/b` | Divide. Int division truncates toward zero. Division by zero is a runtime error for ints. | none | emit-bin all 4; emit-asm yes |
| 205 | MOD | `a b -> a%b` | Modulo, int only. | none | emit-bin all 4; emit-asm yes |
| 206 | NEG | `a -> -a` | Negate. | none | emit-bin all 4; emit-asm yes |

#### Comparison and logic

| Opcode | Name | Operands / stack | Meaning | Effect | Native |
|---|---|---|---|---|---|
| 301 | EQ | `a b -> bool` | Equal. Same type both sides, not array. | none | emit-bin all 4; emit-asm yes |
| 302 | NE | `a b -> bool` | Not equal. | none | emit-bin all 4; emit-asm yes |
| 303 | LT | `a b -> bool` | Less than. Int or float, same type. | none | emit-bin all 4; emit-asm yes |
| 304 | LE | `a b -> bool` | Less or equal. | none | emit-bin all 4; emit-asm yes |
| 305 | GT | `a b -> bool` | Greater than. | none | emit-bin all 4; emit-asm yes |
| 306 | GE | `a b -> bool` | Greater or equal. | none | emit-bin all 4; emit-asm yes |
| 307 | AND | `a b -> bool` | Logical and. Bools only. | none | emit-bin all 4; emit-asm yes |
| 308 | OR | `a b -> bool` | Logical or. Bools only. | none | emit-bin all 4; emit-asm yes |
| 309 | NOT | `a -> bool` | Logical not. | none | emit-bin all 4; emit-asm yes |

#### Locals

| Opcode | Name | Operands / stack | Meaning | Effect | Native |
|---|---|---|---|---|---|
| 401 | LOAD | slot ; `-> a` | Load the slot. Copy types copy; owned values move out and the slot is empty. | none | emit-bin all 4; emit-asm yes |
| 402 | STORE | slot ; `a ->` | Store into the slot, moving ownership in. A replaced owned value is dropped. | none | emit-bin all 4; emit-asm yes |
| 404 | DROP_LOCAL | slot | Drop the slot's value and empty it. | none | emit-bin all 4; emit-asm yes |

#### Control flow

| Opcode | Name | Operands / stack | Meaning | Effect | Native |
|---|---|---|---|---|---|
| 501 | JMP | target | Jump to instruction index target in this function. | none | emit-bin all 4; emit-asm yes |
| 502 | JMP_IF_FALSE | target ; `bool ->` | Jump if false. | none | emit-bin all 4; emit-asm yes |
| 503 | CALL | function id, arg count ; `args -> result?` | Call. Args pushed in order. Pushes the return value unless void. | none | emit-bin all 4; emit-asm yes |
| 504 | RETURN |  | Return. Stack must hold exactly the return value, or nothing for void. | none | emit-bin all 4; emit-asm yes |
| 505 | HALT |  | Halt the program. Entry function only, empty stack. | none | emit-bin all 4; emit-asm yes |

#### Arrays, strings, builder, records, maps, float arrays

| Opcode | Name | Operands / stack | Meaning | Effect | Native |
|---|---|---|---|---|---|
| 601 | ARRAY_NEW | `int -> array` | New zero-filled int array of the given length. | none | emit-bin all 4; emit-asm E300 |
| 602 | ARRAY_GET | `array int -> array int` | Read element at index. Borrows: the array stays below the result. | none | emit-bin all 4; emit-asm E300 |
| 603 | ARRAY_SET | `array int int -> array` | Write value at index. Borrows: the array stays on the stack. | none | emit-bin all 4; emit-asm E300 |
| 604 | ARRAY_LEN | `array -> array int` | Array length. Borrows. | none | emit-bin all 4; emit-asm E300 |
| 605 | STRING_LEN | `string -> string int` | String length in codepoints. Borrows. | none | emit-bin all 4; emit-asm E300 |
| 606 | STRING_GET | `string int -> string int` | Codepoint at index. Borrows. | none | emit-bin all 4; emit-asm E300 |
| 607 | STRING_CONCAT | `string string -> string` | Concatenate. Consumes both. | none | emit-bin all 4; emit-asm E300 |
| 608 | STRING_PUSH | `string int -> string` | Append one codepoint. Consumes the string. | none | emit-bin all 4; emit-asm E300 |
| 609 | INT_TO_STRING | `int -> string` | Decimal text of an int. | none | emit-bin all 4; emit-asm E300 |
| 610 | BUILDER_NEW | `int -> builder` | New builder with the given byte capacity. | none | emit-bin all 4; emit-asm E300 |
| 611 | BUILDER_PUSH_STRING | `builder string -> builder string` | Append a string. Borrows the string. | none | emit-bin all 4; emit-asm E300 |
| 612 | BUILDER_PUSH_INT | `builder int -> builder` | Append an int in decimal. | none | emit-bin all 4; emit-asm E300 |
| 613 | BUILDER_PUSH_CP | `builder int -> builder` | Append one codepoint. | none | emit-bin all 4; emit-asm E300 |
| 614 | BUILDER_FINISH | `builder -> string` | Finish: the builder allocation becomes the string. | none | emit-bin all 4; emit-asm E300 |
| 615 | ARRAY_PUSH | `array int -> array` | Push, growing capacity by doubling. | none | emit-bin all 4; emit-asm E300 |
| 616 | ARRAY_POP | `array -> array int bool` | Pop. Bool false when empty. | none | emit-bin all 4; emit-asm E300 |
| 617 | ARRAY_SORT | `array -> array` | Sort in place, ascending. | none | emit-bin all 4; emit-asm E300 |
| 620 | RECORD_NEW | shape id ; `fields... -> record` | New record; field values move in, in order. | none | emit-bin all 4; emit-asm E300 |
| 621 | RECORD_GET | field ; `record -> record field` | Copy a copy field out. Borrows the record. Owned fields use RECORD_SPLIT. | none | emit-bin all 4; emit-asm E300 |
| 622 | RECORD_SET | field ; `record value -> record` | Replace a field; the old value is dropped. | none | emit-bin all 4; emit-asm E300 |
| 623 | RECORD_SPLIT | `record -> fields...` | Split: consume the record, move every field out in order. | none | emit-bin all 4; emit-asm E300 |
| 630 | MAP_NEW | `int -> map` | New map with capacity hint. | none | emit-bin all 4; emit-asm E300 |
| 631 | MAP_PUT | `map string int -> map string bool` | Put. Borrows the key. Bool true if replaced. | none | emit-bin all 4; emit-asm E300 |
| 632 | MAP_GET | `map string -> map string int bool` | Get. Bool false if absent, value 0. | none | emit-bin all 4; emit-asm E300 |
| 633 | MAP_REMOVE | `map string -> map string bool` | Remove. Bool true if present. | none | emit-bin all 4; emit-asm E300 |
| 634 | MAP_LEN | `map -> map int` | Entry count. | none | emit-bin all 4; emit-asm E300 |
| 640 | FARRAY_NEW | `int -> float array` | New float array, zero-filled. | none | emit-bin all 4; emit-asm E300 |
| 641 | FARRAY_GET | `float array int -> float array float` | Element at index. Borrows. | none | emit-bin all 4; emit-asm E300 |
| 642 | FARRAY_SET | `float array int float -> float array` | Set element. Borrows. | none | emit-bin all 4; emit-asm E300 |
| 643 | FARRAY_LEN | `float array -> float array int` | Length. Borrows. | none | emit-bin all 4; emit-asm E300 |
| 644 | FARRAY_PUSH | `float array float -> float array` | Push, growing by doubling. | none | emit-bin all 4; emit-asm E300 |
| 645 | FARRAY_POP | `float array -> float array float bool` | Pop. Bool false when empty. | none | emit-bin all 4; emit-asm E300 |

#### String power

| Opcode | Name | Operands / stack | Meaning | Effect | Native |
|---|---|---|---|---|---|
| 650 | STRING_SLICE | `string int int -> string string` | Slice by codepoint range, start then end. Both ends clamp to the string; a reversed range is empty. Never traps for out-of-range indexes. Borrows. | none | emit-bin all 4; emit-asm E300 |
| 651 | STRING_FIND | `string string -> string string int` | Find the needle: first codepoint index, or -1 when absent. An empty needle finds 0. Borrows both. | none | emit-bin all 4; emit-asm E300 |
| 652 | STRING_STARTS_WITH | `string string -> string string bool` | Starts with the needle. An empty needle is true. Borrows both. | none | emit-bin all 4; emit-asm E300 |
| 653 | STRING_ENDS_WITH | `string string -> string string bool` | Ends with the needle. An empty needle is true. Borrows both. | none | emit-bin all 4; emit-asm E300 |
| 654 | STRING_TRIM | `string -> string string` | Trim ASCII whitespace from both ends. Borrows. | none | emit-bin all 4; emit-asm E300 |
| 655 | STRING_UPPER | `string -> string string` | Uppercase ASCII letters only. Borrows. | none | emit-bin all 4; emit-asm E300 |
| 656 | STRING_LOWER | `string -> string string` | Lowercase ASCII letters only. Borrows. | none | emit-bin all 4; emit-asm E300 |
| 657 | STRING_PARSE_INT | `string -> string int bool` | Parse a whole-string decimal int: optional sign, digits only, no spaces. Bool false and value 0 on bad syntax or overflow. Borrows. | none | emit-bin all 4; emit-asm E300 |
| 658 | STRING_PARSE_FLOAT | `string -> string float bool` | Parse a decimal float: optional sign, digits with an optional fraction or a leading dot fraction, optional exponent. The exact spellings `inf`, `-inf`, and `nan` also parse, so 659 output parses back. No spaces, no hex, no underscores. The first 16 significant digits form the mantissa; scaling by powers of ten is one fixed definition on every backend. Overflow is bool false and value 0; underflow is signed zero and bool true. Borrows. | none | emit-bin all 4; emit-asm E300 |
| 659 | FLOAT_TO_STRING | `float -> string` | Float to string, the same exact 15-significant-digit form as print float (702). Consumes the float. | none | emit-bin all 4; emit-asm E300 |
| 660 | STRING_REPEAT | `string int -> string string` | Repeat the string count times. Borrows. A negative count, or a result over 100000000 bytes, traps R017 before allocating. Count zero, or an empty string, gives an empty string. | none | emit-bin all 4; emit-asm E300 |
| 661 | STRING_REPLACE | `string string string -> string string string string` | Replace non-overlapping occurrences of old with new, left to right. Borrows all three. An empty old copies the original. A result over 100000000 bytes traps R017 before allocating. | none | emit-bin all 4; emit-asm E300 |

#### Results

| Opcode | Name | Operands / stack | Meaning | Effect | Native |
|---|---|---|---|---|---|
| 662 | RESULT_OK | `value -> result` | Wrap a data value as an ok result. Consumes the value. | none | emit-bin all 4; emit-asm E300 |
| 663 | RESULT_ERR | value type ; `string -> result` | Wrap an error string as an error result of the named value type. Consumes the string. | none | emit-bin all 4; emit-asm E300 |
| 664 | RESULT_IS_OK | `result -> result bool` | True when the result holds a value. Borrows. | none | emit-bin all 4; emit-asm E300 |
| 665 | RESULT_VALUE | `result -> value` | Take the value out. Traps R031 on an error result. Consumes the result. | none | emit-bin all 4; emit-asm E300 |
| 666 | RESULT_ERROR | `result -> string` | Take the error string out. Traps R031 on an ok result. Consumes the result. | none | emit-bin all 4; emit-asm E300 |
| 667 | RESULT_VALUE_OR | `result value -> value` | The value inside, or the default when the result is an error. The unused side is dropped. Consumes both. | none | emit-bin all 4; emit-asm E300 |

#### Sets

| Opcode | Name | Operands / stack | Meaning | Effect | Native |
|---|---|---|---|---|---|
| 670 | SET_NEW | `int -> set` | New set with capacity hint. Hint 0 to 100000000; outside that range traps R018. | none | emit-bin all 4; emit-asm E300 |
| 671 | SET_ADD | `set int -> set bool` | Add a value. Bool true when newly inserted, false when already present. The set stays below the bool and may move when it grows. | none | emit-bin all 4; emit-asm E300 |
| 672 | SET_REMOVE | `set int -> set bool` | Remove a value. Bool true when it was present. | none | emit-bin all 4; emit-asm E300 |
| 673 | SET_HAS | `set int -> set bool` | Has a value. Borrows the set. | none | emit-bin all 4; emit-asm E300 |
| 674 | SET_LEN | `set -> set int` | Live entry count. Borrows. | none | emit-bin all 4; emit-asm E300 |
| 675 | SET_CLEAR | `set -> set` | Clear every entry, keeping capacity. | none | emit-bin all 4; emit-asm E300 |

#### String maps, string arrays, split and join

| Opcode | Name | Operands / stack | Meaning | Effect | Native |
|---|---|---|---|---|---|
| 680 | SMAP_NEW | `int -> string map` | New string map with capacity hint. Hint 0 to 100000000; outside that range traps R015. | none | emit-bin all 4; emit-asm E300 |
| 681 | SMAP_PUT | `string map string string -> string map string bool` | Put a string value. Borrows map and key, moves the value in. Bool true if replaced; the old value is dropped. | none | emit-bin all 4; emit-asm E300 |
| 682 | SMAP_GET | `string map string -> string map string string bool` | Get a copy of the value. Bool false if absent, value empty string. Borrows map and key. | none | emit-bin all 4; emit-asm E300 |
| 683 | SMAP_REMOVE | `string map string -> string map string bool` | Remove. Bool true if present; the removed value is dropped. | none | emit-bin all 4; emit-asm E300 |
| 684 | SMAP_LEN | `string map -> string map int` | Entry count. Borrows. | none | emit-bin all 4; emit-asm E300 |
| 690 | SARRAY_NEW | `int -> string array` | New empty string array with capacity hint. Hint 0 to the array length limit; outside traps R005. | none | emit-bin all 4; emit-asm E300 |
| 691 | SARRAY_PUSH | `string array string -> string array` | Append a string, growing by doubling. Consumes both. | none | emit-bin all 4; emit-asm E300 |
| 692 | SARRAY_POP | `string array -> string array string bool` | Take the last string out. Bool false when empty, value empty string. Borrows the array. | none | emit-bin all 4; emit-asm E300 |
| 693 | SARRAY_GET | `string array int -> string array string` | Copy of the element at index. Traps R006 out of bounds. Borrows the array. | none | emit-bin all 4; emit-asm E300 |
| 694 | SARRAY_SET | `string array int string -> string array` | Replace the element at index; the old string is dropped. Traps R006 out of bounds. | none | emit-bin all 4; emit-asm E300 |
| 695 | SARRAY_LEN | `string array -> string array int` | Length. Borrows. | none | emit-bin all 4; emit-asm E300 |
| 696 | STRING_SPLIT | `string string -> string string string array` | Split at every delimiter occurrence, left to right, non-overlapping. Borrows both. An empty delimiter gives one piece, the whole string. An empty string gives one empty piece. A trailing delimiter gives a trailing empty piece. | none | emit-bin all 4; emit-asm E300 |
| 697 | STRING_JOIN | `string array string -> string array string string` | Join the pieces with the delimiter between them. Borrows both. An empty array gives the empty string. A result over 100000000 bytes traps R017. | none | emit-bin all 4; emit-asm E300 |

#### Host effects: console, clock, random, input, files

| Opcode | Name | Operands / stack | Meaning | Effect | Native |
|---|---|---|---|---|---|
| 701 | PRINT_INT | console ; `int ->` | Print integer. | console 1 | emit-bin all 4; emit-asm yes |
| 702 | PRINT_FLOAT | console ; `float ->` | Print float in the %.15g form: 15 significant digits, rounded ties to even, trailing zeros stripped, scientific form when the decimal exponent is below -4 or at least 15, exponent written with a sign and at least two digits. Zero keeps its sign. Infinities print `inf` and `-inf`, NaNs print `nan` and `-nan`. Every backend prints byte-identical text. | console 1 | emit-bin all 4; emit-asm yes |
| 703 | PRINT_BOOL | console ; `bool ->` | Print `true` or `false`. | console 1 | emit-bin all 4; emit-asm yes |
| 704 | PRINT_STRING | console ; `string -> string` | Print string. Borrows: the string stays on the stack. | console 1 | emit-bin all 4; emit-asm E300 |
| 705 | PRINT_NEWLINE | console | Print newline. | console 1 | emit-bin all 4; emit-asm yes |
| 706 | CLOCK_MS | clock ; `-> int` | Monotonic clock, milliseconds. The epoch differs by backend and platform; only differences between readings mean anything. | clock 4 | emit-bin all 4; emit-asm E300 |
| 707 | RANDOM_INT | random ; `int -> int` | Random integer in [0, bound). Bound at or below zero traps R008. The interpreter is deterministic, so demo programs reproduce exactly; native code is seeded by the operating system and differs run to run. | random 8 | emit-bin all 4; emit-asm E300 |
| 708 | READ_LINE | input ; `-> string bool` | Read one line. Bool is false at end of input. | input 2 | emit-bin all 4; emit-asm E300 |
| 709 | READ_INT | input ; `-> int bool` | Read one line as an int. Bool is false if unparsable. | input 2 | emit-bin all 4; emit-asm E300 |
| 710 | FILE_OPEN | file ; `string int -> file bool` | Open path, mode 0 read, 1 write, 2 append. Confined: the interpreter to its allow-dir, native code to the current directory subtree always. Bool false on refusal; the file is still linear and must be closed. | file 16 | emit-bin all 4; emit-asm E300 |
| 711 | FILE_READ_LINE | file ; `file -> file string bool` | Read one line. Bool false at end of file. | file 16 | emit-bin all 4; emit-asm E300 |
| 712 | FILE_WRITE_STRING | file ; `file string -> file string bool` | Write a string. Borrows both. | file 16 | emit-bin all 4; emit-asm E300 |
| 713 | FILE_CLOSE | file ; `file -> bool` | Close. Consumes the linear file. | file 16 | emit-bin all 4; emit-asm E300 |
| 714 | ARG_COUNT | `-> int` | Number of user command line arguments. The program name is not counted. | input 2 | emit-bin all 4; emit-asm E300 |
| 715 | ARG_GET | `int -> string bool` | Argument by index, 0 is first. Out of range answers empty and ok false. Invalid UTF-8 becomes the replacement character. | input 2 | emit-bin all 4; emit-asm E300 |
| 716 | ENV_GET | `string -> string bool` | Environment variable by name. Borrows the name. Missing, empty name, embedded NUL, or a name with = answers empty and ok false. No env writing. | input 2 | emit-bin all 4; emit-asm E300 |
| 717 | PRINT_ERR_STRING | `string -> string` | Print string to standard error, no newline added. Borrows. | console 1 | emit-bin all 4; emit-asm E300 |
| 718 | PRINT_ERR_INT | `int ->` | Print integer to standard error, no newline added. | console 1 | emit-bin all 4; emit-asm E300 |
| 719 | DIR_LIST | `string -> string bool` | List a folder inside confinement. Borrows the path. Answer is sorted entry names joined by newline, no trailing newline, dot entries excluded. Caps 100000 entries and 16 MiB of names; over cap answers empty and ok false. | file 16 | emit-bin all 4; emit-asm E300 |
| 720 | FILE_EXISTS | `string -> bool` | True when the confined path exists. Borrows. | file 16 | emit-bin all 4; emit-asm E300 |
| 721 | FILE_IS_DIR | `string -> bool` | True when the confined path is a folder. Borrows. Native code does not follow a final symlink, so a link to a folder answers false there. | file 16 | emit-bin all 4; emit-asm E300 |
| 722 | FILE_SIZE | `string -> int bool` | Size in bytes of a regular file. Borrows. A folder or missing path answers 0 and ok false. | file 16 | emit-bin all 4; emit-asm E300 |
| 723 | MKDIR | `string -> bool` | Create one folder inside confinement. Borrows. False when it exists or the parent is missing. | file 16 | emit-bin all 4; emit-asm E300 |
| 724 | REMOVE_FILE | `string -> bool` | Remove one file inside confinement. Borrows. Refuses folders. | file 16 | emit-bin all 4; emit-asm E300 |
| 725 | RENAME_FILE | `string string -> bool` | Rename inside confinement. Borrows both paths. Refuses when the destination exists; never overwrites. | file 16 | emit-bin all 4; emit-asm E300 |
| 726 | JSON_VALID | `string -> bool` | Strict JSON validity. Borrows. Max 16 MiB, max nesting depth 128. NaN and Infinity are not JSON here. | none | emit-bin all 4; emit-asm E300 |
| 727 | JSON_GET_STRING | `string string -> string bool` | Top level object string value by key. Borrows both. Duplicate keys: first wins. Wrong type or invalid JSON answers empty and ok false. | none | emit-bin all 4; emit-asm E300 |
| 728 | JSON_GET_NUMBER | `string string -> float bool` | Top level object number value by key, as float. Borrows both. Overflow answers 0 and ok false; the text can still be valid JSON. | none | emit-bin all 4; emit-asm E300 |
| 729 | JSON_GET_BOOL | `string string -> bool bool` | Top level object bool value by key: value below ok. Borrows both. | none | emit-bin all 4; emit-asm E300 |
| 730 | JSON_GET_RAW | `string string -> string bool` | Exact source slice of the top level object value by key. Borrows both. Extract nested JSON, then get again inside it. | none | emit-bin all 4; emit-asm E300 |
| 731 | JSON_ARRAY_LEN | `string -> int bool` | Top level array length. Borrows. Not an array answers 0 and ok false. | none | emit-bin all 4; emit-asm E300 |
| 732 | JSON_ARRAY_GET_STRING | `string int -> string bool` | Array string by index. Borrows the JSON. Out of range answers empty and ok false. | none | emit-bin all 4; emit-asm E300 |
| 733 | JSON_ARRAY_GET_NUMBER | `string int -> float bool` | Array number by index, as float. Borrows the JSON. | none | emit-bin all 4; emit-asm E300 |
| 734 | JSON_ARRAY_GET_RAW | `string int -> string bool` | Exact source slice of the array value by index. Borrows the JSON. | none | emit-bin all 4; emit-asm E300 |
| 735 | JSON_ESCAPE | `string -> string` | Quoted, escaped JSON string for the borrowed text. Control characters escape as short forms or unicode escapes; other UTF-8 passes through. | none | emit-bin all 4; emit-asm E300 |
| 736 | DATE_FORMAT_MS | `int -> string bool` | Format epoch milliseconds as UTC ISO text YYYY-MM-DDTHH:MM:SS.sssZ. Years 0000 to 9999. Out of range answers empty and ok false. | none | emit-bin all 4; emit-asm E300 |
| 737 | DATE_PARSE_MS | `string -> int bool` | Parse YYYY-MM-DD, YYYY-MM-DDTHH:MM:SSZ, or with .sss before Z, to epoch milliseconds. Borrows. Invalid dates, including 2023-02-29, answer 0 and ok false. No leap second. | none | emit-bin all 4; emit-asm E300 |
| 738 | DATE_WEEKDAY | `int -> int` | Weekday of epoch milliseconds in UTC: 0 Sunday to 6 Saturday. | none | emit-bin all 4; emit-asm E300 |
| 739 | DATE_DAYS_BETWEEN | `int int -> int` | Whole days from the first epoch millisecond value to the second, floor division, so a negative partial day counts as -1. | none | emit-bin all 4; emit-asm E300 |
| 740 | UNIX_TIME_S | `-> int` | Current Unix time in seconds. | clock 4 | emit-bin all 4; emit-asm E300 |

#### Conversion

| Opcode | Name | Operands / stack | Meaning | Effect | Native |
|---|---|---|---|---|---|
| 801 | INT_TO_FLOAT | `int -> float` | Convert. | none | emit-bin all 4; emit-asm yes |
| 802 | FLOAT_TO_INT | `float -> int` | Convert, truncating toward zero. Out of range is a runtime error. | none | emit-bin all 4; emit-asm yes |

#### Contracts and refinement

| Opcode | Name | Operands / stack | Meaning | Effect | Native |
|---|---|---|---|---|---|
| 810 | ASSERT | `bool ->` | Assert. Traps if false. Provably false is a check error. | none | emit-bin all 4; emit-asm yes |
| 811 | REQUIRE | `bool ->` | Require: entry contract, traps blaming the caller. | none | emit-bin all 4; emit-asm yes |
| 812 | ENSURE | `bool ->` | Ensure: exit contract, traps blaming the function. | none | emit-bin all 4; emit-asm yes |
| 813 | REFINE_RANGE | lo sign, lo, hi sign, hi ; `int -> int` | Refine to a range. Traps outside; a known value outside is a check error. | none | emit-bin all 4; emit-asm yes |
| 814 | CHECK_RANGE | lo sign, lo, hi sign, hi ; `int -> int bool` | Check a range without trapping. | none | emit-bin all 4; emit-asm yes |

#### Math

| Opcode | Name | Operands / stack | Meaning | Effect | Native |
|---|---|---|---|---|---|
| 820 | ABS_INT | `int -> int` | Absolute value. The smallest int traps R003. | none | emit-bin all 4; emit-asm E300 |
| 821 | ABS_FLOAT | `float -> float` | Absolute value. | none | emit-bin all 4; emit-asm E300 |
| 822 | MIN_INT | `int int -> int` | Smaller int. | none | emit-bin all 4; emit-asm E300 |
| 823 | MAX_INT | `int int -> int` | Larger int. | none | emit-bin all 4; emit-asm E300 |
| 824 | MIN_FLOAT | `float float -> float` | Smaller float. NaN propagates. | none | emit-bin all 4; emit-asm E300 |
| 825 | MAX_FLOAT | `float float -> float` | Larger float. NaN propagates. | none | emit-bin all 4; emit-asm E300 |
| 826 | FLOOR | `float -> float` | Floor, toward negative infinity. | none | emit-bin all 4; emit-asm E300 |
| 827 | CEIL | `float -> float` | Ceil, toward positive infinity. | none | emit-bin all 4; emit-asm E300 |
| 828 | ROUND | `float -> float` | Round, half away from zero. | none | emit-bin all 4; emit-asm E300 |
| 829 | TRUNC | `float -> float` | Truncate toward zero. | none | emit-bin all 4; emit-asm E300 |
| 830 | SQRT | `float -> float` | Square root. Negative gives NaN. | none | emit-bin all 4; emit-asm E300 |
| 831 | SIN | `float -> float` | Sine, radians. | none | emit-bin all 4; emit-asm E300 |
| 832 | COS | `float -> float` | Cosine, radians. | none | emit-bin all 4; emit-asm E300 |
| 833 | ATAN2 | `float float -> float` | Atan2 of y then x, radians, IEEE quadrant and signed-zero rules. | none | emit-bin all 4; emit-asm E300 |
| 834 | EXP | `float -> float` | Exponential. Overflow infinity, underflow zero. | none | emit-bin all 4; emit-asm E300 |
| 835 | LOG | `float -> float` | Natural logarithm. Zero gives -inf, negative gives NaN. | none | emit-bin all 4; emit-asm E300 |
| 836 | POW | `float float -> float` | Power, base then exponent. Negative base with a non-integer exponent gives NaN. | none | emit-bin all 4; emit-asm E300 |

#### Statistics

Statistics borrow the array. Undefined answers value 0 and ok
false. Empty is undefined for every statistic. Any NaN element
is undefined. Infinity rules, two-pass variance, sorted copies,
percentile interpolation, and mode ties are defined in chapter
12. Effect none for every row. Native emit-bin all 4; emit-asm
E300 for every row.

| Opcode | Name | Operands / stack | Meaning |
|---|---|---|---|
| 840 | FARRAY_SUM | `farray -> farray float bool` | Sum in index order. |
| 841 | FARRAY_MEAN | `farray -> farray float bool` | Mean. Refuses infinity. |
| 842 | FARRAY_MIN | `farray -> farray float bool` | Smallest value. |
| 843 | FARRAY_MAX | `farray -> farray float bool` | Largest value. |
| 844 | FARRAY_RANGE | `farray -> farray float bool` | Largest minus smallest. |
| 845 | FARRAY_VAR_POP | `farray -> farray float bool` | Population variance, two-pass. Refuses infinity. |
| 846 | FARRAY_VAR_SAMPLE | `farray -> farray float bool` | Sample variance, two-pass, needs 2 or more. Refuses infinity. |
| 847 | FARRAY_STD_POP | `farray -> farray float bool` | Population standard deviation. Refuses infinity. |
| 848 | FARRAY_STD_SAMPLE | `farray -> farray float bool` | Sample standard deviation, needs 2 or more. Refuses infinity. |
| 849 | FARRAY_MEDIAN | `farray -> farray float bool` | Median, percentile 50, sorted copy counts one allocation. |
| 850 | FARRAY_PERCENTILE | `farray float -> farray float bool` | Percentile, percent on stack 0 to 100, linear interpolation, sorted copy counts one allocation. |
| 851 | FARRAY_MODE | `farray -> farray float bool` | Smallest most frequent value, sorted copy counts one allocation. |
| 852 | FARRAY_CORRELATION | `farray farray -> farray farray float bool` | Correlation of xs and ys. Unequal lengths or zero variance answer ok false. Refuses infinity. |
| 853 | FARRAY_REGRESSION | `farray farray -> farray farray float float bool` | Regression of ys on xs: slope, intercept, ok. Refuses infinity. |
| 854 | ARRAY_SUM | `array -> array int bool` | Int sum, checked, overflow answers ok false. |
| 855 | ARRAY_MEAN | `array -> array float bool` | Int mean as float, converted and added in index order. |
| 856 | ARRAY_MIN | `array -> array int bool` | Smallest int. |
| 857 | ARRAY_MAX | `array -> array int bool` | Largest int. |
| 858 | ARRAY_RANGE | `array -> array int bool` | Int range, checked, overflow answers ok false. |

#### Calculus

Calculus names a function by number. The checker proves the
signature and callee effects, like CALL. Native code calls the
real function. Effect is the callee declared effects, declared
by the caller. Native emit-bin all 4; emit-asm E300 for every
row. Definitions, step size, bounds, and accuracy are in
chapter 12.

| Opcode | Name | Operands / stack | Meaning |
|---|---|---|---|
| 860 | DERIVATIVE | function id ; `float -> float` | Derivative at x by central difference. Callee is float to float. |
| 861 | PARTIAL | function id ; `farray int -> farray float bool` | Partial derivative at a point along one coordinate. Borrows the point, clones it per evaluation. Bad index answers ok false. Callee is float array to float. |
| 862 | GRADIENT | function id ; `farray -> farray farray bool` | Gradient at a point, owned float array below ok. Borrows the point. Empty point gives empty gradient, ok true. |
| 863 | INTEGRAL | function id ; `float float int -> float bool` | Simpson integral from a to b, steps even 2 to 1000000, finite bounds, else ok false with zero evaluations. |
| 864 | ROOT | function id ; `float float -> float bool` | Bisection root between a and b, 200 iterations. No sign change answers ok false. |
| 865 | MINIMIZE | function id ; `float float -> float bool` | Golden section minimum point between a and b, 200 iterations. Local bracket, not a global proof. |


#### Graphics and window

| Opcode | Name | Operands / stack | Meaning | Effect | Native |
|---|---|---|---|---|---|
| 901 | GFX_NEW | `int int -> framebuffer bool` | New framebuffer, width then height. Each side 1 to 4096, at most 16777216 pixels. A refused size returns a zero dummy and ok false; drawing on it does nothing, reading gives -1, saving fails. Pixels start black. | graphics 32 | emit-bin all 4; emit-asm E300 |
| 902 | GFX_CLEAR | `framebuffer int -> framebuffer` | Clear to a color. | graphics 32 | emit-bin all 4; emit-asm E300 |
| 903 | GFX_SET | `framebuffer int int int -> framebuffer` | Set pixel at x, y to a color. Clipped. | graphics 32 | emit-bin all 4; emit-asm E300 |
| 904 | GFX_RECT | `framebuffer int int int int int -> framebuffer` | Fill rectangle x, y, width, height, color. Clipped; width or height at or below zero draws nothing. | graphics 32 | emit-bin all 4; emit-asm E300 |
| 905 | GFX_LINE | `framebuffer int int int int int -> framebuffer` | Line x0, y0, x1, y1, color, Bresenham. Clipped. | graphics 32 | emit-bin all 4; emit-asm E300 |
| 906 | GFX_DISC | `framebuffer int int int int -> framebuffer` | Filled disc, center x, y, radius, color. Radius below zero draws nothing; radius zero draws the center pixel. Clipped. | graphics 32 | emit-bin all 4; emit-asm E300 |
| 907 | GFX_GET | `framebuffer int int -> framebuffer int` | Pixel color at x, y, or -1 outside. Borrows. | graphics 32 | emit-bin all 4; emit-asm E300 |
| 908 | GFX_WIDTH | `framebuffer -> framebuffer int` | Width. Borrows. | graphics 32 | emit-bin all 4; emit-asm E300 |
| 909 | GFX_HEIGHT | `framebuffer -> framebuffer int` | Height. Borrows. | graphics 32 | emit-bin all 4; emit-asm E300 |
| 910 | GFX_SAVE_PPM | `framebuffer string -> framebuffer string bool` | Save as binary PPM (P6) at path. Borrows both. Needs graphics and file effects. Bool false on refusal, including a dummy framebuffer. | graphics 32 + file 16 | emit-bin all 4; emit-asm E300 |
| 911 | GFX_BLIT | `framebuffer framebuffer int int -> framebuffer framebuffer` | Copy the source picture onto the destination at x, y. Borrows the source. Clipped. | graphics 32 | emit-bin all 4; emit-asm E300 |
| 912 | GFX_WINDOW_OPEN | `string int int -> string window bool` | Open a window with title, width, height. Borrows the title. Each side 64 to 4096, at most 16777216 pixels, one window at a time. A refused size, a second window, no display, or a failed open returns a dummy window and ok false; the dummy must still be closed once. Interpreter and native emit-bin on macOS, Linux, and Windows; emit-asm refuses window opcodes by name (E300). | graphics 32 | emit-bin all 4; emit-asm E300 |
| 913 | GFX_PRESENT | `window framebuffer -> window framebuffer bool` | Present the picture in the window, scaling it to the window size, and pump operating system events. Borrows both. Bool false when the window is a dummy, already closed, or the user closed it. | graphics 32 | emit-bin all 4; emit-asm E300 |
| 914 | GFX_POLL_KEY | `window -> window int bool` | Poll one key without blocking. Borrows the window. Key and ok true when a key was waiting; -1 and ok false when none was, or the window is a dummy or closed. Key numbers: escape 27, return 13, tab 9, backspace 8, space 32, letters and digits as lowercase ASCII, left arrow 1001, right arrow 1002, up arrow 1003, down arrow 1004, any other key 0. | graphics 32 | emit-bin all 4; emit-asm E300 |
| 915 | GFX_WINDOW_CLOSE | `window -> bool` | Close the window, consuming it exactly once. Closing a dummy succeeds. | graphics 32 | emit-bin all 4; emit-asm E300 |
| 916 | GFX_SLEEP_MS | `int ->` | Sleep that many milliseconds, clamped to 0 to 60000. Needs the graphics effect, so a frame loop declares one permission for window, present, keys, and pacing. | graphics 32 | emit-bin all 4; emit-asm E300 |

#### Audio

| Opcode | Name | Operands / stack | Meaning | Effect | Native |
|---|---|---|---|---|---|
| 920 | AUDIO_OPEN | `int int -> audio bool` | Open the audio device at a sample rate and channel count. Rate 8000 to 192000, channels 1 or 2, one device at a time. A refused rate or channel count, a second device, no device, or a failed open returns a dummy device and ok false; the dummy must still be closed once. | audio 128 | emit-bin all 4; emit-asm E300 |
| 921 | AUDIO_WRITE | `audio array -> audio array int` | Queue samples from the array, borrows both. Whole frames only: array length divided by channels, a trailing sample ignored. Each sample clamps to -32768 to 32767. Never blocks; answers frames accepted. Dummy answers 0. | audio 128 | emit-bin all 4; emit-asm E300 |
| 922 | AUDIO_SPACE | `audio -> audio int` | Free frames in the queue. Borrows. Dummy answers 0. The exact number is the backend queue room, not a promise across platforms. | audio 128 | emit-bin all 4; emit-asm E300 |
| 923 | AUDIO_CLOSE | `audio -> bool` | Close, consuming the device exactly once. Waits for queued sound to finish first, bounded. Closing a dummy succeeds. | audio 128 | emit-bin all 4; emit-asm E300 |
| 924 | AUDIO_TONE | `audio int int int -> audio bool` | Queue a generated sine tone: frequency hertz, milliseconds, volume permille. Borrows the device. Frequency clamps to 20 to 20000 and to half the sample rate, length to 0 to 10000 milliseconds, volume to 0 to 1000. The tone fades in and out over the first and last 5 milliseconds, or half the tone when shorter, so it does not click. Stereo duplicates the sample to both channels. True only when every frame was queued; dummy answers false. A zero-length tone on a real device answers true. | audio 128 | emit-bin all 4; emit-asm E300 |

#### Concurrency: threads and channels

| Opcode | Name | Operands / stack | Meaning | Effect | Native |
|---|---|---|---|---|---|
| 930 | THREAD_SPAWN | function, argc ; `args... -> thread bool` | Start the function on a new operating system thread, moving the arguments in. Checker proves signature, sendable arguments, spawned effects subset of spawner effects, sendable result. Ok false when the 64 live thread limit is reached or the operating system refuses; arguments are dropped and the dummy handle must still be joined once. | concurrency 256 | emit-bin all 4; emit-asm E300 |
| 931 | THREAD_JOIN | `thread -> result bool` | Wait for the thread, consume the handle. Result omitted when void. A trapped thread answers a dummy zero result and ok false; the process and other threads carry on. | concurrency 256 | emit-bin all 4; emit-asm E300 |
| 932 | CHAN_NEW | element type token ; `int -> send-end recv-end` | New bounded channel, capacity 1 to 1024, outside traps R030. Over 1024 live channels, both ends are dummy closed ends. | concurrency 256 | emit-bin all 4; emit-asm E300 |
| 933 | CHAN_SEND | `send-end value -> send-end bool` | Move the value in, waiting while full. Borrows the end. Ok false when either end is closed; the value is dropped either way. | concurrency 256 | emit-bin all 4; emit-asm E300 |
| 934 | CHAN_RECV | `recv-end -> recv-end value bool` | Move the next value out in send order, waiting while empty and the send end is open. Borrows the end. Closed and drained answers a dummy value and ok false. | concurrency 256 | emit-bin all 4; emit-asm E300 |
| 935 | CHAN_TRY_SEND | `send-end value -> send-end bool` | Like CHAN_SEND, never waits. Full or closed answers ok false and drops the value. | concurrency 256 | emit-bin all 4; emit-asm E300 |
| 936 | CHAN_TRY_RECV | `recv-end -> recv-end value bool` | Like CHAN_RECV, never waits. Empty answers a dummy value and ok false. | concurrency 256 | emit-bin all 4; emit-asm E300 |
| 937 | CHAN_CLOSE_SEND | `send-end ->` | Close the send end, consuming it. The receiver drains queued values, then sees closed. Wakes waiters. | concurrency 256 | emit-bin all 4; emit-asm E300 |
| 938 | CHAN_CLOSE_RECV | `recv-end ->` | Close the receive end, consuming it. Waiting senders wake and answer ok false. | concurrency 256 | emit-bin all 4; emit-asm E300 |
| 939 | THREAD_SLEEP_MS | `int ->` | Sleep the current thread, clamped to 0 to 60000 milliseconds. | concurrency 256 | emit-bin all 4; emit-asm E300 |
| 940 | THREAD_YIELD | | Offer the processor to other threads. | concurrency 256 | emit-bin all 4; emit-asm E300 |

#### Locked network: TCP, UDP, and TLS

| Opcode | Name | Operands / stack | Meaning | Effect | Native |
|---|---|---|---|---|---|
| 950 | NET_CONNECT | `string int -> connection bool` | Connect plain TCP to the host and port, only when the runner granted that exact host, port, and protocol with `--allow-net tcp:HOST:PORT` and effect 64 is granted. The grant is checked before DNS or any socket. Refused, timed out, or failed answers a dummy connection and ok false. Port 0 is refused, except the ephemeral self-connect rule in chapter 25. | network 64 | emit-bin all 4; emit-asm E300 |
| 951 | NET_LISTEN | `string int -> listener bool` | Listen on the host and port, plain TCP under `--allow-listen tcp:HOST:PORT` or encrypted TLS under `--allow-listen tls:HOST:PORT`, only when the runner granted that exact host, port, and protocol and effect 64 is granted. Both tcp and tls grants for one host and port are ambiguous and refused. Port 0 asks the operating system for a free port, only under a port 0 grant. Refused or failed answers a dummy listener and ok false. | network 64 | emit-bin all 4 for plain TCP; emit-asm E300 |
| 952 | NET_ACCEPT | `listener -> listener connection bool` | Wait up to 5 seconds for the next plain connection on a plain listener. Borrows the listener. On a TLS listener it fails closed. Timeout or failure answers a dummy connection and ok false. | network 64 | emit-bin all 4; emit-asm E300 |
| 953 | NET_READ | `connection int -> connection string bool` | Read up to the given byte count, 1 to 65536. Borrows the connection. End of stream, timeout after 5 seconds, error, or a bad count answers an empty string and ok false. | network 64 | emit-bin all 4; emit-asm E300 |
| 954 | NET_WRITE | `connection string -> connection int bool` | Write all string bytes, looping over partial writes, bounded by a 5 second write timeout. Borrows the connection, consumes the string, answers bytes written and ok. A write past the per-connection byte cap writes nothing and answers 0 and ok false. | network 64 | emit-bin all 4; emit-asm E300 |
| 955 | NET_CLOSE_CONN | `connection -> bool` | Close, consuming the connection exactly once. Closing a dummy succeeds. | network 64 | emit-bin all 4; emit-asm E300 |
| 956 | NET_CLOSE_LISTENER | `listener -> bool` | Close, consuming the listener exactly once. Closing a dummy succeeds. | network 64 | emit-bin all 4; emit-asm E300 |
| 957 | NET_LISTENER_PORT | `listener -> listener int` | Bound port of the listener. Borrows. Dummy answers 0. | network 64 | emit-bin all 4; emit-asm E300 |
| 958 | UDP_BIND | `string int -> connection bool` | Bind a UDP socket on the host and port, only under a `--allow-listen udp:HOST:PORT` grant and effect 64. Port 0 is ephemeral under a port 0 grant; read it with UDP_PORT. Refused answers a dummy and ok false, no socket, no datagram. | network 64 | emit-bin all 4; emit-asm E300 |
| 959 | UDP_CONNECT | `string int -> connection bool` | Connect a UDP socket to one peer, only under a `--allow-net udp:HOST:PORT` grant and effect 64. A port 0 grant reaches only a live UDP bind from this same run. | network 64 | emit-bin all 4; emit-asm E300 |
| 960 | UDP_SEND | `connection string -> connection int bool` | Send one datagram, at most 16384 bytes; larger writes nothing and answers 0 and ok false. Borrows the socket, consumes the string. A bound socket replies to the last sender and connects to it; with no sender yet it answers ok false. | network 64 | emit-bin all 4; emit-asm E300 |
| 961 | UDP_RECV | `connection int -> connection string bool` | Receive one datagram up to the given byte count, 1 to 65536, waiting up to 5 seconds. The sender is remembered for reply. A datagram larger than the count is truncated by the operating system. Timeout or error answers empty and ok false. | network 64 | emit-bin all 4; emit-asm E300 |
| 962 | UDP_PORT | `connection -> connection int` | Bound local port of a UDP socket. Borrows. Dummy answers 0. | network 64 | emit-bin all 4; emit-asm E300 |
| 963 | TLS_CONNECT | `string int -> connection bool` | Connect encrypted TLS to the host and port, only when the runner granted that exact host, port, and protocol with `--allow-net tls:HOST:PORT` and effect 64 is granted. Certificate chain, expiry, and hostname verification are mandatory and complete, with no insecure bypass. Read, write, and close with NET_READ (953), NET_WRITE (954), and NET_CLOSE_CONN (955). Ungranted, unverified, or failed answers a dummy connection and ok false, sends no program bytes, and names the reason on stderr for the runner. Linux interpreter through OpenSSL, macOS interpreter through SecureTransport (proved on a real Mac on 2027-01-01), and Windows interpreter through Schannel, all loaded at run time; Windows proved on a GitHub Actions Windows runner on 2027-01-01, commit f020b6ec, both jobs green. Native linux-x64, iteration 45, emits a dynamic ELF needing libc.so.6 only, importing dlopen and dlsym only, resolving OpenSSL at run time, IP literal hosts only, hostname refused honestly, missing OpenSSL fails closed never plain. Native macos-arm64, iteration 46, binds dlopen and dlsym only from libSystem, resolves SecureTransport and Security from fixed framework paths at run time, IP literal hosts only, missing framework or symbol fails closed never plain; built, MacBook verdict pending, prove with make native-tls-mac-test. Native windows-x64, iteration 47, emits a PE importing kernel32, ws2_32, and bcrypt only, loads secur32, crypt32, ncrypt, and advapi32 at run time through LoadLibraryA and GetProcAddress, Schannel with manual chain, expiry, and IP SAN verification, narrow runner --tls-ca anchor rule, no SNI for an IP literal, ALPN http/1.1, TLS 1.2 floor, IP literal hosts only, hostname refused honestly, missing DLL or symbol fails closed never plain; built, GitHub Actions verdict pending, prove with tests/windows-tls-check.py on Windows. | network 64 | emit-bin linux-x64, macos-arm64, and windows-x64, linux-arm64 E300 named; emit-asm E300 |
| 964 | TLS_ACCEPT | `listener -> listener connection bool` | Accept one encrypted TLS connection on a TLS listener made by NET_LISTEN under an exact `--allow-listen tls:HOST:PORT` grant, completing the server handshake inside 5 seconds before the program sees the connection. Runner `--tls-cert FILE` and `--tls-key FILE` together supply the certificate; the key never enters the program. TLS 1.3 preferred, TLS 1.2 floor, authenticated encryption with forward secrecy only, ALPN http/1.1, no renegotiation, no session tickets, SNI ignored, no client certificate requested. Plain TCP, a plain listener, timeout, or handshake failure answers a dummy connection and ok false, no plaintext read or sent. Linux interpreter through OpenSSL and macOS through SecureTransport, both loaded at run time, identity built in memory from PEM files on macOS with no keychain and on Windows as an NCrypt import under a random name in the machine key store, finalized, deleted on close, because Schannel runs as SYSTEM and cannot use an ephemeral key or a user store key for server credentials, administrator rights may be required for the Windows TLS server identity with a logged user store fallback, and a crash can orphan the named key; Credential acquire tries SCH_CREDENTIALS version 5 with TLS parameters disabling everything below TLS 1.2, then version 5 plain, then legacy version 4, then a PFX re-import route, then for RSA keys a legacy CryptoAPI machine container route, each form logged with its status and the winning form cached. Allow-export is set on the named key before finalize, because setting it after finalize is refused; that is the honest export window: if a direct form wins, the named key stays exportable in its store until deleted on close, and if the PFX or CryptoAPI route wins, the direct key is deleted at once. The PFX export uses a random password, blob and password are wiped, the imported key is set non-exportable, a persisted imported key is deleted on close, and the CryptoAPI container is random-named and deleted on close. Windows server built iteration 44, proved in the GitHub Actions Windows run 2027-01-02, never plain. Native linux-x64, iteration 45, emits a dynamic ELF needing libc.so.6 only, importing dlopen and dlsym only, resolving OpenSSL at run time, IP literal hosts only, missing OpenSSL fails closed never plain. Native macos-arm64, iteration 46, binds dlopen and dlsym only from libSystem, resolves SecureTransport and Security from fixed framework paths at run time, builds the identity in memory with no keychain, IP literal hosts only, missing framework or symbol fails closed never plain; built, MacBook verdict pending, prove with make native-tls-mac-test. Native windows-x64, iteration 47, emits a PE importing kernel32, ws2_32, and bcrypt only, loads secur32, crypt32, ncrypt, and advapi32 at run time through LoadLibraryA and GetProcAddress, Schannel with manual chain, expiry, and IP SAN verification, narrow runner --tls-ca anchor rule, no SNI for an IP literal, ALPN http/1.1, TLS 1.2 floor, IP literal hosts only, hostname refused honestly, missing DLL or symbol fails closed never plain; built, GitHub Actions verdict pending, prove with tests/windows-tls-check.py on Windows. | network 64 | emit-bin linux-x64, macos-arm64, and windows-x64, linux-arm64 E300 named; emit-asm E300 |
## 9. The checker

Machina code is written by machines and read by no human, so the
checker is the safety net. It runs before sealing and before
running. A program that fails a check does not run and cannot be
sealed. The verdict is complete and fast: types, ownership, what a
function touches, and the contracts between functions, all before
the program runs at all.

What is checked:

1. Form. Source is digits and whitespace only. The header, shape
   and function markers, counts, and instruction operands parse
   exactly, with nothing left over. Packed form parses strictly:
   canonical varints only, no truncation, no token floods.
2. Integrity. The SHA-256 seal covers the header fields and every
   number after them. One changed digit fails with E100. Sealing
   runs the rest of the check first, so a sealed program is a
   checked program. The seal is integrity, not author
   authenticity: anyone can reseal a changed program.
3. Types on every path. The checker walks every reachable path
   through every function, tracking the type of every stack slot
   and local. Mixed arithmetic, printing the wrong type, storing
   a bool into an int local: all rejected before run time.
4. Stack shape. Where paths merge, stack depth and types must
   agree. A loop that grows the stack each time around is
   rejected, not discovered in production.
5. Definite assignment. A local may be read only if written on
   every path to the read.
6. Declared effects. Each host operation needs its effect
   declared. A caller must declare every effect its callees use.
7. Call contracts. The callee exists, argument count matches,
   argument types match in order.
8. Returns. Void returns with an empty stack. A value function
   returns with exactly one value of the declared type. Every
   function has a reachable return or halt. Control never falls
   off the end.
9. Ownership and linear discipline, as in chapter 6.
10. Ranges. Signs and bools are 0 or 1. Jump targets are inside
    the function. Slots exist. String codepoints are valid
    Unicode. Effect masks use only known effects. Shape and field
    references exist.
11. Contracts and refinement. ASSERT (810), REQUIRE (811), and
    ENSURE (812) take a bool. REQUIRE is an entry contract and
    blames the caller. ENSURE is an exit contract and blames the
    function. REFINE_RANGE (813) traps outside its range.
    CHECK_RANGE (814) answers a bool. The checker tracks known
    constants through arithmetic, comparisons, logic, locals, and
    path merges. A constant survives a merge only if both paths
    agree. A literal outside its range, a provably false contract,
    and literal division by zero are check errors. Unknown values
    trap at run time. Contracts are not proofs.
12. A wrong opcode number is refused with the nearest valid
    number and name. The suggestion is never applied silently.
13. Modules. At link time every module seal is verified, only
    exported functions and shapes can be imported, private
    access is refused by name, and then this whole checker runs
    on the merged program, effects across module boundaries
    included. Chapter 23.

Unreachable instructions produce a warning, not an error.

### 9.1 Incremental checking

Iteration 32. The edit loop edits one function and rechecks, so
a function check that passed is cached and reused while nothing
it depended on has changed. The cache key covers the function
itself (id, signature, effects, locals, every instruction),
the signatures of every function it calls, spawns, or hands to
calculus, and every record shape it can touch, closed through
shape fields. A body-only edit rechecks that function and
reuses its callers. A signature edit rechecks its direct
callers. A shape edit rechecks the functions that can touch
that shape. Nothing else is rechecked.

The cache is an optimization, never an authority. The seal is
verified before the cache is read. Only passes are cached, so
failures always recheck and error messages stay exact. Entries
are authenticated with an HMAC key in the user cache
directory, so a planted cache file cannot forge a pass. The
cache is sharded into 256 files by key prefix and a check
loads only the shards its functions hash to. A corrupt line
discards its shard, an entry that fails authentication is
dropped, and in both cases the function is checked in full. Cached facts are the verdict,
the proved slot types, the max stack depth, and the
unreachable-instruction warnings, restored exactly.

Location: `$MACHINA_CACHE_DIR`, else `$XDG_CACHE_HOME/machina`,
else `$HOME/.cache/machina`. Flags: `--cache-dir DIR` moves
it, `--no-cache` or `MACHINA_NO_CACHE=1` disables it, and
`--check-stats` prints how many functions were rechecked and
how many were reused. It applies wherever the checker runs:
check, verify, run, seal, explain, pack, emit, and the merged
program at link time, manifest included.

Measured on a generated program of 101 functions and 50005
instructions, median of 9 runs: full check with `--no-cache`
about 29 ms, all reused about 21 ms, one-function edit about
21 ms with 1 rechecked and 100 reused. Honest reading: at
this size lexing, parsing, seal hashing, and key hashing are
most of the remaining time, so the win is about 1.4 times, not
100 times. The reuse counts are the proof it works; the time
win grows with checker-heavy functions and program size.

What is not checked yet, honestly: full refinement types beyond
ranges, property-based tests inside the language, and model
checking. These are roadmap items.

## 10. Error codes

Parse and form errors are E0xx. Checker errors are E1xx and E2xx.
Native emission errors are E300 to E303. Module, manifest, and
link errors are E310 to E329. Concurrency checker errors are
E330 to E339. Network checker errors are E340 to E345. Data checker errors
for results, string maps, string arrays, split, and join are
E346 to E363. Runtime errors are R0xx. The
message names the function, instruction index, and opcode when it
can. Error messages report numbers and never echo raw untrusted
bytes.

### 10.1 Checker and form errors

| Code | Meaning |
|---|---|
| E001 | Source contains a character that is not a digit or whitespace. |
| E002 | A number is too large. |
| E003 to E008 | File or token limits exceeded, or a packed program is truncated, non-canonical, or sealed in the wrong form. File limit 64 MiB, token limit 2000000. |
| E010 to E027 | Header, shape, function, or instruction structure is wrong: missing numbers, unknown opcode with nearest valid number named, duplicate function, bad type or effect numbers, extra numbers after the last function, missing entry function. |
| E100 | Seal mismatch. The program changed after sealing, or was never sealed. |
| E101 to E103 | Paths disagree: stack depth, stack type, or a local type differs between paths. |
| E110 to E111 | Stack too deep, or stack underflow. |
| E120 | A host effect is used without being declared. |
| E130 to E133 | Bad literal: sign, integer magnitude, float scale, or bool out of range. |
| E140 to E144 | Arithmetic, equality, comparison, or logic on wrong types. Float modulo is rejected here. |
| E150 to E152 | Local does not exist, may be read before written, or stored with the wrong type. |
| E160 to E161 | Jump target outside the function, or conditional jump on a non-bool. |
| E170 to E173 | Call to unknown function, wrong argument count, undeclared callee effects, or wrong argument type. |
| E180 to E187 | Return shape wrong, HALT outside the entry function, control falls off the end, no reachable exit, bad entry function. |
| E190 to E198 | Array, string, print, random, or conversion on wrong types. |
| E200 | The program declares effects this run did not grant. Refused before running. |
| E210 to E214 | Ownership: DUP of an owned value, CLONE of a copy type, owned local still held at return or halt, ownership disagreement between paths, use after move or drop. |
| E215 to E227 | String building, builder, and record operations on wrong types, unknown shape, field type mismatch, or copying an owned field out. |
| E228 to E233 | Linear value discarded, cloned, or set over; input and file operations on wrong types. |
| E234 to E246 | Array, map, and float array operations on wrong types. |
| E247 to E253 | Contract and range operations on wrong types, bad range operands, provably false contract, division by a literal zero, known value outside a refined range. |
| E254 to E259 | Graphics operations on wrong types: framebuffer creation, drawing, pixel read, size read, save, and blit. |
| E260 to E264 | Window operations on wrong types: open, present, poll key, close, and sleep. |
| E265 to E269 | Audio operations on wrong types: open, write, space, close, and tone. |
| E270 | Slice on wrong types. |
| E271 | Find, starts-with, or ends-with on wrong types. |
| E272 | Trim, upper, or lower on wrong types. |
| E273 | Parse int or parse float on wrong types. |
| E274 | Float-to-string on wrong types. |
| E275 | Repeat on wrong types. |
| E276 | Replace on wrong types. |
| E277 | Set creation on wrong types. |
| E278 | Set add, remove, or has on wrong types. |
| E279 | Set length on wrong types. |
| E280 | Set clear on wrong types. |
| E281 | Int absolute value on wrong types. |
| E282 | Int min or max on wrong types. |
| E283 | Unary float math on wrong types. |
| E284 | Binary float math on wrong types. |
| E285 | Float array statistic on a non-float-array. |
| E286 | Percentile needs a float array and a float percent. |
| E287 | Correlation or regression needs two float arrays. |
| E288 | Int array statistic on a non-int-array. |
| E289 | Calculus names a function that does not exist. |
| E290 | Calculus target signature wrong for the instruction. |
| E291 | Calculus callee effects not declared by the caller. |
| E292 | Calculus stack arguments have the wrong types. |
| E300 | Native emission does not support this opcode. The opcode is named. Emit-asm refuses heap, host, string power, set, math, window, and audio opcodes this way. |
| E301 | Too many parameters for native emission. Emit-bin and emit-asm support at most 8 parameters. |
| E302 | Unknown native target. The supported targets are named. |
| E303 | Program too large for the native format, or an internal label, branch, or import fixup is out of range. |
| E310 | Module file form is wrong: not a 1002 module, bad export or import list, or the body does not parse. |
| E311 | Module counts out of range: functions, shapes, exports, or imports. |
| E312 | Duplicate export or import, or an import placeholder collides with a function the module defines. |
| E313 | Export of a function or shape the module does not define or import, or a shape import with no placeholder shape declared. |
| E314 | Module seal mismatch at link time. The module changed after sealing, or was never sealed. |
| E315 | Import names a module the manifest does not list and no package dependency provides. |
| E316 | Import of a private function or shape, or one outside the package exported surface. Only exported numbers can be imported. |
| E317 | Circular re-export: modules pass a function or shape in a circle and none defines it. |
| E318 | Call or record use of a number the module neither defines nor imports. |
| E319 | The linked program failed the checker. The inner checker code is named, and function numbers are linked numbers. |
| E320 | Manifest form is wrong: unknown or repeated line, missing name, version, license, or entry, bad name, version, or path, or too large. |
| E321 | Module file missing, or its path escapes the manifest folder, symlink escapes included. |
| E322 | Package version in the folder does not match the version the manifest asked for. Exact match only. |
| E323 | Circular package dependency. Circular module imports are supported; package circles are not. |
| E324 | Duplicate module number, package alias collision, entry module listed twice, or one file listed as two modules. |
| E325 | Link limits exceeded: modules, manifests, package depth, total numbers, or linked functions and shapes. |
| E326 | Entry function missing, or the entry module of a program declares entry function 0. |
| E327 | Manifest module number does not match the number inside the module file. |
| E328 | Dependency folder missing, not a folder, or holds no machina.manifest inside it. |
| E329 | Link or seal given the wrong kind of file: link takes a .manifest, seal takes a program or module, never a manifest. |
| E330 | Spawn names a function that does not exist. |
| E331 | Spawn argument count does not match the function. |
| E332 | Spawned function effects are not a subset of the spawner effects. |
| E333 | Spawn argument type mismatch, or argument is not sendable. |
| E334 | Spawned function return type cannot cross back through join. |
| E335 | Join needs a thread handle on the stack. |
| E336 | Channel element type token or capacity type is invalid. |
| E337 | Send or receive end or element type mismatch. |
| E338 | Close given the wrong channel end. |
| E339 | Sleep needs an int. |
| E340 | Connect or listen needs a host string and a port int. |
| E341 | Accept needs a listener. |
| E342 | Read needs a connection and a max int. |
| E343 | Write needs a connection and a string. |
| E344 | Close given the wrong handle type. |
| E345 | Bound port needs a listener. |
| E346 | RESULT_OK needs a data value. |
| E347 | RESULT_ERR operand must name a data value type, and the stack top must be an error string. |
| E348 | RESULT_IS_OK needs a result. |
| E349 | RESULT_VALUE needs a result. |
| E350 | RESULT_ERROR needs a result. |
| E351 | RESULT_VALUE_OR needs a result and a default of its value type. |
| E352 | SMAP_NEW needs an int capacity. |
| E353 | SMAP_PUT needs string map, key string, value string. |
| E354 | String map get or remove needs string map, key string. |
| E355 | SMAP_LEN needs a string map. |
| E356 | SARRAY_NEW needs an int capacity. |
| E357 | SARRAY_PUSH needs string array, string. |
| E358 | SARRAY_POP needs a string array. |
| E359 | SARRAY_GET needs string array, int. |
| E360 | SARRAY_SET needs string array, int, string. |
| E361 | SARRAY_LEN needs a string array. |
| E362 | STRING_SPLIT needs string, delimiter string. |
| E363 | STRING_JOIN needs string array, delimiter string. |
| E364 | UDP_BIND and UDP_CONNECT need host string, port int. |
| E365 | UDP_SEND needs a UDP socket and a string. |
| E366 | UDP_RECV needs a UDP socket and an int count. |
| E367 | UDP_PORT needs a UDP socket. |
| E368 | --require-signature given a manifest; link first, sign the linked program. |
| E369 | Program is not signed, and this run requires a signature. |
| E370 | Signature, program, or key mismatch; refused before anything runs. |
| E371 | TLS_CONNECT needs host string, port int. |
| E372 | TLS_ACCEPT needs a network listener. |

### 10.2 Runtime errors

Runtime traps stop the program with a nonzero exit. Native trap
messages name the same code. Some native messages omit the value
the interpreter prints.

| Code | Meaning |
|---|---|
| R001 | Instruction budget exceeded. Interpreter only; native binaries have no instruction budget. |
| R002 | Division or modulo by zero, ints. |
| R003 | Integer overflow, including negation and absolute value of the smallest int. Machina never wraps silently. |
| R004 | Call depth above 256 frames. Interpreter and every native target. |
| R005 | Array length out of range. Array length at most 10000000. |
| R006 | Array or float array index out of bounds. |
| R007 | String index out of bounds. |
| R008 | Random bound not positive. |
| R009 | Float out of int range on conversion, NaN included. The accepted range is -2^63 to below 2^63. |
| R010 | Unhandled opcode. Internal guard; the checker rejects unknown opcodes first. |
| R011 | Allocation budget exceeded. Default 10000000 allocations. |
| R012 | Bad codepoint. |
| R013 | Builder capacity out of range. |
| R014 | Record nesting deeper than 256. |
| R015 | Map capacity out of range. |
| R016 | Allocation failed, out of memory. |
| R017 | String result too large: repeat, replace, or join over 100000000 bytes, or a negative repeat count. Traps before allocating. |
| R018 | Set capacity hint out of range, 0 to 100000000. |
| R020 | Assertion failed, ASSERT (810). |
| R021 | Requirement failed, REQUIRE (811). The caller broke the contract. |
| R022 | Promise failed, ENSURE (812). The function broke its contract. |
| R023 | Value outside refined range, REFINE_RANGE (813). |
| R030 | Channel capacity outside 1 to 1024, CHAN_NEW (932). |
| R031 | Result unwrapped on the wrong side: RESULT_VALUE (665) on an error, or RESULT_ERROR (666) on an ok. |

## 11. Data in depth

### 11.1 Strings and builder

Strings are Unicode codepoints stored as UTF-8. Length (605) and
index (606) count codepoints, not bytes. Concatenate (607)
consumes both sides. Append codepoint (608) consumes the string.
Int to string (609) makes decimal text.

Build long strings with a builder (610 to 614), not concat in a
loop. The builder reuses capacity by doubling, and finish (614)
turns the same allocation into the string with no extra
allocation. Measured: building 10000 characters with a builder is
1 allocation; a concat loop is about 20001 allocations and about
50 MB copied. Concat is for joining two finished strings.

String power (650 to 661) borrows its owners and returns new
owned strings. Indexes are codepoints. Slice (650) clamps both
ends and never traps for out-of-range indexes; a reversed range
is empty. Find (651) answers the first codepoint index or -1; an
empty needle finds 0. Starts-with (652) and ends-with (653)
answer true for an empty needle. Trim (654), upper (655), and
lower (656) are ASCII only; non-ASCII codepoints pass through
unchanged, and trim removes only space, tab, newline, vertical
tab, form feed, and carriage return. Parse int (657) reads a
whole-string decimal int with optional sign and no spaces; bad
syntax or overflow answers value 0 and ok false. Parse float
(658) reads decimal floats and the exact spellings inf, -inf, and
nan, so float-to-string output parses back. It uses the first 16
significant digits and one fixed power-of-ten scaling definition
on every backend. Overflow is ok false; underflow is signed zero
and ok true. Float-to-string (659) uses the exact print form.
Repeat (660) and replace (661) trap R017 past 100000000 result
bytes, before allocating. Replace is non-overlapping, left to
right; an empty old string copies the original. Each owned result
counts one allocation. Find, affixes, and parses count none.

### 11.2 Arrays and float arrays

Int arrays (type 5) are created zero-filled (601), read (602),
written (603), measured (604), pushed (615), popped (616), and
sorted ascending in place (617). Reads and writes borrow the
array. Pop answers value and ok; empty answers ok false. Push
grows capacity by doubling. Length at most 10000000, trap R005.
Index out of bounds traps R006.

Float arrays (type 9) mirror int arrays: new (640), get (641),
set (642), length (643), push (644), pop (645). There is no float
array sort yet.

### 11.3 Records

Shapes are declared in the program. RECORD_NEW (620) takes the
shape id as operand and moves field values in, in order, in one
allocation. RECORD_GET (621) copies a copy field out and borrows
the record; owned fields cannot be copied out, error E226.
RECORD_SET (622) replaces a field and drops the old value; setting
over a linear field is E228. RECORD_SPLIT (623) consumes the
record and moves every field out in order; it is the way to take
an owned field. Nesting depth is at most 256, trap R014. Deep
clone and recursive drop walk nested records. A record holding a
file, window, or audio device, directly or nested, is linear.

### 11.4 Maps

Maps (type 8) hold string keys to int values. MAP_NEW (630) takes
a capacity hint. MAP_PUT (631), MAP_GET (632), and MAP_REMOVE
(633) borrow the key string and answer a bool: replaced, present,
or removed. MAP_GET answers value 0 and ok false when absent.
MAP_LEN (634) answers the entry count. The table is open
addressing with linear probing, tombstones, owned key copies, and
growth before lookup at 70 percent used, where used counts live
entries plus tombstones, so removed entries can never fill the
table. The hash is keyed with a per-process seed from the
operating system, so hostile keys cannot force slow probes.
Iteration order is not exposed. Measured: 1000 keys, map insert
plus lookup about 2.3 ms against about 85 ms for an array scan,
same answer.

### 11.5 Sets

Sets (type 13) hold distinct ints. SET_NEW (670) takes a capacity
hint, 0 to 100000000, trap R018 outside. SET_ADD (671) answers
true only when newly inserted. SET_REMOVE (672) answers true
when present. SET_HAS (673) borrows. SET_LEN (674) answers the
live count. SET_CLEAR (675) empties the set and keeps capacity.
Sets are owned like maps: clone, drop, record fields, parameters,
and returns all work. Equality on sets is rejected. The table is
open addressing with a keyed splitmix64 hash seeded from the
operating system, growth at 70 percent used including tombstones.

### 11.6 String maps, string arrays, split and join

A string map (type token 4000004) is a map with string values.
SMAP_NEW (680) to SMAP_LEN (684) mirror the int map operations:
put borrows map and key and moves the value in, get answers a
copy of the value or an empty string with ok false, remove drops
the removed value, and replacing a value drops the old one. The
table, hash, tombstones, and growth are the same as the int map.

A string array (type token 5000004) holds owned strings.
SARRAY_NEW (690) takes a capacity hint and starts empty. Push
(691) moves a string in, pop (692) moves the last string out or
answers empty with ok false, get (693) answers a copy, set (694)
replaces and drops the old string, len (695) answers the count.
Get and set trap R006 out of bounds.

STRING_SPLIT (696) borrows a string and a delimiter and answers
a string array of the pieces. An empty delimiter gives one
piece, the whole string. An empty string gives one empty piece.
A trailing delimiter gives a trailing empty piece, so joining
the pieces with the same delimiter gives the original text.
STRING_JOIN (697) borrows a string array and a delimiter and
answers the joined string; an empty array gives the empty
string. Both are byte exact for UTF-8, because a delimiter match
always starts on a codepoint boundary.

### 11.7 Results

A result (type token 6000000 plus the value type) holds either a
value or an error string, exactly one side live. RESULT_OK (662)
wraps a value, RESULT_ERR (663) wraps an error string and names
the value type as its operand, RESULT_IS_OK (664) asks which
side, RESULT_VALUE (665) and RESULT_ERROR (666) take one side
out and trap R031 on the wrong side, and RESULT_VALUE_OR (667)
answers the value or a default and drops the unused side. The
value type must be data: never void, linear, a thread or channel
type, or another parameterized type, so a result of a result is
refused by the checker. Results are owned like other data:
clone is deep, drop frees exactly the live side, and records,
parameters, returns, and channels can carry them. The old ok
flag operations keep working; a result is the form to prefer
when the error itself matters.

## 12. Math, statistics, and calculus in depth

Math opcodes 820 to 836 need no effect. One definition is shared
by the interpreter and the emitted ARM64 and x86-64 code: the
same constants and the same operation order, so results are
bit-identical on every backend. No libm transcendental is used
anywhere. The interpreter builds with floating-point contraction
off, so fused multiply-add cannot break parity.

- Abs int (820), abs float (821), min and max int (822, 823),
  min and max float (824, 825). Min and max propagate NaN. Of
  opposite zeros, min gives -0 and max gives +0. Abs of the
  smallest int traps R003.
- Floor (826), ceil (827), round half away from zero (828),
  trunc toward zero (829).
- Sqrt (830) is the hardware IEEE square root, correctly
  rounded. Negative gives NaN, never a trap. Sqrt of -0 is -0.
- Sin (831) and cos (832) reduce by pi over 2 and evaluate Taylor
  polynomials. Accurate to about one unit in the last place for
  absolute inputs up to 1000000. Beyond that the result stays
  finite and identical on every backend while accuracy fades.
  Sin and cos of infinity are NaN.
- Atan2 (833) takes y then x, radians, with IEEE quadrant and
  signed-zero rules.
- Exp (834): overflow is infinity, underflow is zero. Log (835):
  zero gives -inf, negative gives NaN. Both accurate to about one
  unit in the last place in normal ranges.
- Pow (836) takes base then exponent. Integer exponents of
  magnitude at most 10000 use exponentiation by squaring in a
  fixed order. Other positive-base powers compose the Machina exp
  and log. Negative base with a non-integer exponent gives NaN.
  Exponent zero or base one gives 1, even with NaN.
- A NaN input gives the canonical positive quiet NaN, except the
  pow cases above. No correct-rounding claim is made for
  transcendentals.

Measured accuracy against Python math as the reference, worst
observed in the suite run: sin about 1.14e-10, cos about
1.15e-10, exp relative about 1.15e-13, log about 3.09e-15,
atan2 about 5.11e-15, pow relative about 2.56e-14. Large sin and
cos inputs in that measurement are dominated by parse
quantization.

Float printing (702) and float-to-string (659) use one exact
integer formatter: 15 significant digits, ties to even, trailing
zeros stripped, scientific form when the decimal exponent is
below -4 or at least 15, exponent signed with at least two
digits. Zero keeps its sign. Infinities print inf and -inf. NaNs
print nan and -nan. Every backend prints byte-identical text.
The formatter was compared against the C library form on 858282
values with zero mismatches.


### 12.1 Statistics in depth

Statistics opcodes 840 to 858 borrow the array: the owner stays
below the result and the ok bool. Check ok before trusting the
value. Undefined answers value 0 and ok false, never a trap.
Empty arrays are undefined for every statistic, sum included.
Sample variance and sample standard deviation need at least 2
elements. Population forms of one element are 0, ok true.

One definition, same operation order, bit-identical on the
interpreter and emitted ARM64 and x86-64 code. Sums run in
index order. Variance, correlation, and regression are
two-pass: mean first, then squared or cross deviations in
index order. Standard deviation is the hardware square root
of the variance. Accuracy is checked against the Python
statistics module in the suite, within 1e-12 on the pinned
dataset, and the crafted differential tests compare every
statistic between interpreter and linux-x64 native exactly.

Any NaN element makes every float statistic undefined.
Infinity is allowed where order defines the answer: sum, min,
max, range, median, percentile, mode. Mean, variance,
standard deviation, correlation, and regression refuse
infinite elements with ok false.

Median, percentile, and mode sort a copy, never the caller
array. The copy counts one allocation and is freed after the
answer, so a tight allocation budget refuses it with R011.
Percentile percent is on the stack, a number from 0 to 100,
else ok false. Interpolation is exact: rank = percent / 100 *
(n - 1), lo is rank truncated, frac is rank minus lo, answer
sorted[lo] + frac * (sorted[lo + 1] - sorted[lo]), with plain
sorted[lo] at the last index, at frac 0, or when neighbours
are equal. Median is percentile 50 by the same formula. Mode
is exact-equality frequency, ties answer the smallest most
frequent value. Correlation is sxy / sqrt(sxx * syy),
undefined at unequal lengths or zero sxx or syy. Regression
answers slope sxy / sxx, then intercept mean_y - slope *
mean_x, then ok, undefined at zero sxx.

Int sum and int range are checked: overflow answers ok false
and value 0, never a trap, never a wrap. Int mean converts
each element to float and adds in index order, then divides
by the length. See examples/stats.machina: mean 5, median 4.5,
population standard deviation 2, mode 4, percentile 75 is 5.5,
correlation 1, intercept 0, slope 2, int sum 14, int mean 2.8.

### 12.2 Calculus in depth

Calculus opcodes 860 to 865 name a function by number. The
checker proves the function exists, proves its signature, and
proves the caller declares the callee effects, like CALL. A
function named only by calculus is reachable for pack and
explain. Native code calls the real function. Nothing is
symbolic: answers come from evaluating the function.

Derivative and partial derivative use the central difference
(f(x + h) - f(x - h)) / (2h), step h = 6.055454452393343e-06
* max(1, abs(x)), the cube root of machine epsilon scaled by
magnitude. Measured in the suite: sin at 1 against cos(1)
within 1e-10, x cubed at 2 against 12 within 1e-9, exp at 1
against e within 1e-10, second derivative of sin at 1 through
a derivative-taking function against -sin(1) within 1e-7.
Derivative of derivative works until the depth limit. A
derivative at NaN uses step 1 and follows the function and
IEEE arithmetic; there is no ok bool on derivative.

Partial and gradient borrow the point. Each evaluation clones
the point, replaces one coordinate in the clone, and moves the
clone into the callee. Each clone counts one allocation.
Gradient counts one more for its owned result array, allocated
before the first evaluation. The caller point never changes.
Bad partial index answers 0 and ok false with zero
evaluations. Empty point gradient is an empty array, ok true,
zero evaluations. Gradient of x squared plus y squared at
(3, 4) is (6, 8) within 1e-9 in the suite.

Integral is Simpson rule. Steps means intervals, valid only
even, 2 to 1000000, finite bounds, else value 0 and ok false
with zero evaluations. Evaluation points are a + i * h, i
from 0 to steps, weights 1, 4, 2, onward to 4, 1, summed in
index order, answer sum * h / 3, h = (b - a) / steps.
Reversed bounds work through negative h. Equal bounds answer
0 when steps is valid. Integral of sin from 0 to pi is 2
within 1e-9 in the suite, integral of x cubed from 0 to 1 is
0.25 within 1e-12.

Root is bisection, minimize is golden section search. Both
need finite bounds with a below b, else ok false with zero
evaluations, and both run at most 200 iterations. Root: NaN
endpoint or same sign at both ends answers ok false, exact
zero endpoint answers that endpoint, exact zero midpoint
stops early, NaN midpoint answers ok false, answer is the
final bracket midpoint. Root of sin between 3 and 4 is pi
within 1e-12 in the suite. Minimize: NaN function value
answers ok false, answer is the final bracket midpoint. It
finds a local minimum bracket for a unimodal function, not a
global proof.

Depth and budget are shared. In the interpreter every callee
instruction counts toward the instruction budget, and calculus
nesting counts toward 256 frames. Native code has no
instruction budget, the documented native limit, but the depth
counter is shared, so self-differentiation traps R004 on every
backend instead of recursing forever. See
examples/calculus.machina.


## 13. Host services in depth

Console: print int (701), float (702), bool (703), string (704,
borrows), newline (705). Effect 1.

Clock: CLOCK_MS (706) answers monotonic milliseconds. The epoch
differs by backend and platform; only differences between
readings mean anything. Effect 4. Native clock uses the operating
system monotonic source; on macOS ARM64 it reads the counter
registers directly.

Random: RANDOM_INT (707) answers a value in [0, bound). Bound at
or below zero traps R008. Effect 8. The interpreter is
deterministic, so demo programs reproduce exactly. Native code is
seeded by the operating system and differs run to run.

Input: READ_LINE (708) answers a string and ok bool, false at end
of input. The newline and one trailing carriage return are
stripped. Lines are capped at 1 MiB. Invalid UTF-8 is sanitized
to the replacement codepoint; raw bytes never appear in errors.
READ_INT (709) reads one line as a strict decimal int and answers
value and ok. Effect 2, explicit grant only.

Files: FILE_OPEN (710) takes a path string and mode int: 0 read,
1 write, 2 append. It answers a linear file and ok bool. Refusal
answers ok false and a dummy file that must still be closed once.
FILE_READ_LINE (711) borrows the file and answers line and ok.
FILE_WRITE_STRING (712) borrows both and answers ok; it writes
until all bytes are out or it fails. FILE_CLOSE (713) consumes
the file exactly once and answers ok. Effect 16, explicit grant
only in the interpreter. Confinement is in chapter 5 and chapter
15. There is no directory listing, no delete, no rename, and no
command-line argument or environment access yet. Those are CLI
roadmap work.

## 14. Graphics, window, and audio

### 14.1 Framebuffer

A framebuffer (type 10) is a picture in memory: red, green, blue
bytes per pixel, row 0 at the top. GFX_NEW (901) takes width and
height, each side 1 to 4096, at most 16777216 pixels. A refused
size returns a zero dummy and ok false. Drawing on a dummy does
nothing, reading gives -1, saving fails. Pixels start black.
Colors are packed ints, 0xRRGGBB, masked to 24 bits.

Drawing clips always. Coordinates clamp to a fixed window first,
then clip to the framebuffer, so hostile coordinates, even plus
or minus a trillion, cannot write outside the picture or loop
without bound. GFX_CLEAR (902) fills a color. GFX_SET (903) sets
one pixel. GFX_RECT (904) fills a rectangle; width or height at
or below zero draws nothing. GFX_LINE (905) is a Bresenham line.
GFX_DISC (906) is a filled disc; negative radius draws nothing,
radius zero draws the center pixel. GFX_GET (907) borrows and
answers the pixel color or -1 outside. GFX_WIDTH (908) and
GFX_HEIGHT (909) borrow. GFX_BLIT (911) copies a source picture
onto the destination at x, y, borrows the source, and clips.
GFX_SAVE_PPM (910) borrows framebuffer and path, writes a binary
PPM image, and needs both graphics (32) and file (16) effects,
through the same confinement as FILE_OPEN.

There is no triangle fill or gradient primitive yet. The race demo
draws its scene from rectangles, lines, and discs.

### 14.2 Window

A window (type 11) is linear. GFX_WINDOW_OPEN (912) borrows a
title string and takes width and height, each side 64 to 4096, at
most 16777216 pixels, one window at a time. It answers a window
and ok bool. A refused size, a second window, no display, or any
failed open returns a dummy and ok false. Close the dummy too,
exactly once. GFX_PRESENT (913) borrows window and framebuffer,
shows the picture scaled to the window size, pumps operating
system events, and answers false when the dummy, already closed,
or the user closed it. GFX_POLL_KEY (914) borrows and answers a
key number and ok without blocking. Key numbers: escape 27,
return 13, tab 9, backspace 8, space 32, letters and digits as
lowercase ASCII, left arrow 1001, right 1002, up 1003, down 1004,
any other key 0, no key -1 and ok false. GFX_WINDOW_CLOSE (915)
consumes the window exactly once; closing a dummy succeeds.
GFX_SLEEP_MS (916) sleeps, clamped to 0 to 60000. All five need
the graphics effect (32), granted explicitly in the interpreter.

Platforms: macOS through AppKit, loaded with dlopen from fixed
system paths. Linux through the X11 wire protocol over the Unix
socket, no X library, in the interpreter and in emitted code over
raw syscalls. The display comes from DISPLAY in the forms :n,
:n.screen, unix/:n, and localhost:n, through /tmp/.X11-unix/X<n>.
No authentication cookie is ever read, so a server that demands
one returns a dummy. Wayland is not supported directly; X11 or
XWayland only. Windows through user32 and gdi32, imported only
for window programs. Window size is points on macOS and pixels on
Linux and Windows. Present scales to the window bounds, including
Retina. Resizing stretches the picture.

Proof state: the interpreter Linux window is run-verified under
Xvfb: open, present pixels read back, synthetic key polled, close
by window delete. The native linux-x64 window prints true under
Xvfb in the suite. Mac window verdicts, interpreter and native,
wait on the maintainer MacBook. Windows interpreter build is
proved in CI (2027-01-01); Windows window and native run
are not verified yet.

### 14.3 Audio

An audio device (type 12) is linear, one at a time. AUDIO_OPEN
(920) takes a sample rate, 8000 to 192000, and channels, 1 or 2.
It answers a device and ok bool. Refusal returns a dummy that
must still be closed once. Opening counts one allocation, dummy
included. Samples are signed 16-bit integers, interleaved by
channel: stereo is left then right, frame by frame. The queue
holds eight buffers of 4096 frames on macOS and Windows.

AUDIO_WRITE (921) borrows device and int array, queues whole
frames only, clamps each sample to -32768 to 32767, never blocks,
and answers frames accepted. Dummy answers 0. AUDIO_SPACE (922)
borrows and answers free queue frames; dummy answers 0; the exact
number is backend queue room, not a cross-platform promise.
AUDIO_TONE (924) borrows the device and queues a generated sine
tone: frequency hertz, milliseconds, volume permille. Frequency
clamps to 20 to 20000 and to half the rate. Length clamps to 0 to
10000 milliseconds. Volume clamps to 0 to 1000. The tone fades in
and out over 5 milliseconds, or half the tone when shorter, so it
does not click. It waits as the queue drains and answers true
only when every frame was queued. A zero-length tone on a real
device answers true. AUDIO_CLOSE (923) consumes the device
exactly once, waits for queued sound with a bounded wait of about
twelve seconds, then releases it. Dropping the device does the
same. Closing a dummy succeeds. All five need the audio effect
(128), granted explicitly in the interpreter.

Tone generation is one definition on every backend: a 256-entry
sine table with linear interpolation, a 32-bit integer phase
accumulator, and the linear envelope. Emitted native helpers
mirror it step for step and read the same table bytes.

Platforms: macOS AudioQueue through dlopen of the fixed
AudioToolbox path. Windows waveOut, winmm imports only for audio
programs. Linux OSS device /dev/dsp only, over raw syscalls in
native code, ELF staying static. The interpreter speaks
ALSA through dlopen of libasound, no link dependency, with
OSS as fallback; native Linux binaries are OSS only, and
verify names that limit. Proof state: no sound device on the build
machine, so the dummy path is proved here. The Mac hearing
verdict waits on the maintainer MacBook, volume low first.

## 15. Native compilation

Emit-bin writes a complete executable. Machina computes every
machine instruction word itself and writes the file headers byte
by byte. No assembly letters, no assembler, no linker, no C
compiler in the path. Every opcode is native on all four targets.
Helpers are feature-gated: math, statistics, string, set, float formatting,
window, and audio code is emitted only when used, so programs
without them do not carry them. At most 8 parameters, E301.
Unknown target is E302. Oversize programs and fixups are E303.

| Target | Format | Notes |
|---|---|---|
| linux-arm64 | ELF64, machine 183 | Static, one load segment, raw syscalls, no imports. The default target. |
| macos-arm64 | Mach-O 64 ARM64 | Ad-hoc code signature computed by Machina: superblob, CodeDirectory, SHA-256 page hashes at 16384 byte pages. No codesign tool. Not Developer ID, not notarization. Locally built files carry no quarantine flag. |
| windows-x64 | PE32+ x86-64 | Hand-written headers and import table. ASLR and NX characteristics. Every address is RIP-relative, so zero relocation fixups. Deterministic output. A downloaded unsigned exe can draw a SmartScreen warning about provenance. |
| linux-x64 | ELF64, machine 62 | Static, one load segment, raw syscalls, no libc, no imports. Run-verified on x86_64 Linux. |

The allocator is emitted code: a first-fit free list with
splitting over arena chunks, mmap on Linux and macOS, VirtualAlloc
on Windows. The allocation budget matches the interpreter,
10000000, trap R011. Allocation failure traps R016. There is no
free-list coalescing. Native sort is insertion sort; the
interpreter sort may differ in speed, never in result.

Windows imports grow only with features used. Base five kernel32
names always: GetStdHandle, WriteFile, ExitProcess, VirtualAlloc,
VirtualFree. ReadFile for input. CloseHandle, CreateFileW,
GetFinalPathNameByHandleW, and GetCurrentDirectoryW for files.
GetTickCount64 for the clock. BCryptGenRandom from bcrypt.dll for
map and set hash seeds and random, only when needed. Window
programs add GetModuleHandleW, Sleep, MultiByteToWideChar, sixteen
user32 names, and StretchDIBits from gdi32. Audio programs add
Sleep and six winmm names: waveOutOpen, waveOutPrepareHeader,
waveOutWrite, waveOutUnprepareHeader, waveOutReset, waveOutClose.

Mac binding: a plain Mac binary imports nothing and uses raw
syscalls. A window or audio Mac binary binds exactly _dlopen and
_dlsym from libSystem through a hand-written dyld bind stream,
with a data segment for GOT slots and globals, and loads AppKit,
CoreGraphics, libobjc, or AudioToolbox from fixed system paths.
Non-window, non-audio Mac programs keep the exact plain layout.

Native confinement: native files are confined to the current
directory subtree always. There is no grant and the program cannot
widen it. On Linux and macOS every path component is opened with
openat and O_NOFOLLOW, so any symlink in the path is refused, even
one pointing inside the tree. This is stricter than the
interpreter and removes the check-then-open race. Absolute paths,
parent components, embedded zero codepoints, empty paths, and
trailing slashes are refused. Hard links inside the tree still
reach the linked file. On Windows, absolute paths, drive and colon
forms, device names, parent components, trailing dot and space
components, and control units are refused lexically, and the
parent and any existing final component must resolve inside the
current directory by final path before opening. A check-then-open
race remains on Windows and in the interpreter, stated plainly.

Native limits, honestly: no instruction budget and no effect
grants in native binaries, so emit only for trusted programs. The
allocation budget does apply. Call depth traps R004 above 256
frames on every target. Native random is operating-system seeded;
the interpreter is deterministic. Clock epochs differ. An emitter
bug could corrupt memory; the interpreter is the safe default for
untrusted programs.

Runtime splitting by feature landed in iteration 31. Before
emitting, the compiler scans the checked program once and records
which helpers it can reach: heap helpers one by one, math helpers,
IO helpers, CLI mode groups, statistics mode groups, graphics
helpers, print helpers, and trap stubs with their messages. Clone
and drop dispatch also shrink to the heap types that can exist.
A string program carries no map, record, network, or thread
helpers. A scalar program carries no heap runtime at all. Window,
audio, concurrency, and network runtimes are still emitted whole
when their feature is used, because each is one feature.

Measured example sizes, before and after iteration 31, bytes.
Mac sizes move in 16384 byte pages plus signature, so small
programs stay 16540 there until a page boundary is crossed.
Windows sizes move in section alignment steps.

| example | linux-x64 | linux-arm64 | macos-arm64 | windows-x64 |
|---|---:|---:|---:|---:|
| hello | 7360 -> 1616 | 6624 -> 1184 | 16540 -> 16540 | 9216 -> 3072 |
| fib | 2384 -> 1152 | 2040 -> 952 | 16540 -> 16540 | 4096 -> 2560 |
| loop | 2208 -> 984 | 1872 -> 784 | 16540 -> 16540 | 4096 -> 2560 |
| types | 9960 -> 4392 | 8528 -> 3264 | 16540 -> 16540 | 11776 -> 5632 |
| maps | 8464 -> 5096 | 7552 -> 4352 | 16540 -> 16540 | 10240 -> 6656 |
| records | 8208 -> 3976 | 7336 -> 3424 | 16540 -> 16540 | 9728 -> 5632 |
| power | 25592 -> 17496 | 21312 -> 14048 | 32956 -> 16540 | 27136 -> 19456 |
| stats | 15328 -> 9992 | 12768 -> 7816 | 16540 -> 16540 | 16896 -> 11264 |
| calculus | 22272 -> 11864 | 18360 -> 9264 | 32956 -> 16540 | 24064 -> 13824 |
| cli | 40464 -> 27056 | 32392 -> 21128 | 32956 -> 32956 | 45056 -> 32256 |
| threads | 13448 -> 7856 | 11856 -> 6512 | 33020 -> 33020 | 14848 -> 9216 |
| server | 16352 -> 10744 | 13976 -> 8680 | 16540 -> 16540 | 18432 -> 13312 |
| race | 77312 -> 68776 | 62688 -> 55120 | 65788 -> 65788 | 80896 -> 72704 |
| window | 78040 -> 71480 | 63896 -> 54512 | 82268 -> 82268 | 71168 -> 65024 |
| audio | 12129 -> 6761 | 10418 -> 5370 | 33020 -> 33020 | 15872 -> 10752 |

Benchmarks live in tests/bench.py, run with make bench. Same
workloads in Machina native, Machina interpreter, Python, and C
with cc -O2, plus Rust when rustc is installed. Every form must
print the same answer first. Five runs round-robin, median wall
time, process startup included, peak child memory measured.
Measured on x86_64 Linux, Python 3.12.3. rustc was not installed
on that machine, so no Rust numbers are claimed.

| workload | native | interpreter | Python | C -O2 |
|---|---:|---:|---:|---:|
| loop sum 1..10,000,000 | 66.4 ms | 1798.8 ms | 1016.2 ms | 2.6 ms |
| fib(27) recursive | 6.0 ms | 114.9 ms | 63.7 ms | 3.1 ms |
| string build 200,000 pieces | 13.1 ms | 54.3 ms | 45.0 ms | 4.6 ms |
| map 20,000 insert+lookup | 10.5 ms | 25.2 ms | 42.5 ms | 7.8 ms |
| sort 20,000 values | 79.9 ms | 12.8 ms | 38.3 ms | 5.9 ms |

Read honestly: native Machina beats Python on all five
workloads here, and its binaries are far smaller than the C
binaries, 984 bytes for the loop against 15984. Native code
generation does little optimization, so a tight loop is about
25 times slower than C -O2. Native sort is insertion sort and
loses to the interpreter sort. Peak memory for native programs
was 0.1 to 2.5 MB on these workloads, against 10 to 14 MB for
Python. The tool itself is 1054848 bytes built with make on
that machine. Make small builds it with -Os and stripping:
907592 bytes, about 11 percent smaller, interpreter loop about
6 percent slower, so the default build stays -O2.

Run proof, claimed exactly: linux-x64 native binaries run on
x86_64 Linux and are compared with the interpreter in the suite
and the fuzzer, examples and generated programs, stdout, exit
code, and files exact. The race picture is byte-equal. Native
binaries have not run on a Mac, on Windows, or on ARM64 Linux.
Structure, encoding, import, bind stream, and signature hash
proof are not run proof. Mac and Windows verdicts wait on real
machines.

Emit-asm is scaffolding: ARM64 assembly text for macos-arm64 and
linux-arm64, scalar core plus float printing. It refuses heap,
host, string power, set, math, window, and audio opcodes by name
with E300. The end state is all numbers; emit-bin is that state.

## 16. Explain and human trust

Explain is the human trust surface. `machina explain <file>` leads
with a plain summary, then readable pseudocode folded from the
instructions by fixed rules. It is deterministic and never
model-written, so it cannot flatter. Effects and types are always
in words, never a bare mask.

The summary says: the file, seal matches, checker passed, entry
and return, reachable functions and instructions, what the
program can do, what it cannot do among input, clock, random,
files, graphics, network, and audio, grant and confinement notes,
visible text inside the program, contracts, and the ownership
proof statement. Then pseudocode with invented names like arg0,
local0, and temp1, real function and step numbers, and honest
notes on division truncation, overflow, division by zero, and
out-of-bounds stopping. Plain if and while shapes are recognized
when they are really there. Otherwise explain shows labeled steps
and go-to lines and claims no structure that is not there.
Borrowed owners, ignored ok flags, clones, drops, and contracts
are said in words.

Explain refuses any program the checker refuses, broken seal
included, with the checker error and no summary. Explain on a
manifest links first and adds the module structure to the
summary: manifests with name, version, and license, and each
module with its exports and declared effects, chapter 23. The raw form,
`machina explain --raw <file>`, is the exact opcode disassembly,
with effects in words there too.

Agent rule: when handing a Machina program to a human, show the
explain output. Never replace it with your own summary. Honest
limit: explain shows what the numbers do, not whether the program
is wise or wanted.

Verify is the shipping gate: seal and format, checker, effects,
native parity readiness, one PASS or FAIL verdict. Stronger
effects and platform limits, like Linux OSS-only audio, are named
NOTEs beside the verdict. Ship only on PASS.

### 16.1 Program signing: untouched and author

The seal proves a program is untouched. It does not prove who
sealed it: anyone can change a program and reseal it, and the
seal check passes. A signature proves untouched and author. The
author holds a private key and signs the program. Anyone holding
the author's public key can check that this exact program came
from that author, unchanged. An attacker without the private key
cannot fake it.

```sh
machina keygen author.key
machina sign hello.machina author.key
machina run --require-signature author.key.pub hello.machina
machina verify --require-signature author.key.pub hello.machina
```

Keygen makes an Ed25519 key pair, RFC 8032, implemented in the
tool from the specification with no external crypto library. The
private key file is written mode 0600 and keygen refuses to
overwrite an existing key. The public key goes in
`author.key.pub`. Keygen prints the public key and its
fingerprint, the SHA-256 of the public key in hex. Share the
public key and fingerprint. The fingerprint is how a runner
knows the key is really the author's, so it must travel through
a channel the runner already trusts. A fingerprint read from the
same untrusted download as the program proves nothing.

Sign checks the seal and the checker first, then signs the exact
program file bytes under a domain separator, and writes the
sidecar `hello.machina.sig`. The program bytes never change.
Changing one byte, whitespace included, breaks the signature.
Signing is deterministic: same key and program, same signature.
Key and signature files are text with decimal numbers, the house
style: a header line, then the bytes as little-endian 64-bit
numbers. A manifest is not signed directly, because the modules
would not be covered. Link first, then sign the linked program.

`--require-signature KEY` takes a public key file or 64 hex
characters. It gates run, prop, check, explain, verify, pack,
unpack, emit-asm, and emit-bin. Unsigned is E369. Wrong key,
tampered program, and tampered signature are E370. A manifest
with the flag is E368. All refusals happen before anything runs.
Without the flag, explain still reports signature state: signed
by key fingerprint with the trust warning, INVALID in plain
words when a sidecar does not check out, or none, with the
reminder that the seal proves untouched, not author. Verify
prints a signature PASS line with the fingerprint when a valid
sidecar is present.

Verification is strict: the cofactorless equation [S]B = R + [k]A,
S below the group order so S + L malleability is refused,
canonical point decoding only, and small-order public keys and
R values refused. Signing uses the RFC deterministic nonce, so
no random failure can repeat a nonce and leak the key. Scalar
multiplication runs a fixed 256 doublings with masked selection,
never a branch on a secret bit.

Honest limits: this is a small auditable implementation, not a
hardened one. Cache timing, power, and fault attacks are out of
scope, and secret wiping is best effort. The private key file is
the crown jewel: anyone who copies it is the author. Keygen
refuses to run without operating system randomness, /dev/urandom
on Linux and macOS, BCryptGenRandom loaded at run time on
Windows. There is no weak fallback for a private key. The
Windows interpreter build is proved in CI (2027-01-01);
Windows keygen itself has not run yet. Native binaries
are not signed by this: emit-bin can be gated on a signed
program, but the emitted binary carries no Machina signature.
The Mac ad-hoc code signature is separate and proves no author.

## 17. Security model and honest limits

- Seal is integrity, not authenticity. Anyone can reseal a
  changed program. Signing, section 16.1, adds author
  authenticity: Ed25519, sidecar signature, require-signature
  gate before anything runs. The Mac ad-hoc signature is not
  Developer ID or notarization.
- The checker is the safety net for agent-written code: types,
  ownership, linear discipline, effects, contracts, and ranges
  are proved before running.
- Effects are capabilities. Declared in headers, enforced by the
  checker, granted by the runner. Stronger effects need an
  explicit grant. Files are confined. Native files are confined
  to the current directory subtree always.
- There is no unsafe opcode and no foreign function interface.
  Programs cannot call arbitrary operating system functions. The
  only host surface is the numbered host, graphics, window, and
  audio operations.
- Resource limits are security controls: file size, token count,
  instruction budget, allocation budget, call depth, array and
  string result caps, framebuffer and window caps, sleep clamp,
  tone clamps. Checked allocators exit cleanly on out of memory.
  Errors never echo raw untrusted bytes.
- Hash maps and sets use keyed hashing with an operating-system
  seed, so hostile keys cannot force slow probes. Iteration order
  is not exposed.
- Drawing clips always, so hostile coordinates cannot write
  outside the picture or loop without bound.
- The packed parser is strict: canonical varints, no truncation,
  no token floods. Only sealed, checked programs can be packed.
  Pack strips dead functions and shapes and reseals.
- Native binaries have no instruction budget and no effect
  grants. Emit only for trusted programs. The interpreter is the
  safe default for untrusted programs.
- Known races: interpreter and Windows native file confinement
  check then open. Linux and macOS native confinement removes the
  race with an openat no-follow walk.
- Modules and packages are confined at link time. Module paths
  stay inside the manifest folder, symlink escapes refused. A
  package dependency is one explicit local folder step written
  by the user, exact version match, no registry, no download.
  Every module seal is verified before merging, private
  functions cannot be imported, and the checker proves the
  merged whole, effects across boundaries included. The
  manifest itself is unsealed plain text; chapter 23 states
  that limit plainly.
- The compiler itself is C today. It reads untrusted programs, so
  memory safety of the tool matters. Fuzzing, sanitizers, and the
  planned Rust rewrite at last address this. No self-hosting while
  Machina is young.

## 18. Testing, fuzzing, and the guardrails loop

The guardrails loop for every program: read the guide and
dictionary, write numbers, seal, verify, fix the named stage,
verify again. Ship only on PASS.

Compiler changes run three gates:

```text
make test
make test-asan
make fuzz
```

Make test is the suite, 823 tests at iteration 44, including a
fast seeded differential fuzz subset, the float formatter proof
on 858282 values, the audio tone selftest, the Linux window test
under Xvfb, and linux-x64 native run comparisons. Make test-asan
runs the same suite under AddressSanitizer and
UndefinedBehaviorSanitizer.

Make fuzz is the big campaign: 2000 generated valid programs
across the whole language, each sealed, run in the interpreter,
explained with no unknown, pack and unpack roundtripped, emitted
for linux-x64, run natively, stdout and exit code exact. Plus
10000 token, byte, and packed mutations through check and a
rotating second command, exit 0, 1, or 2 only, never a crash,
never a hang, with an AddressSanitizer subset. Resealed mutations
that pass the checker get differential runs. Override with
`make fuzz FUZZ_ARGS="--seed 123 --valid 100 --mutations 500"`.
A mismatch saves the failing program and its seed. Minimize it,
fix the root cause, add a regression test.

Fuzzing has caught real compiler bugs: a verify crash on a file
that does not lex, a truncated native framebuffer clone, a native
float-to-int range trap missing, native recursion with no depth
limit, and a map table that could fill with tombstones and loop
forever. Running native code caught four more in the linux-x64
iteration. Every bug found becomes a regression test.

The stranger test: a fresh agent reads only the agent guide and
dictionary, writes a program, seals, checks, and runs it. It
passed on the first attempt with the sum-of-squares program, now
examples/squares.machina, printing 385. Its confusion list fixed
real document faults. Repeat the stranger test when the docs
change in a big way.

Release gate: tests pass in both builds, fuzz campaign clean,
examples verify PASS, explain shows no unknown, no forbidden
words, no em dashes, README opening exact, this manual updated
and its opcode dictionary complete against the source table.

### 18.1 Property tests and shrinking

A property is an ordinary Machina function returning bool. By
convention property functions carry ids 8000 to 8999, so the
runner finds them with no new opcode and no format change:

```text
./machina prop examples/property.machina
prop: function 8001 PASS 100 cases seed 1
prop: PASS 5 properties, 100 cases each, seed 1
```

`--seed N` picks the deterministic input stream, `--count N`
the cases per property, 1 to 1000000, default 100.
`--function ID` names one bool function directly, any id.
Parameters can be int, float, bool, string, int array, or
float array. Generated ints mix 0, 1, -1, small, medium,
large, and edge values; strings run to 16 codepoints, arrays
to 12 elements. Same seed, same inputs, same verdict on every
machine: the generator is a fixed splitmix64 stream, never the
clock or the operating system.

On the first failure the runner reports seed, case, and input,
then shrinks: each argument moves toward simple values, 0, 1,
-1, halving, empty, shorter string or array, elements toward
0, while the same failure persists. A false return shrinks as
false; a trap shrinks keeping its trap code, so the smallest
case is the same bug, not a different one. Shrinking is
greedy, bounded at 2000 evaluations, and every accepted step
is strictly simpler, so it always terminates. It finds a
small case, not a proved minimum: a property false only at
one isolated input shrinks only as far as greedy steps reach.

```text
prop: function 8001 FAIL seed 7 case 1 of 100: returned false
  input:    8001(199815)
  smallest: 8001(10)  (59 shrink evaluations)
```

Effects are gated exactly like run: the property declared
effects must fit inside the runner grant, `--allow-effects`
and network grants included, never widened. A property that
declares file or network effects is refused without the same
grant a run would need. Each case runs under the same step
and allocation budgets as a run.

The fuzzer shrinks programs too:

```text
python3 tests/fuzz.py --shrink failing.machina
python3 tests/fuzz.py --shrink failing.machina --shrink-mode run
```

It drops whole functions, single instructions, and shapes,
removes token chunks, and simplifies tokens toward 0 and 1,
keeping the same first error or trap code, resealing every
candidate so the seal never masks the failure. The result is
written beside the original with `.shrunk.machina` added.
Bounded at 500 evaluations. It shrinks checker rejections and
interpreter traps; a differential interpreter-versus-native
mismatch is shrunk by pointing the same mode at the saved
program only when one side alone reproduces a failure class.

### 18.2 Effect swapping: fake services for tests

The runner can swap real services for fake deterministic ones
in `run` and `prop`. Declared effects do not change and grants
never widen: a program declaring file effect 16 still needs
the runner grant, and fake mode only decides where that
granted effect lands.

```text
./machina run --allow-effects 31 \
  --fake-file 'seed.txt=hello seed\nsecond line\n' \
  --fake-clock 1000 --fake-random 42 \
  --fake-stdin 'typed line\n' \
  --fake-env MACHINA_FAKE=fake-env-value \
  examples/fake-services.machina
```

Output, identical every run, and no real file is created:

```text
hello seed
written in memory
out.txt
seed.txt
1000
1001
674
typed line
fake-env-value
```

The flags:

- `--fake-fs`: an in-memory file system. Open, read, write,
  append, list, exists, is-dir, size, mkdir, remove, rename,
  and framebuffer save all land in memory. The real disk is
  never touched. Path rules match confinement: relative paths
  only, no parent component, no absolute path, parent folder
  must exist. Limits: 10000 entries, 16 MiB per file, 64 MiB
  total.
- `--fake-file PATH=TEXT`: seed one fake file, implying
  `--fake-fs`. Repeatable. Parent folders are created. In
  TEXT, `\n`, `\t`, `\r`, and `\\` are escapes.
- `--fake-clock MS`: the clock starts at MS milliseconds.
  Each clock read returns the current value, then advances
  one millisecond. Sleep advances the fake clock by the sleep
  length and does not really wait. Unix time reads the same
  fake clock.
- `--fake-random SEED`, also `--fake-seed`: the random stream
  restarts from SEED. `--seed N` sets both the property input
  stream and this stream.
- `--fake-stdin TEXT`: scripted input lines, escapes decoded
  as above. After the last line, reads answer end of input.
- `--fake-env NAME=VALUE`: the fixed environment, repeatable.
  Only these names are visible; the real environment cannot
  leak into a test.
- `--fake-console`: console and standard error printing is
  captured instead of printed. After a run the exact captured
  bytes go to standard error between `fake console begin` and
  `fake console end` markers, so stdout stays empty. In
  property runs the capture is discarded per case.

State resets before every run and before every property case:
seed files return, files the program wrote are gone, the
clock returns to its start, stdin rewinds, the random stream
restarts, and the captured console empties. That makes a
property case independent of the cases before it.

Network is not faked. It stays grant-locked exactly as
before, and no fake flag grants it. Window and audio are not
faked either. Fake services are an interpreter test feature:
native binaries are unchanged and ignore these flags.
`verify` prints a NOTE when fake flags are present, and
`emit-bin` warns on standard error.


## 19. All examples

Twenty-seven sealed single-file examples, plus one modules example
made of three sealed module files and a local package. Run
commands assume the tool is built with make. Outputs below are
exact, verified by running.

| Example | What it shows | Run | Expected output |
|---|---|---|---|
| hello.machina | Print a string literal | `./machina run examples/hello.machina` | `Hello from Machina` |
| fib.machina | Recursion, call, compare, jump if false | `./machina run examples/fib.machina` | `6765` |
| loop.machina | Loop summing 1 to 100000 | `./machina run examples/loop.machina` | `5000050000` |
| array.machina | Int array create, write, read | `./machina run examples/array.machina` | `150` |
| types.machina | Int, bool, and float printing | `./machina run examples/types.machina` | `7`, `true`, `7` on three lines |
| effects.machina | Clock and random effects, deterministic in the interpreter | `./machina run examples/effects.machina` | `12` in the interpreter; native random differs run to run, one number below 100 |
| ownership.machina | Clone, move, borrow, drop | `./machina run examples/ownership.machina` | `ownedowned`, then `24` |
| records.machina | Shapes, record new, get, split, builder | `./machina run examples/records.machina` | `30`, then `Bigyan 2026` |
| echo.machina | Read a line, print it back | `./machina run --allow-effects 3 examples/echo.machina` | The line you type, printed back |
| files.machina | Confined file write, close, reopen, read | `./machina run --allow-effects 17 examples/files.machina` | `written by numbers`, and note.txt created in the current folder with that text |
| maps.machina | Map put, get, remove, length | `./machina run examples/maps.machina` | `3`, `2`, `10` on three lines |
| contracts.machina | Require, refine range, ensure | `./machina run examples/contracts.machina` | `84` |
| squares.machina | Loop with locals, stranger-agent program | `./machina run examples/squares.machina` | `385` |
| race.machina | Framebuffer drawing, sleek supercar on a sunset highway, PPM save | `./machina run --allow-effects 49 examples/race.machina` | `true`, and race.ppm, a 960 by 540 picture, in the current folder |
| window.machina | Animated window, steering, keys | `./machina run --allow-effects 33 examples/window.machina` | With a display: `true` and an animated sunset highway with a lime supercar; arrows or A and D steer, ESC or close quits. Headless: `false`, clean exit |
| audio.machina | Engine rev tones and PCM write | `./machina run --allow-effects 129 examples/audio.machina` | With a device: `true` and you hear tones sweeping 70 to 420 hertz. Headless Linux: `false`, clean exit. Volume low first |
| power.machina | String power, sets, math | `./machina run examples/power.machina` | Lines: `machina numbers`, `MACHINA`, `6`, `machina`, `true`, `42`, `true`, `2.5`, `3.14159265358979`, `ababab`, `1 two 1`, `0.841470984807897`, `1.4142135623731`, `1024`, `true`, `true`, `false`, `true`, `3`, `true`, `true`, `2` |
| stats.machina | Statistics: mean, median, stddev, mode, percentile, correlation, regression, int sum and mean | `./machina run examples/stats.machina` | Lines: `mean 5`, `median 4.5`, `stddev 2`, `mode 4`, `percentile75 5.5`, `correlation 1`, `intercept 0`, `slope 2`, `int sum 14`, `int mean 2.8` |
| calculus.machina | Calculus: derivative, integral, gradient, root, minimize | `./machina run examples/calculus.machina` | Lines: `derivative sin at 1 0.540302305863103`, `integral sin 0 to pi 2.00000000000108`, `gradient x 5.99999999994575`, `gradient y 7.99999999989508`, `root sin 3.14159265358979`, `minimum 2` |
| cli.machina | Args, env, folder list, JSON, date, standard error | `./machina run --allow-effects 23 examples/cli.machina -- first second` with MACHINA_DEMO=hello set | Lines: `2`, `true`, `first`, `true`, `hello`, `true`, the sorted names in the current folder, `true`, `machina`, `true`, `42`, `true`, `true`, `true`, `2026-01-01T00:00:00.000Z`, `4`, `true`; standard error gets `cli demo stderr` |

| threads.machina | Producer thread sends squares 1 to 10 through a bounded channel, entry sums them | `./machina run --allow-effects 257 examples/threads.machina` | `385` |
| server.machina | Locked plain TCP loopback server and client in one program, tiny HTTP response written by hand | `./machina run --allow-effects 65 --allow-listen tcp:127.0.0.1:0 --allow-net tcp:127.0.0.1:0 examples/server.machina` | `HTTP/1.0 200 OK`, `Content-Type: text/plain`, blank line, `Hello from Machina server` |
| udp.machina | Locked UDP loopback echo in one program, bind and connect under exact grants | `./machina run --allow-effects 65 --allow-listen udp:127.0.0.1:0 --allow-net udp:127.0.0.1:0 examples/udp.machina` | `ping from Machina`, `pong from Machina`; without grants two blank lines |
| property.machina | Five property functions, ids 8001 to 8005, int, string, array, float, bool | `./machina prop examples/property.machina` | Five PASS lines, 100 cases each, seed 1; plain run prints `run: machina prop examples/property.machina` |
| tls.machina | Encrypted TLS client to localhost port 18443, certificate must name localhost | `./machina run --allow-effects 65 --allow-net tls:localhost:18443 examples/tls.machina`, plus `--tls-ca FILE` for a private or self-signed test server | The echoed `ping from Machina` from a TLS echo server; without the grant, or with an unverified certificate, one blank line and no program bytes sent |
| tls-server.machina | Encrypted TLS server on 127.0.0.1 port 18444, one HTTPS request, tiny HTTP response | `make tls-server-test` proves it end to end; by hand `./machina run --allow-effects 65 --allow-listen tls:127.0.0.1:18444 --tls-cert FILE --tls-key FILE examples/tls-server.machina` then `curl --cacert FILE https://127.0.0.1:18444/` | The request line printed, `pong from Machina` fetched by curl; without the grant one blank line and nothing listening; plain TCP refused |
| fake-services.machina | Fake file system, clock, random, stdin, and env in one deterministic run | `./machina run --allow-effects 31 --fake-file 'seed.txt=hello seed\nsecond line\n' --fake-clock 1000 --fake-random 42 --fake-stdin 'typed line\n' --fake-env MACHINA_FAKE=fake-env-value examples/fake-services.machina` | `hello seed`, `written in memory`, `out.txt`, `seed.txt`, `1000`, `1001`, `674`, `typed line`, `fake-env-value`; no real file created |
| data.machina | Split CSV-like text, join it back, string map lookup, result ok and error paths | `./machina run examples/data.machina` | `3`, `apple`, `apple,banana,cherry`, `truegreen`, `true42`, `falsenot found`, `7` |
| modules/demo.manifest | Three modules, one local package, imported shape, function number 5 defined in all three modules | `./machina run examples/modules/demo.manifest` | `Hello from a package`, `81`, `42` on three lines |

Every example verifies PASS with `./machina verify
examples/<name>.machina`, and the modules example with
`./machina verify examples/modules/demo.manifest`, with named
NOTEs for stronger effects and the Linux audio limit where they
apply.

## 20. How to extend Machina

Adding an opcode, the full workflow:

1. Check the repository head first. Sync from the maintainer
   commits before any job. Never overwrite them. The README
   opening is the maintainer wording and stays exact.
2. Pick a free number in the right hundred. Never change the
   meaning of a used number. A breaking change takes a new
   language format number, recorded in the dictionary.
3. Define semantics first: stack effect, operands, ownership,
   borrow or consume, allocation counting, traps with codes,
   effect needed, edge cases, hostile inputs.
4. Implement in one definition where possible: checker types and
   ownership, interpreter, native ARM64, native x86-64, emit-asm
   support or E300 refusal by name, explain wording with no
   unknown, verify parity.
5. Add tests: checker rejections, runtime edges, a crafted
   differential program interpreter against linux-x64, emit checks
   on the other targets, explain and verify wording. Extend the
   fuzz generator to emit the new operation.
6. Run make test, make test-asan, and make fuzz. Fix every bug
   found. Add regressions.
7. Update the dictionary, agent guide, checker document, security
   document, roadmap, guardrails if a rule changed, and this
   manual. Check this manual opcode dictionary against the source
   opcode table so none is missing.
8. Record the iteration in the maintainer private log, never in
   the repository. Count iterations honestly. Quality over count.
9. Push only at the maintainer explicit word. After a push, fetch
   the branch back at the exact commit and verify decisive content
   before calling it delivered. Git is the delivery; no zip per
   iteration.

Adding a type follows the same workflow, plus clone, drop, record
nesting, equality rules, and linear discipline if it holds a host
resource. Adding a host service follows it too, plus effect
declaration, grant rules, confinement, dummy failure shape, and
platform notes stated honestly.

## 21. Roadmap

Done through iteration 30: numeric source and dictionary, seal,
packed form, checker, ownership, records, builder, input, confined
files, maps, sets, float arrays, contracts and refinement, string
power, math, statistics, calculus, CLI power with args, env, JSON,
and dates, modules and local packages with link-time checking and
dead stripping, threads and channels with ownership-proved
race freedom, locked plain TCP network with runner grants,
 native binaries for linux-arm64, macos-arm64,
windows-x64, and linux-x64 with run proof on linux-x64, graphics
framebuffer, window on Mac, Linux, and Windows, audio, explain,
verify, guardrails, differential fuzzing.

Next domains, toward everything Python and Rust are useful for:

- More data power: map values beyond int, string set, split
  and join, JSON value type.
- Package registry and version ranges, with the hosting and
  installation end work. Local packages with exact versions are
  done; downloading is not.
- Network depth: TLS and UDP later, under the same locked
  grant rule. Plain TCP only today. Never a general
  unrestricted socket.
- Database access under the same capability discipline.
- Graphics: triangle fill, gradient, text rendering, more window
  events.
- Linux audio through ALSA. X11 authentication cookie support.
  Mac and Windows native run verdicts on real machines.
- Optimizer: native code generation does little optimization
  today, and the benchmark suite in tests/bench.py measures the
  gap against Python and C on the same workloads. Rust numbers
  wait on a machine with rustc installed. Runtime splitting by
  feature and the binary size pass landed in iteration 31.
- Compiler in Rust at last, staged: checker beside the C checker
  with agreement required, then interpreter, then emitters,
  byte-identical native binaries, zero external crates. Timing is
  the maintainer call. No Machina self-hosting while Machina is
  young; the compiler stays in a human-readable language.
- Trust additions: trust report, intent manifest checked against
  effects, second independent checker, reproducible builds, plain
  diff between program versions, program signing for author
  authenticity.
- End todo, at the end and not before: very easy free hosting
  like a package registry, GitHub Releases is a candidate, and
  very easy installation on Mac, Linux, and Windows, proved by a
  stranger reaching a first running program fast. A language dies
  when running it is hard.
- The racing game: a beautiful car racing game as a Mac desktop
  app, built using Machina, in its own separate repository that
  the maintainer creates. Proof demo, not the limit.

## 23. Modules and local packages

Modules belong to the language itself, like import in Python or
crates in Rust. A framework built in Machina later will be a
package. Modules and packages are the floor it stands on. There
are no new opcodes: modules are a link-time idea, and the linked
result is one ordinary sealed program, so every command, the
interpreter, pack, explain, verify, and emit-bin on all four
targets work on it unchanged.

### 23.1 Module files

A module is a numeric file like a program, but it starts with
1002 instead of 1001:

```text
1002 3 <module id> <entry function id or 0> <function count>
     <shape count> <seal: four numbers>
     <export count> (<kind> <id>)...
     <import count> (<kind> <local id> <module id> <export id>)...
then shapes and functions exactly as in a program
```

Kind 1 is a function. Kind 2 is a record shape. The entry
function id is 0 for a library module. Only the entry module of a
program needs an entry function.

An export names a function or shape other modules may import.
Everything not exported is private: importing it is refused with
E316, and calling a number the module neither defines nor
imports is refused with E318. A module may re-export a function
or shape it imported, by exporting the placeholder number.
Circular re-exports, where no module actually defines the thing,
are refused with E317.

An import gives the imported function or shape a local
placeholder number inside the importing module. Code calls the
placeholder exactly like a local function. The placeholder must
not collide with a function the module defines itself, E312.
Pick numbers far from your own, like 9001. An imported shape
also needs a placeholder shape declaration with the shapes,
written `3001 <local id> 1 1`. Its fields are ignored. The real
fields come from the exporting module at link time, and the
checker proves record construction, field access, and ownership
against the real fields on the merged program.

Shape identity is nominal across modules. The same imported
shape is the same type everywhere it is imported. Two shapes
with identical fields defined in different modules are different
types, and mixing them is a check error.

Circular imports between modules are supported. The linker
merges everything first and the checker proves the whole, so
mutual recursion across modules works: an even module and an odd
module calling each other is a test case in the suite.

### 23.2 Manifests and local packages

Paths and package names are letters, and Machina source is
numbers only, so the file list lives in a small text manifest.
One line per fact. Blank lines and lines starting with # are
ignored. Anything else is refused with E320.

```text
name modules-demo
version 1.0.0
license Apache-2.0
entry main.machina
module 2 mathx.machina
depend 7 greeter 1.0.0
```

- `name`, `version`, `license`, and `entry` are required, once
  each. Version is three numbers with dots, like 1.0.0.
- `entry` is the entry module file. Its module id is read from
  the file. It is not listed again as a module.
- `module <id> <file>` lists another module of this program or
  package. The id must match the id inside the file, E327.
  Imports name modules by this id.
- `depend <alias> <folder> <version>` depends on a local
  package: a folder on this machine holding a file named
  machina.manifest, with the same line format. Imports name the
  package entry module by the alias number. The version must
  match the package manifest version exactly, E322. There are
  no version ranges yet.
- `export function <id>` and `export shape <id>` in a package
  manifest declare its exported surface. When present, imports
  from outside may use only the listed numbers, even if the
  entry module exports more, E316. When absent, the entry
  module exports are the surface.

A package is local only. There is no registry and no
downloading. Hosting and easy installation are end work, with
the registry question decided then. Circular package
dependencies are refused with E323, even though circular module
imports are supported: a package circle has no first folder to
trust, and nothing needs it yet.

Module ids are scoped to one manifest. Two packages may both
have a module 2. Inside one manifest, a module id and a package
alias share one number space and must not collide, E324. One
file is one module: listing the same file twice, in one
manifest or two, is refused with E324.

### 23.3 Linking

```text
./machina seal examples/modules/main.machina
./machina seal examples/modules/mathx.machina
./machina seal examples/modules/greeter/greeter.machina
./machina link examples/modules/demo.manifest demo.machina
./machina run demo.machina
```

Sealing a module validates its structure and writes its module
seal. It is not the full check: imported functions have no
signature until link time. The link step verifies every module
seal, E314, so editing a module without resealing it is caught
by name. Then it renumbers every function and shape densely
from 1 in load order, so the same local number in three modules
never collides, and the same modules always link to the same
numbers. It rewrites CALL operands, calculus function operands
860 to 865, RECORD_NEW shape operands, and every record type
number in function headers and shape fields.

Then the ordinary checker proves the whole merged program:
types, stack shape, definite assignment, ownership, and
declared effects across module boundaries. A caller must
declare every effect an imported callee uses, E172 inside
E319. Broken dead code still refuses the link, because the
check runs before stripping. After the check, functions
unreachable from the entry point and shapes they alone used are
stripped, like pack, and the result is sealed as one program
and checked again exactly as written out.

The link report counts modules, manifests, functions kept,
unreachable functions stripped, shapes kept, and unreferenced
imports. An import nobody references is still validated, then
reported and stripped with the dead code. A dangling import
that names a private or missing thing refuses the link even if
nobody calls it.

Every command that takes a program also takes a manifest
directly and links in memory first:

```text
./machina run examples/modules/demo.manifest
./machina check examples/modules/demo.manifest
./machina verify examples/modules/demo.manifest
./machina explain examples/modules/demo.manifest
./machina pack examples/modules/demo.manifest demo.machbin
./machina emit-bin --target linux-x64 examples/modules/demo.manifest demo
```

Explain on a manifest adds the module structure to the plain
summary: each manifest with name, version, and license, and
each module with its file, its exports, and its declared
effects. Explain on a linked file shows the one program, because
that is all the file holds.

### 23.4 Confinement and limits

Module and entry paths in a manifest are relative, contain no
parent steps, and must resolve inside the manifest folder.
Symlink escapes are refused, E321. A dependency path is the one
explicit step outside: the user wrote it in their own manifest.
The package manifest must sit inside the package folder, and
the package module paths are then confined to the package
folder. Nothing is fetched from a network. A manifest is plain
text the user controls and is not sealed; the module files it
names are sealed, and the linked program is sealed.

Limits: 64 modules and 32 manifests in one program, package
nesting depth 8, re-export chains 64, 1024 exports and 1024
imports per module, manifest at most 65536 bytes and 512 lines,
modules together at most 2000000 numbers, and the linked
program inside the ordinary limits of 1024 functions and 240
shapes. Past a limit the linker refuses with E311 or E325 and
names it.

### 23.5 Honest limits

- No registry, no downloading, no version ranges. Exact version
  match on a local folder only. Hosting and installation are
  end work.
- No separate compilation. Every link checks the merged
  program, with incremental checking reusing unchanged
  functions (chapter 9.1).
- No generics across modules, because the language has no
  generics yet anywhere. A library function has one signature.
- Module sealing is structural, not a full check. The full
  proof is the link. An unlinked module must never be run, and
  the tool refuses: run takes a program or a manifest.
- The manifest is not sealed and carries no signature. Anyone
  who can edit the manifest can point it at different sealed
  modules. The linked seal proves the numbers that were linked,
  and explain on the manifest names what went in.
- Dead code is checked, then stripped. A broken private
  function nobody calls still refuses the link. That is the
  pack behavior too, kept on purpose.

## 24. Concurrency: threads and channels

Iteration 29 adds real operating system threads and typed
channels. The design goal is data-race-free by construction
through ownership. There is no shared mutable state, no locks
exposed to programs, and no unsafe operation. A value crosses
between threads only by moving: into a spawned thread as an
argument, back through join as the result, or through a channel
from the send end to the receive end. While a value is on the
other side, the checker proves the first side cannot touch it,
because the move consumed it.

Every concurrency operation needs effect 256 declared in the
function, and the runner must grant it explicitly, for example
`--allow-effects 257` for console plus concurrency. It is never
in the default grant. Explain shows it in plain words: the
program can start threads and pass values between them through
channels. Verify notes it by name.

### 24.1 Spawn and join

THREAD_SPAWN (930) takes a function number and an argument
count, like CALL. The arguments on the stack move into the new
thread. The checker proves the function exists, the argument
count and types match, every argument is sendable, the spawned
function effects are a subset of the spawner effects, and the
return type can cross back. Spawn pushes a thread handle, then
an ok bool. Ok false means the thread did not start, because
the live thread limit was reached or the operating system
refused. The arguments are dropped in that case, and the handle
is a dummy that must still be joined once.

The handle is a linear owned value. Its type token is
1000000 plus the result type token, so a handle returning an
integer is 1000001 and a handle returning nothing is 1000000.
THREAD_JOIN (931) consumes the handle and pushes the result,
when the result type is not void, then an ok bool. Join waits
for the thread to finish. Dropping a handle local joins it and
discards the result. There is no detach and no cancellation.

A thread that traps does not crash the process and does not
hurt other threads. Join answers ok false and a dummy zero
value of the result type: 0, false, an empty string or array,
a zeroed record. The main thread trapping still ends the
process with the trap message, as before. Halt inside a spawned
thread ends that thread like a void return, and join answers
the dummy result with ok true in the interpreter; native code
returns from the function the same way.

### 24.2 Channels

CHAN_NEW (932) takes an element type token as its operand and
pops a capacity integer. Capacity must be 1 to 1024; outside
that range traps R030. It pushes the send end, then the
receive end. The send end type token is 2000000 plus the
element type token. The receive end token is 3000000 plus the
element token. A channel of integers has ends 2000001 and
3000001.

Each end has exactly one owner. Ends are linear, moved, never
cloned: one producer, one consumer. Send and receive borrow
the end, so the end stays below the answer on the stack and is
stored back into its local after each use, the same pattern as
arrays and files.

CHAN_SEND (933) pops the value above the borrowed send end and
pushes ok. The value moves in either way: when ok is false the
value was dropped, not returned. Send waits while the channel
is full. CHAN_RECV (934) pushes the value, then ok, above the
borrowed receive end. Receive waits while the channel is empty
and the send end is open. Values arrive in send order.
CHAN_TRY_SEND (935) and CHAN_TRY_RECV (936) never wait: a full
channel refuses try-send with ok false, an empty open channel
answers try-receive with a dummy value and ok false.

CHAN_CLOSE_SEND (937) consumes the send end. The receiver
drains the values still queued, then receive answers a dummy
value and ok false. CHAN_CLOSE_RECV (938) consumes the receive
end. Senders waiting for room wake and their send answers ok
false, dropping the value. Dropping an end local closes that
end. The channel memory is freed once both ends are closed,
dropping any values still queued.

Deadlock is possible and is not detected. A blocking receive
on an empty open channel whose sender never sends and never
closes waits forever. The same holds for a blocking send on a
full channel whose receiver never receives and never closes.
Close wakes waiters on both sides. Design pipelines so every
send end is closed when the producer is done, as the threads
example does.

### 24.3 Sendable types

Only types safe to move across threads may cross. Sendable:
int, float, bool, string, array, builder, map, float array,
framebuffer, set, a record whose fields are all sendable, and
channel ends as spawn arguments, which is how a producer
receives its send end. Not sendable: file, window, audio,
thread handle, and a record containing any of those. A channel
element must be sendable data: never void, never a handle or
an end, so channels of channels do not exist yet. A thread
result cannot be a channel end. Handles and ends cannot be
record fields: records are data, handles are linear
capabilities. The checker refuses violations with named errors
E330 to E339.

### 24.4 Limits and budgets

At most 64 unjoined spawned threads live at once. At most 1024
channels live at once; over the limit, CHAN_NEW answers dummy
closed ends whose send and receive answer false. Channel
capacity is 1 to 1024 values. Each spawned thread gets an
8 MiB stack. Spawn failure is a value, ok false, never a trap.
THREAD_SLEEP_MS (939) sleeps the current thread, clamped to
0 to 60000 milliseconds. THREAD_YIELD (940) offers the
processor to other threads.

The interpreter instruction budget and allocation budget are
shared across all threads, counted atomically, so spawning
cannot multiply the budget. Native code enforces the shared
allocation budget under the allocator lock. The native
instruction budget is not enforced, as before concurrency.

Input, window open and close, and audio open and close are
serialized by one host lock inside the runtime, because those
devices are singletons. Window and audio values are not
sendable, so they stay in their creating thread. Printing is
one write per print operation; lines from two threads can
interleave at write granularity.

### 24.5 Native concurrency

Emit-bin supports concurrency on all four targets, only in
programs that use it. Linux uses clone and futex syscalls in
the static ELF, no libc. macOS resolves pthread functions from
libSystem through the same dlopen and dlsym binding as window
and audio, with an 8 MiB thread stack set through the pthread
attributes. Windows imports CreateThread and the critical
section and condition variable functions from kernel32, only
in concurrency programs. Non-concurrency binaries gain only
the R030 trap stub every binary carries: fib is still 2384
bytes on linux-x64 and 16540 bytes on macos-arm64, and 2040
bytes on linux-arm64. The threads example is 13416 bytes
on linux-x64, 11856 on linux-arm64, 33020 on macos-arm64, and
14848 on windows-x64. Linux-x64 native run proof matches the
interpreter. Mac, ARM64 Linux, and Windows native run verdicts
wait on real machines, as with window and audio.

One honest native difference: when a native spawned thread
traps, values held in its frames may leak until the process
ends. The interpreter drops them. Join answers the same dummy
result and ok false on every backend.

### 24.6 Honest limits

No async or await. No shared memory and no atomics exposed to
programs. No thread priorities, no cancellation, no detach.
One producer and one consumer per channel. No channels of
channels. No deadlock detection. Thread result cannot be a
channel end. Handles and ends cannot be record fields.



## 25. Locked network: TCP, UDP, and TLS

Iteration 30 adds network, locked. Never a general unrestricted
socket. The program declares network effect 64. The runner grants
only an approved host, port, and protocol. Explain shows the
permission in plain words before running. Limits apply to time,
response size, and connection count. No grant means no network.

Grant syntax, exact:

```sh
--allow-net tcp:HOST:PORT
--allow-listen tcp:HOST:PORT
--allow-net udp:HOST:PORT
--allow-listen udp:HOST:PORT
--allow-net tcp:[::1]:PORT
--allow-listen udp:[::1]:PORT
--allow-net tls:HOST:PORT
--allow-net tls:[::1]:PORT
--allow-listen tls:HOST:PORT
--allow-listen tls:[::1]:PORT
```

Both grants are required together: effect 64 in
`--allow-effects`, and one exact destination grant per connect
or listen destination. Multiple grants are allowed, at most 16.
Parsing is strict: the protocol word is `tcp`, `udp`, or `tls`, the host
is a hostname, a strict IPv4 literal, or a bracketed IPv6
literal, the port is decimal with no
leading zeros, 0 to 65535. No wildcards. Host matching is exact
after ASCII lowercasing. An invalid grant is a runner error
before the program starts, exit 2. A listen grant never allows
connecting, and a connect grant never allows listening.

TCP and UDP are plain; their bytes are visible on the wire.
TLS is encrypted, iteration 39, following the audited design
in docs/tls-design.md. IPv4 and IPv6
both work: grants bracket IPv6 literals, `tcp:[::1]:PORT`, and
in a program the host string may be `::1` or `[::1]`, both
canonicalized to one host. Native binaries accept the IPv6
forms `::`, `::1`, and the full eight-group form. HTTP is
program level, built from strings and JSON already in the
language; there is no HTTP stack. The server example writes a
tiny HTTP response by hand.

UDP, iteration 35: UDP_BIND (958) binds under a listen grant,
UDP_CONNECT (959) connects to one peer under a net grant,
UDP_SEND (960) and UDP_RECV (961) move one datagram each,
UDP_PORT (962) reads the bound port. UDP sockets reuse the
connection type and close with NET_CLOSE_CONN (955). A bound
socket replies to the last sender it received from; replying
connects it to that sender, so later datagrams come only from
that peer. One datagram is at most 16384 bytes; a larger send
writes nothing. At most 100000 datagrams per socket. A TCP
grant never allows UDP and a UDP grant never allows TCP. An
ungranted UDP destination sends no datagram.

TLS client, iterations 39, 40, and 41, Route A from docs/tls-design.md:
TLS_CONNECT (963) connects encrypted TLS only under a
`--allow-net tls:HOST:PORT` grant. A `tcp:` grant never allows
TLS and a `tls:` grant never allows plain TCP. The operating
system TLS stack does the work, loaded at run time: Linux uses
OpenSSL `libssl.so.3` through dlopen, macOS uses
SecureTransport and CoreFoundation from their fixed framework
paths through dlopen, and Windows uses Schannel through
secur32.dll plus the certificate chain API through
crypt32.dll through LoadLibrary, no link dependency, and a
missing library or symbol fails closed, never plain. On macOS the handshake breaks on server
authentication and a fresh SecTrust object built from the peer
certificates is evaluated with an SSL policy naming the granted
host, system anchors, plus the runner CA anchor when given;
only a true evaluation continues, and a failure names Apple
error detail on stderr for the runner.
SecureTransport is deprecated by Apple in favor of Network
framework but still ships and layers TLS on the granted socket;
if Apple removes it, TLS_CONNECT answers ok false, never plain.
The macOS branch was stub-compiled on Linux, then proved on
the maintainer MacBook on 2027-01-01: ungranted blank,
self-signed rejected, `--tls-ca` accepted, pong received. On
Windows the credential uses manual credential validation, so
Schannel never decides trust: after the
InitializeSecurityContext handshake loop and before one
program byte, the peer certificate must pass
CertGetCertificateChain and CertVerifyCertificateChainPolicy
under the SSL policy naming the granted host, IP literal
included, with dwError zero. The runner `--tls-ca` anchor
joins an extra memory store for chain building; the policy
ignores an unknown CA only when the chain top is byte for
byte that anchor, and hostname, expiry, and usage checks
still run. Only TLS 1.2 and TLS 1.3 are enabled, strong
crypto is required, ALPN http/1.1 rides the first handshake
call, read and write use DecryptMessage and EncryptMessage
with the context stream sizes, decrypted leftover and extra
ciphertext are buffered, a renegotiation re-verifies the
peer, and a client certificate request fails closed. Chain
building is cache-only for URL retrieval, so no AIA or
revocation fetch breaks the grant rule. The Windows branch
is proved on a GitHub Actions Windows runner on
2027-01-01, commit f020b6ec: ungranted blank, no-CA
rejected, with-CA pong, Linux guard job green in the
same run. The first real Windows CI compile found
portability errors in the whole tool, a Windows macro
name, missing declarations, a narrow cursor resource
name, and Microsoft format rules; those are fixed, with
canonical_path spelling realpath on Windows through
_fullpath plus GetFinalPathNameByHandle. The SCHANNEL_CRED form may negotiate
TLS 1.2 rather than TLS 1.3 on some Windows versions, the
floor holds either way, and suite selection is the Schannel
strong-crypto set rather than the explicit authenticated
encryption list Linux and macOS enforce. Certificate chain to a
trusted root, expiry, and hostname against the granted name
are verified before one program byte is sent. SNI carries the
granted hostname, IP literals send no SNI and need an IP
subject alternative name, ALPN offers `http/1.1` only, TLS 1.3
is preferred with a TLS 1.2 floor, and only authenticated
encryption suites with forward secrecy are offered. There is
no insecure bypass in any flag, environment variable, or
opcode. The runner may name one extra CA file with
`--tls-ca FILE` for a private or self-signed test server; the
program cannot set, read, or widen it, and every other check
still runs. A verification failure answers a dummy connection
and ok false, sends no program bytes, and names the reason on
stderr for the runner; the program sees only ok false. Read,
write, and close reuse NET_READ, NET_WRITE, and
NET_CLOSE_CONN, with the same byte caps counted on plaintext
and the handshake inside one 5 second deadline. Revocation
checking is whatever the operating system stack does; Machina
adds no revocation side channel that would break the grant
rule.
TLS server, iterations 42, 43, and 44: NET_LISTEN under
an exact tls listen grant makes a TLS listener and
TLS_ACCEPT (964) completes the server handshake inside
5 seconds before the program sees a connection. Runner
--tls-cert and --tls-key together supply the identity;
bad or mismatched files exit 2 before anything runs and
the key never enters the program. TLS 1.2 floor, ALPN
http/1.1, SNI ignored with one certificate, no client
certificate requested, plain TCP refused with no
plaintext. Linux through OpenSSL, macOS through
SecureTransport with a SecIdentity built in memory, no
keychain, proved on a real Mac 2027-01-02, and Windows
through Schannel AcceptSecurityContext with the chain in
a memory certificate store and the key as an NCrypt
import under a random name in the machine key store,
finalized, deleted on close, because Schannel as
SYSTEM cannot use an ephemeral key or a user store
key for server credentials, and a crash can orphan
the named key. Credential acquire tries SCH_CREDENTIALS version 5 with TLS parameters disabling everything below TLS 1.2, then version 5 plain, then legacy version 4, then a PFX re-import route, then for RSA keys a legacy CryptoAPI machine container route, each form logged with its status and the winning form cached. Allow-export is set on the named key before finalize, because setting it after finalize is refused; that is the honest export window: if a direct form wins, the named key stays exportable in its store until deleted on close, and if the PFX or CryptoAPI route wins, the direct key is deleted at once. The PFX export uses a random password, blob and password are wiped, the imported key is set non-exportable, a persisted imported key is deleted on close, and the CryptoAPI container is random-named and deleted on close. mismatched pair
refused by public half compare; Windows server built,
proved in the GitHub Actions Windows run
2027-01-02, all green, extended check script server
cases included, no workflow change needed. Prove it with
make tls-server-test on Linux or Mac.
Native TLS, iteration 45 linux-x64, iteration 46
macos-arm64, and iteration 47 windows-x64: a linux-x64 program using TLS_CONNECT (963)
or TLS_ACCEPT (964) emits a dynamic ELF whose only
needed library is libc.so.6 and whose only imports are
dlopen and dlsym. OpenSSL libssl and libcrypto resolve
at run time like the Linux interpreter, every symbol
checked. A macos-arm64 program using them carries the
Mach-O binding for dlopen and dlsym only from libSystem
and emitted ARM64 code resolves SecureTransport and
Security from fixed framework paths at run time, every
required symbol checked, constants that are variables
holding CF object pointers dereferenced once after
dlsym and callback tables kept at their direct address,
server identity in memory with no keychain. Built, with
Mach-O structure, TLS strings only in TLS binaries, and
non-TLS Mac byte identity checked in the suite; the
MacBook run verdict is pending. A windows-x64 program that uses them emits a PE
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
workflow change. A missing library,
framework, DLL, or symbol answers a dummy handle and ok
false, never plain TCP, and the program still starts
unless runner cert and key validation cannot pass.
The ELF carries PT_INTERP, PT_DYNAMIC, a SysV hash,
dynamic symbols, JUMP_SLOT relocations, PLT stubs, and a
GOT, all written by Machina with no assembler and no
linker. The trust trade is plain: a native TLS program
depends on the system dynamic loader, libc, and OpenSSL,
where every other linux-x64 program is a static ELF with
raw syscalls and no imports, byte for byte unchanged,
hello 1616 bytes and fib 1152 bytes. Every non-TLS Mac
program keeps its exact old bytes too, checked by hash
for hello, fib, window, server, and audio. Native TLS
hosts are IP literals only; a hostname is refused
honestly. Linux-arm64 refuses the TLS
opcodes by name with E300, and emit-asm refuses them
too. The native binary parses --allow-effects,
--allow-net, --allow-listen, --tls-ca, --tls-cert, and
--tls-key from its command line, validates the runner
files at startup like the interpreter with exit 2 on bad
or mismatched files, checks grants before any socket,
builds server identity before the listener socket, and
keeps certificate verification mandatory with no insecure
bypass. Stage logs mirror the interpreter TLS lines. A
program must use 963 or 964 to carry the native TLS
runtime: a plain-only native program given a tls grant
answers a bad grant, and the TLS file flags stay program
arguments there. TLS calls from spawned native threads
are not proved; use TLS on the main thread. MacBook
proof steps, exact and simple. If a step is done, you
can skip it. One idea per step: open Terminal on the
MacBook; go to the machina folder; run
`make native-tls-mac-test`; wait for it to finish; check
five PASS lines: ungranted blank, self-signed rejected,
with CA pong, server encrypted pong, plain refused. The
script deletes its test certificate, key, and binaries.
Send the full output back. To test the
client by hand, run `make tls-test-server` in one terminal.
It makes a fresh 127.0.0.1 test certificate with the CA marks
macOS requires, listens on port 18443, prints the exact client
command for a second terminal, and answers `pong from
Machina` on its own. It must answer on its own: a TLS read
waits at most 5 seconds, so a person typing a reply at a
manual server such as `openssl s_server` is too slow and the
read ends with a blank line at the deadline. Delete
`tls-test-cert.pem` and `tls-test-key.pem` after the test;
never commit them.

Windows hand test, exact steps. If a step is done, you can
skip it. One idea per step:

1. Install Python and OpenSSL on Windows. Put both on PATH.
   The test server needs them: it runs Python, and Python
   runs `openssl` to make the test certificate. In MSYS2,
   open the UCRT64 shell and install the ucrt packages:
   `mingw-w64-ucrt-x86_64-gcc`, `-make`, `-python`, and
   `-openssl` with that same prefix. The mingw make package
   installs `mingw32-make.exe`, not `make.exe`, so plain
   `make` is command not found on Windows.
2. Build the tool with mingw-w64:
   `mingw32-make CC=gcc DL_LIBS="-luser32 -lgdi32 -lwinmm -lws2_32"`.
   No secur32 or crypt32 link flag is needed: Schannel and
   the certificate chain API load at run time.
3. In terminal 1, in the machina folder, start the server:
   `mingw32-make PYTHON=python tls-test-server`, or
   `python tests\tls-test-server.py`.
   It makes `tls-test-cert.pem` and `tls-test-key.pem` and
   listens on localhost port 18443.
4. In terminal 2, in the same folder, run with no grant:
   `.\machina.exe run --allow-effects 65 examples\tls.machina`.
   Expect one blank line. Nothing was sent.
5. Run granted, with no CA:
   `.\machina.exe run --allow-effects 65 --allow-net tls:localhost:18443 examples\tls.machina`.
   Expect one blank line, and a `tls:` refusal on stderr.
   The self-signed certificate is rejected.
6. Run granted, with the test CA:
   `.\machina.exe run --allow-effects 65 --allow-net tls:localhost:18443 --tls-ca tls-test-cert.pem examples\tls.machina`.
   Expect: `pong from Machina`.
7. Stop the server in terminal 1 with Ctrl+C.
8. Delete the test files: `del tls-test-cert.pem tls-test-key.pem`.
   Never commit them.

The runtime checks the grant before DNS and before any socket.
An ungranted destination answers ok false, with no connection
attempted and no DNS lookup leaked. A granted hostname is
resolved once, and the connection goes to the resolved address;
there is no second lookup. A granted hostname may resolve to a
private address: granting the name is the runner trusting that
name, and local network grants are the runner choice. IP literal
grants need no DNS. Native binaries do not resolve hostnames:
native grants match by name, but native connect and listen
answer ok false for a non-IP host. Use IP literals natively.

Port 0 is ephemeral, and only when the grant itself says port 0.
A listen grant `tcp:127.0.0.1:0` lets the operating system pick
a free port; NET_LISTENER_PORT (957) reads it back. A connect
grant `tcp:127.0.0.1:0` allows connecting only to a live
listener this same run created under a port 0 listen grant on
the same host, at its actual bound port. It never reaches a
port another process opened. That is how the example and the
tests run on loopback with no fixed port and no broad grant.

Types: listener is 14, connection is 15. Both are owned and
linear: close exactly once with 955 or 956, or drop, which
closes. A record can hold one and is linear too. Clone and POP
are refused by the checker. A failed or refused open answers a
dummy handle and ok false; the dummy must still be closed once,
and closing it succeeds. Operations on a dummy answer ok false.

Limits, enforced in the interpreter and in native binaries:
at most 64 live connections, 16 live listeners and UDP binds,
1024 total
connections per run counting connect and accept, 16 grants,
read chunk 1 to 65536 bytes, 16 MiB in and 16 MiB out per
connection. Connect, accept, read, and write each time out
after 5 seconds. End of stream, timeout, and errors are ok
false values, never silent. Partial writes are looped until
done, timeout, or error, and the count says how many bytes
left before failure.

A connection or listener is not sendable across threads. The
checker refuses it as a spawn argument, a thread result, and a
channel element, including inside a record. Each thread may
open its own connections. A server handling many clients either
serves one connection at a time in an accept loop, or accepts
on one thread and passes request and response strings through
channels to worker threads that never hold the connection. Read
until your protocol says the request is complete, for example
the double carriage return line feed of HTTP, or ok false; one
read is not a whole request in general.

Native binaries receive grants the same way: the emitted
runtime parses `--allow-effects`, `--allow-net`, and
`--allow-listen` from its own command line with the same
strictness, and a bad grant exits 2 before the entry function.
Grant flags stay visible in the native argument list. Linux
uses raw socket syscalls in the static ELF. Mac uses direct
socket syscalls, no library binding needed. Windows imports
ws2_32 only in network programs. Non-network binaries carry
none of this runtime.

Redirects are the program problem: a redirect is bytes the
program reads, and following it to a new host needs a grant for
that host too. The program cannot widen its own grant.

Example:

```sh
./machina run --allow-effects 65 --allow-listen tcp:127.0.0.1:0 --allow-net tcp:127.0.0.1:0 examples/server.machina
```

It prints the tiny HTTP response it served itself on loopback.
Without the destination grants it prints an empty line: every
open is refused as a value, and no socket is touched.

## 26. Glossary

- Affine: an owned value that may be dropped but never copied
  silently. Records and heap values are affine; linear values are
  stricter.
- Allocation budget: the cap on heap allocations per run, default
  10000000, trap R011.
- Borrow: a read that leaves the owner on the stack below the
  result.
- Checker: the program that proves types, stack shape, ownership,
  effects, and contracts before running.
- Clone: explicit deep copy, opcode 108. The cost is visible.
- Derivative: numeric central difference of a named function,
  opcode 860. Partial and gradient are 861 and 862.
- Confinement: file access limited to an allowed directory
  subtree.
- Contract: ASSERT, REQUIRE, or ENSURE. A checked promise with
  blame. Not a proof.
- Dictionary: the fixed meaning of every number, chapter 8 and
  language.md.
- Dummy: the failure value from a refused open. Still linear,
  must be closed once, operations answer false or zero.
- Effect: a declared host capability, a number in the function
  header.
- Emit-asm: assembly text emission, scalar scaffolding.
- Emit-bin: direct numeric machine code and executable file
  writing, no assembler, no linker.
- Explain: plain summary and pseudocode from numbers, by fixed
  rules.
- Framebuffer: a picture in memory, type 10.
- Grant: the runner permission mask for stronger effects.
- Guardrails: the loop and rules that keep agent work verified,
  GUARDRAILS.md.
- Instruction budget: the cap on executed instructions per run,
  default 100000000, trap R001. Interpreter only.
- Iteration: one counted round of building and proof. Quality
  signal, not a quota.
- Linear: consumed exactly once. Files, windows, audio devices.
- Manifest: the small text file listing module files and local
  package dependencies, chapter 23.
- Module: one numeric file starting with 1002, declaring
  exports and imports by number.
- Move: ownership transfer. The old slot is empty.
- Package: a local folder with a machina.manifest, depended on
  by path and exact version. No registry yet.
- Placeholder: the local number an import gives an imported
  function or shape inside the importing module.
- Opcode: an instruction number.
- Owned: exactly one owner at a time, proved by the checker.
- Packed form: the varint distribution form, .machbin.
- Percentile: rank = percent / 100 * (n - 1) into the sorted
  copy, linear interpolation, opcode 850. Median is percentile
  50.
- Parity: interpreter and native giving the same answer, byte
  exact where claimed.
- Seal: the SHA-256 integrity digest in the header. Not a
  signature.
- Shape: a record type declaration, 3001.
- Slot: a parameter or local position in a function.
- Stranger test: a fresh agent learning Machina from docs alone.
- Trap: a runtime error that stops the program with an R code.
- Verify: the one-gate PASS or FAIL verdict before shipping.
