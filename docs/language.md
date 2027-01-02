# The Machina dictionary

Every number in Machina has one fixed meaning. This document is the
complete dictionary for language version 3. If a number is not defined
here, it is not Machina, and the checker rejects it.

## Source form

A Machina source file contains digits and whitespace only. Numbers are
unsigned decimal integers. Whitespace separates numbers and carries no
meaning. There are no comments in source; explanation lives in
Markdown documentation.

## Program structure

| Number | Meaning |
|---|---|
| `1001` | Format number. Every program starts with it. |
| next | Language version. This document defines version `3`. |
| next | Entry function id. Execution starts here. |
| next | Function count. |
| next | Shape count. |
| next four | SHA-256 integrity seal, as four numbers, still in the header line. Written by `machina seal`. Write `0 0 0 0` before sealing. |
| `3001` | Begin a record shape: `3001 <shape id> <field count> <field types...>`. Shapes come after the header, before functions. |
| `2001` | Begin a function. |
| `2999` | End a function. |

Function header, in order: `2001`, function id, parameter count, one
type number per parameter, local count, return type, effect mask,
instruction count. Then exactly that many instructions. Then `2999`.
Nothing may follow the last function.

The entry function takes no parameters and returns void or int. An int
return becomes the process exit code.

## Module structure

A module file starts with `1002` instead of `1001`:

```text
1002 3 <module id> <entry function id or 0> <function count>
     <shape count> <seal: four numbers>
     <export count> (<kind> <id>)...
     <import count> (<kind> <local id> <module id> <export id>)...
```

Kind 1 is a function, kind 2 is a record shape. Shapes and
functions then follow exactly as in a program. An import gives
the imported function or shape a local placeholder number in
this module; code calls the placeholder. An imported shape also
needs a placeholder shape declaration, `3001 <local id> 1 1`,
whose fields are ignored. Only exported numbers can be imported.
A text manifest lists the module files and local package
dependencies, and `machina link <file.manifest> <out.machina>`
merges them into one sealed program, renumbering functions and
shapes and rewriting call, calculus, and record references.
Circular module imports are supported. The full rules are in
the manual, chapter 23.

## Types

| Number | Type | Notes |
|---|---|---|
| 0 | void | Return type only. |
| 1 | int | Signed 64-bit. Overflow is a runtime error, never a wrap. |
| 2 | float | IEEE 754 double. |
| 3 | bool | 0 or 1 when pushed. |
| 4 | string | Unicode codepoints, stored as UTF-8. |
| 5 | array | Fixed-length array of ints, zero-filled at creation. |
| 6 | builder | Growable string builder with reused capacity. |
| 7 | file | Linear file handle. Close exactly once. |
| 8 | map | String keys to int values. Open addressing, keyed hash. |
| 9 | float array | Growable array of floats. |
| 10 | framebuffer | Owned picture in memory, red green blue bytes per pixel. |
| 11 | window | Linear window handle. Close exactly once. |
| 12 | audio | Linear audio device. Close exactly once. |
| 13 | set | Set of ints. Open addressing, keyed hash. |
| 100 + shape id | record | A record of the declared shape. Fields are numbered from 0. |
| 4000004 | string map | String keys to string values. Token is 4000000 plus the value type; only string values exist today. |
| 5000004 | string array | Growable array of strings. Token is 5000000 plus the element type; only string elements exist today. |
| 6000000 + value type | result | A value of the named type, or an error string. Exactly one side is live. The value type must be data, never void, linear, or parameterized. |

## Effects

A function declares what it touches outside itself, as a sum of:

| Number | Effect |
|---|---|
| 1 | console output |
| 2 | input |
| 4 | clock |
| 8 | randomness |
| 16 | file |
| 32 | graphics |
| 64 | network |
| 128 | audio |
| 256 | concurrency |

Every effect has instructions. A caller must declare every
effect its callees use. A run grants console, clock, and random
by default; input, file, graphics, network, audio, and
concurrency need an explicit `--allow-effects` grant, and file
access is confined to the `--allow-dir` subtree, default the
current directory. Network also needs one exact destination
grant per connect or listen, `--allow-net tcp:HOST:PORT`,
`udp:HOST:PORT`, or `tls:HOST:PORT`, or
`--allow-listen tcp:HOST:PORT`. Both grants are required. No
destination grant means no network.

## Ownership

Strings, arrays, builders, records, files, maps, float arrays,
framebuffers, windows, audio devices, sets, listeners, and
connections are owned types. Files, windows, audio devices,
listeners (type 14), and connections (type 15) are linear: each
must be closed exactly once, with FILE_CLOSE, GFX_WINDOW_CLOSE,
AUDIO_CLOSE, NET_CLOSE_CONN (955), or NET_CLOSE_LISTENER (956),
never copied, cloned, or discarded, including inside a record.
Listeners and connections are not sendable across threads. Dropping a window or audio local, or a record
holding one, also closes it exactly once. Every owned value has exactly
one owner at a time: a stack position, a local slot, or a parameter.
Ints, floats, and bools are copy types and copy freely.

- Storing, calling, and returning move ownership. Loading an owned
  local moves it out; the slot is empty until stored again. Reading
  it again is error E214.
- DUP cannot copy an owned value (E210). CLONE (108) makes a deep
  copy, and the cost is explicit in the program.
- POP drops the top value, DROP_LOCAL (404) drops a slot. Dropping
  frees the memory immediately. There is no garbage collector and no
  reference counting.
- Reads borrow: array and string reads and printing a string leave
  the owner on the stack below the result. Equality consumes both
  sides; clone first if a side is needed again.
- At RETURN or HALT, no owned local may still be held (E212). Move
  it out, return it, or drop it first.
- Where paths merge, an owned slot must be held on every path or
  empty on every path (E213). Ownership that disagrees between paths
  would leak on one path or double-free on the other.

The checker proves all of this before the program runs, so ownership
costs nothing at run time.

## Instructions

Stack effect is written as `before -> after`, top of stack rightmost.

### Constants and stack

| Opcode | Operands | Stack | Meaning |
|---|---|---|---|
| 101 | sign, magnitude | `-> int` | Push integer. Sign 0 positive, 1 negative. |
| 102 | sign, mantissa, scale | `-> float` | Push sign x mantissa x 10^-scale. Scale at most 18. |
| 103 | 0 or 1 | `-> bool` | Push boolean. |
| 104 | length, codepoints | `-> string` | Push string of the given codepoints. |
| 105 | | `a ->` | Pop and drop. Dropping an owned value frees it. |
| 106 | | `a -> a a` | Duplicate top. Copy types only; owned values use CLONE. |
| 107 | | `a b -> b a` | Swap top two. |
| 108 | | `owned -> owned owned` | Clone: deep copy of a string or array. The explicit cost of a second owner. |

### Arithmetic

Both operands must be int, or both float. Result has the same type.

| Opcode | Stack | Meaning |
|---|---|---|
| 201 | `a b -> a+b` | Add. |
| 202 | `a b -> a-b` | Subtract. |
| 203 | `a b -> a*b` | Multiply. |
| 204 | `a b -> a/b` | Divide. Int division truncates toward zero. Division by zero is a runtime error for ints. |
| 205 | `a b -> a%b` | Modulo, int only. |
| 206 | `a -> -a` | Negate. |

### Comparison and logic

| Opcode | Stack | Meaning |
|---|---|---|
| 301 | `a b -> bool` | Equal. Same type both sides, not array. |
| 302 | `a b -> bool` | Not equal. |
| 303 | `a b -> bool` | Less than. Int or float, same type. |
| 304 | `a b -> bool` | Less or equal. |
| 305 | `a b -> bool` | Greater than. |
| 306 | `a b -> bool` | Greater or equal. |
| 307 | `a b -> bool` | Logical and. Bools only. |
| 308 | `a b -> bool` | Logical or. Bools only. |
| 309 | `a -> bool` | Logical not. |

### Locals

Slots are numbered from 0: parameters first, then locals. A slot has
one type for the whole function, fixed by the parameter declaration or
the first store. The checker rejects reading a slot that is not
written on every path to the read.

| Opcode | Operands | Stack | Meaning |
|---|---|---|---|
| 401 | slot | `-> a` | Load the slot. Copy types copy; owned values move out and the slot is empty. |
| 402 | slot | `a ->` | Store into the slot, moving ownership in. A replaced owned value is dropped. |
| 404 | slot | | Drop the slot's value and empty it. |

### Control

| Opcode | Operands | Stack | Meaning |
|---|---|---|---|
| 501 | target | | Jump to instruction index target in this function. |
| 502 | target | `bool ->` | Jump if false. |
| 503 | function id, arg count | `args -> result?` | Call. Args pushed in order. Pushes the return value unless void. |
| 504 | | | Return. Stack must hold exactly the return value, or nothing for void. |
| 505 | | | Halt the program. Entry function only, empty stack. |

### Arrays and strings

| Opcode | Stack | Meaning |
|---|---|---|
| 601 | `int -> array` | New zero-filled int array of the given length. |
| 602 | `array int -> array int` | Read element at index. Borrows: the array stays below the result. |
| 603 | `array int int -> array` | Write value at index. Borrows: the array stays on the stack. |
| 604 | `array -> array int` | Array length. Borrows. |
| 605 | `string -> string int` | String length in codepoints. Borrows. |
| 606 | `string int -> string int` | Codepoint at index. Borrows. |
| 607 | `string string -> string` | Concatenate. Consumes both. |
| 608 | `string int -> string` | Append one codepoint. Consumes the string. |
| 609 | `int -> string` | Decimal text of an int. |
| 610 | `int -> builder` | New builder with the given byte capacity. |
| 611 | `builder string -> builder string` | Append a string. Borrows the string. |
| 612 | `builder int -> builder` | Append an int in decimal. |
| 613 | `builder int -> builder` | Append one codepoint. |
| 614 | `builder -> string` | Finish: the builder allocation becomes the string. |
| 620 | shape id | `fields... -> record` | New record; field values move in, in order. |
| 621 | field | `record -> record field` | Copy a copy field out. Borrows the record. Owned fields use RECORD_SPLIT. |
| 622 | field | `record value -> record` | Replace a field; the old value is dropped. |
| 623 | | `record -> fields...` | Split: consume the record, move every field out in order. |
| 615 | `array int -> array` | Push, growing capacity by doubling. |
| 616 | `array -> array int bool` | Pop. Bool false when empty. |
| 617 | `array -> array` | Sort in place, ascending. |
| 630 | `int -> map` | New map with capacity hint. |
| 631 | `map string int -> map string bool` | Put. Borrows the key. Bool true if replaced. |
| 632 | `map string -> map string int bool` | Get. Bool false if absent, value 0. |
| 633 | `map string -> map string bool` | Remove. Bool true if present. |
| 634 | `map -> map int` | Entry count. |
| 640 | `int -> float array` | New float array, zero-filled. |
| 641 | `float array int -> float array float` | Element at index. Borrows. |
| 642 | `float array int float -> float array` | Set element. Borrows. |
| 643 | `float array -> float array int` | Length. Borrows. |
| 644 | `float array float -> float array` | Push, growing by doubling. |
| 645 | `float array -> float array float bool` | Pop. Bool false when empty. |
### String power

These operations borrow their string owners: the owners stay on
the stack below the result, and the result is a new owned string
where one is produced. Indexes and lengths are Unicode
codepoints, consistent with 605 and 606. Case change and trim
are ASCII only: non-ASCII codepoints pass through unchanged, and
trim removes only space, tab, newline, vertical tab, form feed,
and carriage return. Slice, trim, upper, lower, float-to-string,
repeat, and replace each count exactly one allocation. Find,
starts-with, ends-with, and the two parses count none. No new
effect is needed: these are pure computation.

| Opcode | Stack | Meaning |
|---|---|---|
| 650 | `string int int -> string string` | Slice by codepoint range, start then end. Both ends clamp to the string; a reversed range is empty. Never traps for out-of-range indexes. Borrows. |
| 651 | `string string -> string string int` | Find the needle: first codepoint index, or -1 when absent. An empty needle finds 0. Borrows both. |
| 652 | `string string -> string string bool` | Starts with the needle. An empty needle is true. Borrows both. |
| 653 | `string string -> string string bool` | Ends with the needle. An empty needle is true. Borrows both. |
| 654 | `string -> string string` | Trim ASCII whitespace from both ends. Borrows. |
| 655 | `string -> string string` | Uppercase ASCII letters only. Borrows. |
| 656 | `string -> string string` | Lowercase ASCII letters only. Borrows. |
| 657 | `string -> string int bool` | Parse a whole-string decimal int: optional sign, digits only, no spaces. Bool false and value 0 on bad syntax or overflow. Borrows. |
| 658 | `string -> string float bool` | Parse a decimal float: optional sign, digits with an optional fraction or a leading dot fraction, optional exponent. The exact spellings `inf`, `-inf`, and `nan` also parse, so 659 output parses back. No spaces, no hex, no underscores. The first 16 significant digits form the mantissa; scaling by powers of ten is one fixed definition on every backend. Overflow is bool false and value 0; underflow is signed zero and bool true. Borrows. |
| 659 | `float -> string` | Float to string, the same exact 15-significant-digit form as print float (702). Consumes the float. |
| 660 | `string int -> string string` | Repeat the string count times. Borrows. A negative count, or a result over 100000000 bytes, traps R017 before allocating. Count zero, or an empty string, gives an empty string. |
| 661 | `string string string -> string string string string` | Replace non-overlapping occurrences of old with new, left to right. Borrows all three. An empty old copies the original. A result over 100000000 bytes traps R017 before allocating. |

### Results

A result holds a value or an error string. Prefer it over an ok
flag when the error itself matters. The old ok flag operations
keep working.

| Opcode | Stack | Meaning |
|---|---|---|
| 662 | `value -> result` | Wrap a data value as ok. Consumes the value. |
| 663 | value type ; `string -> result` | Wrap an error string. The operand names the value type. Consumes the string. |
| 664 | `result -> result bool` | True when ok. Borrows. |
| 665 | `result -> value` | Take the value out. Traps R031 on an error. |
| 666 | `result -> string` | Take the error out. Traps R031 on an ok. |
| 667 | `result value -> value` | Value inside, or the default. The unused side is dropped. |

### Sets

A set holds distinct ints. It is owned, not linear: clone it,
drop it, store it in a record, pass it, and return it like a map.
Equality on sets is rejected by the checker, like maps. The
table is open addressing with linear probing and a keyed
splitmix64 hash, seeded from the operating system in native code
and in the interpreter, so hostile values cannot force slow
probes. Growth happens before lookup at 70 percent used, where
used counts live entries plus tombstones, so removed entries can
never fill the table. Creating a set counts one allocation;
growth counts one soft allocation, like map growth; add, remove,
has, length, and clear count none.

| Opcode | Stack | Meaning |
|---|---|---|
| 670 | `int -> set` | New set with capacity hint. Hint 0 to 100000000; outside that range traps R018. |
| 671 | `set int -> set bool` | Add a value. Bool true when newly inserted, false when already present. The set stays below the bool and may move when it grows. |
| 672 | `set int -> set bool` | Remove a value. Bool true when it was present. |
| 673 | `set int -> set bool` | Has a value. Borrows the set. |
| 674 | `set -> set int` | Live entry count. Borrows. |
| 675 | `set -> set` | Clear every entry, keeping capacity. |

### String maps, string arrays, split and join

| Opcode | Stack | Meaning |
|---|---|---|
| 680 | `int -> string map` | New string map with capacity hint. Outside 0 to 100000000 traps R015. |
| 681 | `string map string string -> string map string bool` | Put a string value. Borrows map and key, moves the value. Bool true if replaced; old value dropped. |
| 682 | `string map string -> string map string string bool` | Get a copy of the value, or empty string and false. Borrows. |
| 683 | `string map string -> string map string bool` | Remove. Bool true if present; removed value dropped. |
| 684 | `string map -> string map int` | Entry count. Borrows. |
| 690 | `int -> string array` | New empty string array with capacity hint. |
| 691 | `string array string -> string array` | Append a string. Consumes both. |
| 692 | `string array -> string array string bool` | Take the last string out, or empty and false. Borrows the array. |
| 693 | `string array int -> string array string` | Copy of element at index. Traps R006 out of bounds. |
| 694 | `string array int string -> string array` | Replace element; old string dropped. Traps R006 out of bounds. |
| 695 | `string array -> string array int` | Length. Borrows. |
| 696 | `string string -> string string string array` | Split at every delimiter. Empty delimiter gives one piece, the whole string. Empty string gives one empty piece. Trailing delimiter gives a trailing empty piece. Borrows both. |
| 697 | `string array string -> string array string string` | Join with the delimiter between pieces. Empty array gives empty string. Over 100000000 bytes traps R017. Borrows both. |

### Math

Math is one definition shared by the interpreter and the emitted
ARM64 and x86-64 code: the same constants and the same operation
order, so results are bit-identical on every backend. No libm
transcendental is used anywhere. Square root is the hardware
IEEE square root, correctly rounded. Sine and cosine reduce by
pi over 2 and evaluate Taylor polynomials; they are accurate to
about one unit in the last place for absolute inputs up to
1000000, and beyond that the result stays finite and identical
on every backend while accuracy fades as the input grows.
Exponential and logarithm are accurate to about one unit in the
last place in their normal ranges. Power with an integer
exponent of magnitude at most 10000 uses exponentiation by
squaring in a fixed order; other positive-base powers compose
the Machina exponential and logarithm. No correct-rounding claim
is made for transcendentals. No new effect is needed.

Edge rules: a NaN input gives the canonical positive quiet NaN,
except power with exponent zero or base one gives 1. Square
root of a negative is NaN, never a trap; square root of -0 is
-0. Sine and cosine of infinity are NaN. Exponential overflow
is infinity and underflow is zero. Logarithm of zero is -inf
and of a negative is NaN. Round is half away from zero. Min and
max propagate NaN, and of opposite zeros min gives -0 and max
gives +0. Absolute value of the smallest int traps R003,
because its negation does not fit.

| Opcode | Stack | Meaning |
|---|---|---|
| 820 | `int -> int` | Absolute value. The smallest int traps R003. |
| 821 | `float -> float` | Absolute value. |
| 822 | `int int -> int` | Smaller int. |
| 823 | `int int -> int` | Larger int. |
| 824 | `float float -> float` | Smaller float. NaN propagates. |
| 825 | `float float -> float` | Larger float. NaN propagates. |
| 826 | `float -> float` | Floor, toward negative infinity. |
| 827 | `float -> float` | Ceil, toward positive infinity. |
| 828 | `float -> float` | Round, half away from zero. |
| 829 | `float -> float` | Truncate toward zero. |
| 830 | `float -> float` | Square root. Negative gives NaN. |
| 831 | `float -> float` | Sine, radians. |
| 832 | `float -> float` | Cosine, radians. |
| 833 | `float float -> float` | Atan2 of y then x, radians, IEEE quadrant and signed-zero rules. |
| 834 | `float -> float` | Exponential. Overflow infinity, underflow zero. |
| 835 | `float -> float` | Natural logarithm. Zero gives -inf, negative gives NaN. |
| 836 | `float float -> float` | Power, base then exponent. Negative base with a non-integer exponent gives NaN. |

String power, sets, float-to-string, and math are native in
emit-bin on linux-arm64, macos-arm64, windows-x64, and
linux-x64. emit-asm is scalar scaffolding and refuses them by
name (E300).

### Statistics

Statistics borrow the array: the owner stays on the stack below
the result and the ok bool. Check ok before trusting the value.
An undefined statistic answers value 0 and ok false, never a
trap and never a crash. Empty arrays are undefined for every
statistic, sum included. Sample variance and sample standard
deviation also need at least 2 elements; population forms of a
single element are 0 and ok true.

One definition runs in the interpreter and in emitted ARM64 and
x86-64 code, with the same operation order, so results are
bit-identical on every backend. Sums run in index order.
Variance, correlation, and regression are two-pass: mean first,
then squared or cross deviations in index order. That is the
numerically stable form, not sum of squares minus square of sum.
Standard deviation is the hardware square root of the variance.

Any NaN element makes every float statistic undefined, ok
false. Infinity is allowed where order defines the answer:
sum, min, max, range, median, percentile, and mode. Mean,
variance, standard deviation, correlation, and regression
refuse infinite elements with ok false, because their sums
would be undefined.

Median, percentile, and mode sort a copy, never the caller
array. The copy counts one allocation, freed after the answer,
so the allocation budget sees it and can refuse it with R011.
Percentile takes the percent on the stack. Percent must be a
number from 0 to 100; NaN or outside that range answers ok
false. Interpolation is exact: rank = percent / 100 * (n - 1),
lo is rank truncated, frac is rank minus lo, and the answer is
sorted[lo] + frac * (sorted[lo + 1] - sorted[lo]), with the
plain sorted[lo] when lo is the last index, frac is 0, or the
two neighbours are equal. Median is percentile 50 by the same
formula. Mode is the most frequent value by exact equality;
ties answer the smallest most frequent value.

Correlation and regression take two float arrays, xs below ys.
Unequal lengths answer ok false. Correlation is
sxy / sqrt(sxx * syy) and is undefined when either sxx or syy
is 0. Regression answers slope sxy / sxx below intercept
mean_y - slope * mean_x below ok, and is undefined when sxx
is 0.

Int sum and int range use checked arithmetic: overflow answers
ok false and value 0, never a trap and never a wrapped value.
Int mean converts each element to float and adds in index
order, then divides by the length, so very large ints lose
precision exactly as that definition says.

| Opcode | Stack | Meaning |
|---|---|---|
| 840 | `farray -> farray float bool` | Sum. Borrows. |
| 841 | `farray -> farray float bool` | Mean. Borrows. Refuses infinity. |
| 842 | `farray -> farray float bool` | Smallest value. Borrows. |
| 843 | `farray -> farray float bool` | Largest value. Borrows. |
| 844 | `farray -> farray float bool` | Range, largest minus smallest. Borrows. |
| 845 | `farray -> farray float bool` | Population variance, two-pass. Borrows. Refuses infinity. |
| 846 | `farray -> farray float bool` | Sample variance, two-pass, needs 2 or more. Borrows. Refuses infinity. |
| 847 | `farray -> farray float bool` | Population standard deviation. Borrows. Refuses infinity. |
| 848 | `farray -> farray float bool` | Sample standard deviation, needs 2 or more. Borrows. Refuses infinity. |
| 849 | `farray -> farray float bool` | Median, percentile 50. Borrows, sorts a copy, one allocation. |
| 850 | `farray float -> farray float bool` | Percentile, percent on the stack, linear interpolation as defined above. Borrows, sorts a copy, one allocation. |
| 851 | `farray -> farray float bool` | Mode, smallest most frequent value. Borrows, sorts a copy, one allocation. |
| 852 | `farray farray -> farray farray float bool` | Correlation of xs and ys. Borrows both. Refuses infinity. |
| 853 | `farray farray -> farray farray float float bool` | Least squares regression of ys on xs: slope, then intercept, then ok. Borrows both. Refuses infinity. |
| 854 | `array -> array int bool` | Int sum, checked: overflow answers ok false. Borrows. |
| 855 | `array -> array float bool` | Int mean as float. Borrows. |
| 856 | `array -> array int bool` | Smallest int. Borrows. |
| 857 | `array -> array int bool` | Largest int. Borrows. |
| 858 | `array -> array int bool` | Int range, checked: overflow answers ok false. Borrows. |

See `examples/stats.machina`.

### Calculus

Calculus instructions name a function by number, as an operand.
The checker proves the named function exists, proves its
signature, and proves the caller declares every effect the
callee declares, exactly like CALL. A function named only by a
calculus instruction is reachable: pack keeps it and explain
counts it. Native code calls the real function, as many times
as the definition says. There is no symbolic calculus: every
answer is numeric, computed by evaluating the function.

Derivatives use the central difference (f(x + h) - f(x - h)) /
(2h) with step h = 6.055454452393343e-06 * max(1, abs(x)), the
cube root of machine epsilon scaled by magnitude. That step
balances truncation error against rounding error for smooth
functions. Measured against known values in the test suite:
derivative of sin at 1 matches cos(1) within 1e-10, derivative
of x cubed at 2 matches 12 within 1e-9, derivative of exp at 1
matches e within 1e-10, and the second derivative of sin at 1,
through a function that itself takes a derivative, matches
-sin(1) within 1e-7. A derivative at a non-finite x has no ok
bool; the step becomes 1 for NaN and the result follows the
function and IEEE arithmetic. Derivative of derivative works,
nested as deep as the call depth limit allows.

Partial and gradient take a point, a float array, borrowed
below the result. The point never changes: each evaluation
clones the point, replaces one coordinate in the clone, and
moves the clone into the callee like a call argument. Each
clone counts one allocation. Gradient also counts one
allocation for the owned float array it returns, allocated
before the first evaluation. An empty point gives an empty
gradient and ok true, with zero evaluations. A partial index
outside the point answers value 0 and ok false, with zero
evaluations.

Integral is Simpson rule: steps is the number of intervals,
valid only when even and from 2 to 1000000, with finite
bounds. An invalid request answers value 0 and ok false, with
zero evaluations. Valid requests evaluate at a + i * h for i
from 0 to steps, weights 1, 4, 2, and so on, ending 4, 1, sum
in index order, answer sum * h / 3 where h = (b - a) / steps.
A reversed interval works through negative h. Equal bounds
answer 0 when steps is valid.

Root is bisection: finite bounds with a below b, or ok false
with zero evaluations. Endpoint values that are NaN, or the
same sign at both ends, answer ok false. An exact zero at an
endpoint answers that endpoint. Otherwise 200 bisection
iterations run, stopping early on an exact zero midpoint; a
NaN midpoint answers ok false. The answer is the midpoint of
the final bracket. Minimize is golden section search with the
same bound rules: 200 iterations, a NaN function value answers
ok false, and the answer is the midpoint of the final bracket.
It finds a local minimum bracket for a unimodal function; it
is not a global proof, and a function with several valleys can
land in any of them.

Call depth and instruction budget are shared with the caller
in the interpreter: every instruction the callee runs counts
toward the budget, and calculus nesting counts toward the 256
frame limit, so a function that takes its own derivative traps
R004 instead of recursing forever. Native code has no
instruction budget, the same documented limit as every native
program, but the depth counter is shared, so nested calculus
and recursion trap R004 past 256 frames on every target.

| Opcode | Operand | Stack | Meaning |
|---|---|---|---|
| 860 | function id | `float -> float` | Derivative of a float to float function at x, central difference. |
| 861 | function id | `farray int -> farray float bool` | Partial derivative of a float array to float function at a point along one coordinate. Borrows the point. Bad index answers ok false. |
| 862 | function id | `farray -> farray farray bool` | Gradient at a point: owned float array of partials below ok. Borrows the point. |
| 863 | function id | `float float int -> float bool` | Integral from a to b by Simpson rule with steps intervals. Invalid steps or bounds answer ok false. |
| 864 | function id | `float float -> float bool` | Root between a and b by bisection. No sign change answers ok false. |
| 865 | function id | `float float -> float bool` | Minimum point between a and b by golden section search. |

Statistics and calculus are native in emit-bin on linux-arm64,
macos-arm64, windows-x64, and linux-x64. The statistics helper
is emitted only for programs that use statistics, so other
binaries keep their exact old bytes. emit-asm refuses
statistics and calculus by name (E300). See
`examples/calculus.machina`.

CLI power (714 to 740) makes Machina programs real command line
tools. Args and env reuse the input effect (2): they are host
input, the same family as stdin, so the runner grant stays
explicit and explain names them. The interpreter takes user
arguments after `--`: `machina run file.machina -- args...`.
Native binaries take argv from the operating system: the Linux
stack, Mac LC_MAIN argc and argv, and Windows GetCommandLineW
parsed with the standard Windows quote rules (whitespace
separates, quotes group, a backslash run before a quote gives
half as many backslashes and a literal quote when the run is
odd). Exit code is the entry function int return, as before.
Standard error printing needs the console effect. Folder and
file metadata operations need the file effect and stay inside
the same confinement as FILE_OPEN; no path widens it. JSON is
strict text access, no JSON type: the whole text must be valid
before any get succeeds, duplicate keys answer the first, raw
extraction returns the exact source slice so nested values are
read by extracting then getting again, numbers answer as float,
unicode escapes and surrogate pairs decode correctly, and lone
surrogates are invalid. Dates are pure arithmetic, proleptic
Gregorian with the 4, 100, 400 leap rule, UTC only, years 0000
to 9999. JSON and date operations are pure and need no effect;
UNIX_TIME_S needs the clock effect. Native in emit-bin on all
four targets; emit-asm refuses 714 to 740 by name (E300). See
`examples/cli.machina`.

| Opcode | Operand | Stack | Meaning |
|---|---|---|---|
| 714 | | `-> int` | Number of user command line arguments. The program name is not counted. Effect: input 2. |
| 715 | | `int -> string bool` | Argument by index, 0 is first. Out of range answers empty and ok false. Invalid UTF-8 becomes the replacement character. Effect: input 2. |
| 716 | | `string -> string bool` | Environment variable by name. Borrows the name. Missing, empty name, embedded NUL, or a name with = answers empty and ok false. No env writing. Effect: input 2. |
| 717 | | `string -> string` | Print string to standard error, no newline added. Borrows. Effect: console 1. |
| 718 | | `int ->` | Print integer to standard error, no newline added. Effect: console 1. |
| 719 | | `string -> string bool` | List a folder inside confinement. Borrows the path. Answer is sorted entry names joined by newline, no trailing newline, dot entries excluded. Caps 100000 entries and 16 MiB of names; over cap answers empty and ok false. Effect: file 16. |
| 720 | | `string -> bool` | True when the confined path exists. Borrows. Effect: file 16. |
| 721 | | `string -> bool` | True when the confined path is a folder. Borrows. Native code does not follow a final symlink, so a link to a folder answers false there. Effect: file 16. |
| 722 | | `string -> int bool` | Size in bytes of a regular file. Borrows. A folder or missing path answers 0 and ok false. Effect: file 16. |
| 723 | | `string -> bool` | Create one folder inside confinement. Borrows. False when it exists or the parent is missing. Effect: file 16. |
| 724 | | `string -> bool` | Remove one file inside confinement. Borrows. Refuses folders. Effect: file 16. |
| 725 | | `string string -> bool` | Rename inside confinement. Borrows both paths. Refuses when the destination exists; never overwrites. Effect: file 16. |
| 726 | | `string -> bool` | Strict JSON validity. Borrows. Max 16 MiB, max nesting depth 128. NaN and Infinity are not JSON here. Effect: none. |
| 727 | | `string string -> string bool` | Top level object string value by key. Borrows both. Duplicate keys: first wins. Wrong type or invalid JSON answers empty and ok false. Effect: none. |
| 728 | | `string string -> float bool` | Top level object number value by key, as float. Borrows both. Overflow answers 0 and ok false; the text can still be valid JSON. Effect: none. |
| 729 | | `string string -> bool bool` | Top level object bool value by key: value below ok. Borrows both. Effect: none. |
| 730 | | `string string -> string bool` | Exact source slice of the top level object value by key. Borrows both. Extract nested JSON, then get again inside it. Effect: none. |
| 731 | | `string -> int bool` | Top level array length. Borrows. Not an array answers 0 and ok false. Effect: none. |
| 732 | | `string int -> string bool` | Array string by index. Borrows the JSON. Out of range answers empty and ok false. Effect: none. |
| 733 | | `string int -> float bool` | Array number by index, as float. Borrows the JSON. Effect: none. |
| 734 | | `string int -> string bool` | Exact source slice of the array value by index. Borrows the JSON. Effect: none. |
| 735 | | `string -> string` | Quoted, escaped JSON string for the borrowed text. Control characters escape as short forms or unicode escapes; other UTF-8 passes through. Effect: none. |
| 736 | | `int -> string bool` | Format epoch milliseconds as UTC ISO text YYYY-MM-DDTHH:MM:SS.sssZ. Years 0000 to 9999. Out of range answers empty and ok false. Effect: none. |
| 737 | | `string -> int bool` | Parse YYYY-MM-DD, YYYY-MM-DDTHH:MM:SSZ, or with .sss before Z, to epoch milliseconds. Borrows. Invalid dates, including 2023-02-29, answer 0 and ok false. No leap second. Effect: none. |
| 738 | | `int -> int` | Weekday of epoch milliseconds in UTC: 0 Sunday to 6 Saturday. Effect: none. |
| 739 | | `int int -> int` | Whole days from the first epoch millisecond value to the second, floor division, so a negative partial day counts as -1. Effect: none. |
| 740 | | `-> int` | Current Unix time in seconds. Effect: clock 4. |

| 810 | `bool ->` | Assert. Traps if false. Provably false is a check error. |
| 811 | `bool ->` | Require: entry contract, traps blaming the caller. |
| 812 | `bool ->` | Ensure: exit contract, traps blaming the function. |
| 813 | lo sign, lo, hi sign, hi | `int -> int` | Refine to a range. Traps outside; a known value outside is a check error. |
| 814 | lo sign, lo, hi sign, hi | `int -> int bool` | Check a range without trapping. |

Index out of bounds is a runtime error.

### Host effects

Each requires its effect declared in the function.

| Opcode | Effect | Stack | Meaning |
|---|---|---|---|
| 701 | console | `int ->` | Print integer. |
| 702 | console | `float ->` | Print float in the %.15g form: 15 significant digits, rounded ties to even, trailing zeros stripped, scientific form when the decimal exponent is below -4 or at least 15, exponent written with a sign and at least two digits. Zero keeps its sign. Infinities print `inf` and `-inf`, NaNs print `nan` and `-nan`. Every backend prints byte-identical text. |
| 703 | console | `bool ->` | Print `true` or `false`. |
| 704 | console | `string -> string` | Print string. Borrows: the string stays on the stack. |
| 705 | console | | Print newline. |
| 706 | clock | `-> int` | Monotonic clock, milliseconds. The epoch differs by backend and platform; only differences between readings mean anything. |
| 707 | random | `int -> int` | Random integer in [0, bound). Bound at or below zero traps R008. The interpreter is deterministic, so demo programs reproduce exactly; native code is seeded by the operating system and differs run to run. |
| 708 | input | `-> string bool` | Read one line. Bool is false at end of input. |
| 709 | input | `-> int bool` | Read one line as an int. Bool is false if unparsable. |
| 710 | file | `string int -> file bool` | Open path, mode 0 read, 1 write, 2 append. Confined: the interpreter to its allow-dir, native code to the current directory subtree always. Bool false on refusal; the file is still linear and must be closed. |
| 711 | file | `file -> file string bool` | Read one line. Bool false at end of file. |
| 712 | file | `file string -> file string bool` | Write a string. Borrows both. |
| 713 | file | `file -> bool` | Close. Consumes the linear file. |

### Graphics

A framebuffer is a picture in memory. Frames are observable by
saving them as PPM images, or by presenting them in a window.
The interpreter opens a real window on macOS, Linux, and
Windows, and native emit-bin binaries open one on all four
targets: macos-arm64 binds only dlopen and dlsym from
libSystem and loads AppKit from its fixed system path,
linux-arm64 and linux-x64 speak the X11 wire protocol over
the Unix socket with raw syscalls and no library, and
windows-x64 imports
user32 and gdi32 only for window programs. On Linux the
display comes from the DISPLAY environment variable, in the
forms :n, :n.screen, unix/:n, and localhost:n, all through the
Unix socket /tmp/.X11-unix/X<n>. No DISPLAY, an unsupported
host, a failed connection, or a server that demands
authentication returns a dummy window and ok false: Machina
reads no authentication cookie, so a server that requires one
refuses the open instead of being guessed at. Colors are
packed ints,
0xRRGGBB, masked to 24 bits. Drawing clips always: coordinates
clamp to a fixed window first, then clip to the framebuffer, so
hostile coordinates cannot write outside the picture or loop
without bound. Every operation needs the graphics effect (32)
declared. Saving also needs the file effect (16), because it
writes a file, and it obeys the same confinement as FILE_OPEN:
the interpreter allow-dir, and the current directory subtree in
native code. The interpreter grants graphics only with an
explicit `--allow-effects` grant; it is not in the default mask.
Native code has no runner grant, and the framebuffer itself
touches no operating system except when saving.

| Opcode | Stack | Meaning |
|---|---|---|
| 901 | `int int -> framebuffer bool` | New framebuffer, width then height. Each side 1 to 4096, at most 16777216 pixels. A refused size returns a zero dummy and ok false; drawing on it does nothing, reading gives -1, saving fails. Pixels start black. |
| 902 | `framebuffer int -> framebuffer` | Clear to a color. |
| 903 | `framebuffer int int int -> framebuffer` | Set pixel at x, y to a color. Clipped. |
| 904 | `framebuffer int int int int int -> framebuffer` | Fill rectangle x, y, width, height, color. Clipped; width or height at or below zero draws nothing. |
| 905 | `framebuffer int int int int int -> framebuffer` | Line x0, y0, x1, y1, color, Bresenham. Clipped. |
| 906 | `framebuffer int int int int -> framebuffer` | Filled disc, center x, y, radius, color. Radius below zero draws nothing; radius zero draws the center pixel. Clipped. |
| 907 | `framebuffer int int -> framebuffer int` | Pixel color at x, y, or -1 outside. Borrows. |
| 908 | `framebuffer -> framebuffer int` | Width. Borrows. |
| 909 | `framebuffer -> framebuffer int` | Height. Borrows. |
| 910 | `framebuffer string -> framebuffer string bool` | Save as binary PPM (P6) at path. Borrows both. Needs graphics and file effects. Bool false on refusal, including a dummy framebuffer. |
| 911 | `framebuffer framebuffer int int -> framebuffer framebuffer` | Copy the source picture onto the destination at x, y. Borrows the source. Clipped. |
| 912 | `string int int -> string window bool` | Open a window with title, width, height. Borrows the title. Each side 64 to 4096, at most 16777216 pixels, one window at a time. A refused size, a second window, no display, or a failed open returns a dummy window and ok false; the dummy must still be closed once. Interpreter and native emit-bin on macOS, Linux, and Windows; emit-asm refuses window opcodes by name (E300). |
| 913 | `window framebuffer -> window framebuffer bool` | Present the picture in the window, scaling it to the window size, and pump operating system events. Borrows both. Bool false when the window is a dummy, already closed, or the user closed it. |
| 914 | `window -> window int bool` | Poll one key without blocking. Borrows the window. Key and ok true when a key was waiting; -1 and ok false when none was, or the window is a dummy or closed. Key numbers: escape 27, return 13, tab 9, backspace 8, space 32, letters and digits as lowercase ASCII, left arrow 1001, right arrow 1002, up arrow 1003, down arrow 1004, any other key 0. |
| 915 | `window -> bool` | Close the window, consuming it exactly once. Closing a dummy succeeds. |
| 916 | `int ->` | Sleep that many milliseconds, clamped to 0 to 60000. Needs the graphics effect, so a frame loop declares one permission for window, present, keys, and pacing. |

Window size is in points on macOS and pixels on Linux and
Windows. Present draws the picture scaled to the window
bounds, framebuffer row 0 at the top, including on Retina
displays. Resizing the window stretches the picture; the
program decides the framebuffer size each frame. Key numbers
are the same on every platform: on Linux they come from the
server keyboard mapping when the server provides one, with a
fixed evdev keycode table as fallback.

### Audio

One audio device at a time. Samples are signed 16-bit integers,
interleaved by channel: for stereo, left then right, frame by
frame. The queue holds eight buffers of 4096 frames on macOS
and Windows. AUDIO_WRITE never blocks: it queues as many whole
frames as the queue has room for and answers how many it took.
AUDIO_TONE queues the whole generated tone, waiting as the
queue drains, and answers true only when every frame was
queued. AUDIO_CLOSE waits for queued sound to finish, with a
bounded wait of about twelve seconds, then releases the device;
dropping the device does the same. Closing a dummy succeeds.
Every operation needs the audio effect (128) declared, and the
interpreter grants it only with an explicit `--allow-effects`
grant; it is not in the default mask. Opening counts one
allocation, dummy included, like a window open; write, space,
tone, and close count none.

The interpreter plays through AudioQueue on macOS, loaded with
dlopen from the fixed AudioToolbox system path, through the
OSS device /dev/dsp on Linux when present, and through waveOut
on Windows. Native emit-bin binaries do the same: the Mac
binary binds only dlopen and dlsym and loads AudioToolbox, the
Linux binary opens /dev/dsp with raw syscalls and stays
static, and the Windows binary imports winmm only for audio
programs. The interpreter speaks ALSA through dlopen with
OSS as fallback; native Linux binaries are OSS only, and
verify names that limit. emit-asm refuses audio opcodes by
name (E300).

| Opcode | Stack | Meaning |
|---|---|---|
| 920 | `int int -> audio bool` | Open the audio device at a sample rate and channel count. Rate 8000 to 192000, channels 1 or 2, one device at a time. A refused rate or channel count, a second device, no device, or a failed open returns a dummy device and ok false; the dummy must still be closed once. |
| 921 | `audio array -> audio array int` | Queue samples from the array, borrows both. Whole frames only: array length divided by channels, a trailing sample ignored. Each sample clamps to -32768 to 32767. Never blocks; answers frames accepted. Dummy answers 0. |
| 922 | `audio -> audio int` | Free frames in the queue. Borrows. Dummy answers 0. The exact number is the backend queue room, not a promise across platforms. |
| 923 | `audio -> bool` | Close, consuming the device exactly once. Waits for queued sound to finish first, bounded. Closing a dummy succeeds. |
| 924 | `audio int int int -> audio bool` | Queue a generated sine tone: frequency hertz, milliseconds, volume permille. Borrows the device. Frequency clamps to 20 to 20000 and to half the sample rate, length to 0 to 10000 milliseconds, volume to 0 to 1000. The tone fades in and out over the first and last 5 milliseconds, or half the tone when shorter, so it does not click. Stereo duplicates the sample to both channels. True only when every frame was queued; dummy answers false. A zero-length tone on a real device answers true. |

### Concurrency

Threads and channels, effect 256, explicit runner grant only.
Values cross threads only by moving. Handle type token is
1000000 plus the result type token. Send end token is 2000000
plus the element token, receive end 3000000 plus the element
token. One producer, one consumer: ends are linear, never
cloned. Sendable types: int, float, bool, string, array,
builder, map, float array, framebuffer, set, records of
sendable fields, and channel ends as spawn arguments. File,
window, audio, and thread handles never cross. Limits: 64 live
unjoined threads, 1024 live channels, capacity 1 to 1024,
8 MiB stack per thread. Spawn refusal and channel refusal are
ok false values with dummy handles and ends. A trapped thread
is reported by join with a dummy result and ok false.
Blocking send and receive can deadlock by design error; close
wakes waiters. Full rules: manual chapter 24.

| Opcode | Stack | Meaning |
|---|---|---|
| 930 | `args... -> thread bool` | Spawn function operand on a new thread, moving arguments in. Effects of the spawned function must be a subset of the spawner effects. |
| 931 | `thread -> result bool` | Join, consuming the handle. Result omitted when void. Trap answers dummy result, ok false. |
| 932 | `int -> send-end recv-end` | New bounded channel, element type operand, capacity 1 to 1024 else trap R030. |
| 933 | `send-end value -> send-end bool` | Send, waiting while full. Borrows the end. Value moves either way. |
| 934 | `recv-end -> recv-end value bool` | Receive in send order, waiting while empty and open. Borrows the end. |
| 935 | `send-end value -> send-end bool` | Try-send, never waits. |
| 936 | `recv-end -> recv-end value bool` | Try-receive, never waits. |
| 937 | `send-end ->` | Close send end. Receiver drains, then sees closed. |
| 938 | `recv-end ->` | Close receive end. Waiting senders wake with ok false. |
| 939 | `int ->` | Sleep current thread, clamped 0 to 60000 milliseconds. |
| 940 | | Yield the processor. |

Tone generation is one definition on every backend: a
256-entry sine table with linear interpolation, a 32-bit
integer phase accumulator, and the linear envelope above. The
emitted native helpers mirror it step for step and read the
same table bytes.

### Conversion

| Opcode | Stack | Meaning |
|---|---|---|
| 801 | `int -> float` | Convert. |
| 802 | `float -> int` | Convert, truncating toward zero. Out of range is a runtime error. |

## Limits in version 3

- 1024 functions, 240 shapes, 64 fields per shape, record nesting
  depth at most 256
- 16 parameters per function, 256 slots per function
- 100000 instructions per function, stack depth 1024, call depth 256
- Array length at most 10000000
- Repeat and replace results at most 100000000 bytes (R017);
  set capacity hint at most 100000000 (R018)
- Framebuffer side at most 4096, at most 16777216 pixels
- Window side 64 to 4096, at most 16777216 pixels, one window
  at a time
- Audio rate 8000 to 192000, channels 1 or 2, one device at a
  time, queue eight buffers of 4096 frames on macOS and
  Windows
- Default instruction budget 100000000 per run, set with
  `machina run --max-steps N`. A program that exceeds it stops with
  error R001 instead of running forever.
- Default allocation budget 10000000 heap allocations per run, set
  with `--max-allocs N` (error R011). `--stats` reports steps,
  allocations, and bytes allocated for a run.
- Modules: 64 modules and 32 manifests in one program, package
  nesting depth 8, 1024 exports and 1024 imports per module,
  manifest at most 65536 bytes and 512 lines, modules together
  at most 2000000 numbers. The linked program stays inside the
  function and shape limits above.

## Packed form

For distribution, the same numbers pack into a `.machbin` file:
`machina pack program.machina program.machbin`. The packed form is a
four-byte magic, then every number as a canonical varint. It is about
2.4 times smaller than the decimal text in the examples. `check`,
`run`, and `explain` accept both forms and verify the seal either
way. `machina unpack` turns a packed program back into numbers for
audit. Only a sealed, checked program can be packed. The packed
parser rejects non-canonical encodings, truncated data, and token
floods; see [../SECURITY.md](../SECURITY.md).

## Versioning

Before version 1.0 of the tool, the dictionary may still break, and
each break takes a new language version number in the header and is
recorded by the maintainer. Version 2 broke version 1 for ownership, and version 3 added the
shape count to the header for records. From 1.0,
a number that means something keeps that meaning in every later
version, so sealed programs stay valid.

## Locked network

TCP, UDP, and encrypted TLS, locked. Never a general
unrestricted socket. Opcodes 950 to 964: NET_CONNECT,
NET_LISTEN, NET_ACCEPT, NET_READ, NET_WRITE, NET_CLOSE_CONN,
NET_CLOSE_LISTENER, NET_LISTENER_PORT, UDP_BIND, UDP_CONNECT,
UDP_SEND, UDP_RECV, UDP_PORT, TLS_CONNECT, TLS_ACCEPT. UDP sockets reuse the connection type and close
with NET_CLOSE_CONN. A bound UDP socket replies to the last
sender; one datagram is at most 16384 bytes. Connect and listen take a host string and a
port int and answer a handle and ok. Accept, read, write, and
bound port borrow the handle, leaving it below the results.
Close consumes the handle exactly once. A refused or failed
open answers a dummy handle and ok false; close the dummy once.

The runner grants destinations exactly, `--allow-net
tcp:HOST:PORT`, `udp:HOST:PORT`, or `tls:HOST:PORT` for connect and
`--allow-listen tcp:HOST:PORT`, `udp:HOST:PORT`, or
`tls:HOST:PORT` for listen, UDP bind, or TLS serve, IPv6 bracketed as `tcp:[::1]:PORT`, at most 16 grants, strict parsing, no wildcards,
exact host match. The grant is checked before DNS or any
socket. Port 0 listen is ephemeral only under a port 0 grant;
a port 0 connect grant reaches only a live listener this same
run created under a port 0 listen grant on the same host.
Limits: 64 live connections, 16 live listeners, 1024 total
connections per run, read chunk 1 to 65536 bytes, 16 MiB in
and out per connection, 5 second timeouts. TLS_CONNECT (963) is encrypted TLS under a
`tls:` grant only: certificate chain, expiry, and hostname
verification are mandatory, no insecure bypass, SNI and ALPN
`http/1.1`, TLS 1.3 preferred with a TLS 1.2 floor. The runner
may add one extra CA with `--tls-ca FILE`; the program cannot
set or widen it. Linux interpreter TLS runs through OpenSSL
loaded at run time, macOS through SecureTransport loaded at
run time and proved on a real Mac on 2027-01-01 (ungranted
blank, self-signed rejected, `--tls-ca` accepted, pong
received), Windows through Schannel and the certificate
chain API loaded at run time from secur32.dll and
crypt32.dll, proved on a GitHub Actions Windows
runner. Read, write, and close reuse 953, 954, and 955.
TLS server, iteration 42 Linux, iteration 43 macOS,
iteration 44 Windows:
NET_LISTEN (951) under an exact `--allow-listen
tls:HOST:PORT` grant makes a TLS listener, and TLS_ACCEPT
(964) `listener -> listener connection bool` accepts one
connection and completes the server handshake inside one
5 second deadline before the program sees it. Both a tcp
and a tls listen grant for one host and port are ambiguous
and refused. A tcp grant alone makes a plain listener and
TLS_ACCEPT on it fails closed; NET_ACCEPT on a TLS listener
also fails closed. There is no downgrade path. The runner
supplies `--tls-cert FILE` and `--tls-key FILE` together;
missing, unreadable, bad, or mismatched files exit 2 before
anything runs, and a key file readable by group or others
warns on stderr to chmod 600 it. The private key never
enters the program or a grant, and the program cannot read
it. TLS 1.3 is preferred with a TLS 1.2 floor, only
authenticated encryption suites with forward secrecy,
ALPN `http/1.1`, no compression, no renegotiation, no
session tickets or cache. SNI is ignored in version 1, one
certificate for the listener, and no client certificate is
requested. Plain TCP to a TLS port fails the handshake,
answers a dummy connection and ok false, and no plaintext
is read or sent. Read, write, and close reuse 953, 954,
and 955 with the same limits. Linux uses OpenSSL loaded at
run time, fail closed. macOS uses SecureTransport loaded
at run time: SecIdentityCreate builds the identity in
memory from the PEM certificate and RSA or EC private
key, no keychain, key bytes wiped after import, same
version floor, ciphers, ALPN, and 5 second handshake.
Mac server proved on a real Mac 2027-01-02:
`make tls-server-test` passes all three stages. Windows uses Schannel loaded at run time, iteration 44: the chain lives in a memory certificate store, the key is an NCrypt import under a random name in the machine key store, finalized, deleted on close, because Schannel runs as SYSTEM and cannot use an ephemeral key or a user store key for server credentials. Administrator rights may be required on Windows for the TLS server identity; without them the import falls back to the user store, logged, and Schannel refusal stays honest. A crash can orphan the named key. Credential acquire tries SCH_CREDENTIALS version 5 with TLS parameters disabling everything below TLS 1.2, then version 5 plain, then legacy version 4, then a PFX re-import route, then for RSA keys a legacy CryptoAPI machine container route, each form logged with its status and the winning form cached. Allow-export is set on the named key before finalize, because setting it after finalize is refused; that is the honest export window: if a direct form wins, the named key stays exportable in its store until deleted on close, and if the PFX or CryptoAPI route wins, the direct key is deleted at once. The PFX export uses a random password, blob and password are wiped, the imported key is set non-exportable, a persisted imported key is deleted on close, and the CryptoAPI container is random-named and deleted on close. key bytes wiped after import, and a mismatched pair refuses by public half compare before Schannel runs. Proved in the GitHub Actions Windows run 2027-01-02: the extended check script passes client and server cases, encrypted pong, plain refused, ungranted blank, all green.
Native TLS landed for linux-x64 in iteration 45, for
macos-arm64 in iteration 46, and for windows-x64 in
iteration 47. A linux-x64 program that
uses TLS_CONNECT (963) or TLS_ACCEPT (964) emits a
dynamic ELF whose only needed library is libc.so.6 and
whose only imports are dlopen and dlsym; OpenSSL libssl
and libcrypto resolve at run time like the Linux
interpreter. A macos-arm64 program that uses them
carries the Mach-O binding for dlopen and dlsym only
from libSystem and resolves SecureTransport and
Security from fixed framework paths at run time, like
the Mac interpreter, with the server identity built in
memory and no keychain. The Mac native route is built
and its Mach-O structure is checked in the suite; the
MacBook run verdict is pending, so it is not proved on
a real Mac yet. Prove it there with one command:
`make native-tls-mac-test` emits native client and
server binaries, runs ungranted, self-signed, CA,
encrypted pong, and plain refused cases, prints one
PASS line each, and deletes the test certificate, key,
and binaries. A windows-x64 program that uses them emits a PE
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
workflow change. A missing library, framework, DLL, or symbol
answers a dummy handle and ok false, never plain TCP,
and the program still starts unless runner cert and
key validation cannot pass at startup. The trust trade
is plain: a native TLS program depends on the system
loader and the operating system TLS stack, where every
other native program keeps its exact old bytes and
import surface, byte for byte unchanged. Native TLS
hosts are IP literals only; a hostname is refused
honestly. Linux-arm64 refuses the TLS
opcodes by name with E300, and emit-asm refuses them
too. Grant checks still run before any socket, identity
is built before the listener socket, startup validation
exits 2 on bad or mismatched runner files, and
certificate verification stays mandatory with no
insecure bypass. A program must use 963 or 964 to carry
the native TLS runtime: a plain-only native program
given a tls grant answers a bad grant, and the TLS file
flags stay program arguments there. TLS calls from
spawned native threads are not proved; use TLS on the
main thread. `examples/tls-server.machina` listens on
127.0.0.1 port 18444 and answers one HTTPS request with a
tiny HTTP response. Prove it with one command,
`make tls-server-test`: fresh 127.0.0.1 test certificate,
curl fetch trusting it, plain TCP refused, ungranted
blank. Delete the test certificate and key after.

Native binaries parse the same grant flags and do
not resolve hostnames; use IP literals natively. A server
serves one connection at a time in an accept loop, or passes
strings through channels to workers; the connection itself
never crosses a thread. See `examples/server.machina` and the
manual chapter 25.
