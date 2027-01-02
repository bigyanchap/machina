# The Machina checker

Machina code is written by machines and basically not for humans to read (although there is decoding the opcodes feature using explain), so the checker is the safety net. It runs before sealing and before running.
A program that fails a check does not run and cannot be sealed.

The design follows modern checked languages: a
complete verdict, fast, covering types, what a function touches, and
the contracts between functions, before the program runs at all.

## What is checked

1. **Form.** Source is digits and whitespace only. The header, function
   markers, counts, and instruction operands parse exactly, with
   nothing left over.
2. **Integrity.** The header carries a SHA-256 seal over every
   number after it. One changed digit anywhere fails the check
   (E100), and nobody can craft a different program with the same
   seal. `machina seal` writes the seal, and only after the rest of
   the check passes, so a sealed program is a checked program. The
   seal is not a signature: anyone can reseal a changed program.
   See [../SECURITY.md](../SECURITY.md).
3. **Types on every path.** The checker walks every reachable path
   through every function, tracking the type of every stack slot and
   local. Arithmetic on mixed types, printing the wrong type, storing
   a bool into an int local: all rejected before run time.
4. **Stack shape.** Where two paths merge, the stack must have the
   same depth and the same types. A loop that leaves one more value
   each time around is rejected, not discovered in production.
5. **Definite assignment.** A local may be read only if it is written
   on every path to the read.
6. **Declared effects.** Printing needs the console effect, the clock
   needs the clock effect, randomness needs the random effect. A
   caller must declare every effect its callees use, so a function's
   header is an honest list of everything it can touch, directly or
   through calls.
7. **Call contracts.** The callee exists, the argument count matches,
   argument types match in order.
8. **Returns.** A void function returns with an empty stack. A value
   function returns with exactly one value of the declared type. Every
   function has a reachable return or halt, and control never falls
   off the end.
9. **Ownership.** Strings and arrays have exactly one owner. Moves,
   clones, drops, borrows, use after move, leaks at return, and
   ownership disagreement between paths are all checked (E210-E214).
   There is no garbage collector and no reference counting; the proof
   is compile-time, so it costs nothing at run time.
10. **Ranges.** Signs and bools are 0 or 1, jump targets are inside the
   function, slots exist, string codepoints are valid Unicode, effect
   masks use only known effects.
11. **Modules.** Sealing a module validates its structure and writes
   its module seal. Linking verifies every module seal, refuses
   imports of private functions and shapes by name, renumbers and
   rewrites references, and then runs this whole checker on the
   merged program before stripping dead code. Effects count across
   module boundaries: a caller must declare every effect an
   imported callee uses. Circular module imports are supported.

Unreachable instructions produce a warning, not an error, in version 3.

## What is not checked yet

Honest list, in roadmap order: refinement types such as
"int between 1 and 12", incremental rechecking of only what changed,
property-based tests inside the language, and model checking. These
are the checking mechanisms Machina adopts next. See
[roadmap.md](roadmap.md).

## Error codes

Parse and form errors are E0xx, checker errors E1xx and E2xx, module
link errors E310-E329, concurrency errors E330-E339, network errors E340-E345, data errors E346-E363, UDP errors E364-E367, signing errors
E368-E370 (manifest with --require-signature, unsigned,
signature or key mismatch), TLS errors E371-E372
(TLS_CONNECT operand types, TLS_ACCEPT needs a listener), runtime errors R0xx. The message always names the function, instruction index, and
opcode when it can.

| Code | Meaning |
|---|---|
| E001 | Source contains a character that is not a digit or whitespace. |
| E002 | A number is too large. |
| E010-E027 | Header, function, or instruction structure is wrong: missing numbers, unknown opcode, duplicate function, bad type or effect numbers, extra numbers after the last function, missing entry function. |
| E100 | Seal mismatch. The program changed after sealing, or was never sealed. |
| E003-E008 | File or token limits exceeded, or a packed program is truncated, non-canonical, or sealed in the wrong form. |
| E200 | The program declares effects this run did not grant. |
| E101-E103 | Paths disagree: stack depth, stack type, or a local's type differs between paths. |
| E110-E111 | Stack too deep, or stack underflow. |
| E120 | A host effect is used without being declared. |
| E130-E133 | Bad literal: sign, integer magnitude, float scale, or bool out of range. |
| E140-E144 | Arithmetic, equality, comparison, or logic on wrong types. |
| E150-E152 | Local does not exist, may be read before written, or stored with the wrong type. |
| E160-E161 | Jump target outside the function, or conditional jump on a non-bool. |
| E170-E173 | Call to unknown function, wrong argument count, undeclared callee effects, or wrong argument type. |
| E180-E187 | Return shape wrong, HALT outside the entry function, control falls off the end, no reachable exit, bad entry function. |
| E190-E198 | Array, string, print, random, or conversion on wrong types. |
| E210-E214 | Ownership: DUP of an owned value, CLONE of a copy type, owned local still held at return or halt, ownership disagreement between paths, use after move or drop. |
| E215-E227 | String building, builder, and record operations on wrong types, unknown shape, field type mismatch, or copying an owned field out. |
| E254-E259 | Graphics operations on wrong types: framebuffer creation, drawing, pixel read, size read, save, and blit. |
| E260-E264 | Window operations on wrong types: open, present, poll key, close, and sleep. Windows are linear like files: POP or CLONE of a window, or of a record holding one, is E228 or E229, and a window still held at return or halt is E212. |
| E265-E269 | Audio operations on wrong types: open, write, space, close, and tone. Audio devices are linear like files and windows: POP or CLONE of a device, or of a record holding one, is E228 or E229, and a device still held at return or halt is E212. |
| E247-E253 | Contract and range operations on wrong types, bad range operands, provably false contract, division by a literal zero, known value outside a refined range. The checker tracks known constants through arithmetic, comparisons, logic, locals, and path merges; a constant survives a merge only if both paths agree. |
| E234-E246 | Array, map, and float array operations on wrong types. |
| E228-E233 | Linear file discarded, cloned, or set over; input and file operations on wrong types. File and input operations also need their declared effect (E120) and a run grant (E200). |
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
| E290 | Calculus target signature is wrong: derivative, integral, root, and minimize need one float parameter and a float return; partial and gradient need one float array parameter and a float return. |
| E291 | Calculus callee effects are not declared by the caller. |
| E292 | Calculus stack arguments have the wrong types. |
| E293 | CLI host operation on wrong types: args, env, standard error, folder list, and file metadata shapes. |
| E294 | JSON operation on wrong types. |
| E295 | Date operation on wrong types. |
| E310-E313 | Module form wrong, counts out of range, duplicate export or import, placeholder collision, export of a missing function or shape, shape import without a placeholder shape. |
| E314 | Module seal mismatch at link time. |
| E315-E318 | Import from an unlisted module, import of a private function or shape or one outside the package surface, circular re-export, call or record use of a number neither defined nor imported. |
| E319 | Linked program failed the checker; the inner checker code is named. |
| E320-E321 | Manifest form wrong, or a module path missing or escaping the manifest folder. |
| E322-E324 | Package version mismatch, circular package dependency, duplicate module number or file. |
| E325-E329 | Link limits exceeded, entry function missing, module number mismatch, dependency folder without a manifest, link or seal given the wrong kind of file. |
| R001 | Instruction budget exceeded. |
| R002 | Division or modulo by zero. |
| R003 | Integer overflow. Machina never wraps silently. |
| R004 | Call depth exceeded. |
| R005-R007 | Array length, array index, or string index out of range. |
| R008 | Random bound not positive. |
| R009 | Float out of int range on conversion. |
| R011 | Allocation budget exceeded. |
| R012-R014 | Bad codepoint, builder capacity out of range, record nesting too deep. |
| R017 | String result too large: repeat or replace over 100000000 bytes, or a negative repeat count. |
| R018 | Set capacity hint out of range. |
| E330-E339 | Concurrency: spawn target, argument count, effect subset, sendable argument, return crossing, join handle, channel element, end mismatch, close end, sleep type. |
| E340-E345 | Network: connect or listen shape, accept listener, read connection and max, write connection and string, close handle type, bound port listener. Network opcodes and dropping a listener or connection need declared effect 64, E120. Listener and connection are linear and not sendable. |
| E346-E363 | Data: result construction and unwrap shape, string map and string array operations, split and join on wrong types. A result value type must be data, never void, linear, or parameterized. |
| R030 | Channel capacity outside 1 to 1024. |
