<p align="center"><img src="../assets/icon.png" alt="Machina icon" width="96"></p>

# Agent guide: writing Machina

You are an AI agent. This document teaches you to write Machina
programs. Machina source is numbers only. The meaning of every number
is fixed in [language.md](language.md). Read that next; this guide is
the workflow. The complete manual, book, and dictionary covering
everything is [DETAILED-DOCUMENTATION.md](DETAILED-DOCUMENTATION.md).
Machina is licensed under the Apache License, Version 2.0. See
the LICENSE file at the repository root.

## The loop

1. Write the program as numbers in a `.machina` file. Digits and
   whitespace only.
2. Seal it: `./machina seal program.machina`
   Sealing first runs the full checker. If the checker rejects the
   program, sealing refuses and tells you why. Fix the numbers and
   seal again. A sealed program carries a SHA-256 seal in its header.
3. Check it: `./machina check program.machina`
   Verifies the seal, types, stack shape, definite assignment,
   declared effects, and call contracts. Checking is
   incremental: unchanged functions are reused from an
   authenticated cache in the user cache directory, a
   body-only edit rechecks one function, a signature edit
   rechecks its callers. `--check-stats` shows rechecked and
   reused counts, `--no-cache` forces a full check. The seal
   is always verified and a corrupt cache falls back to a
   full check, so the verdict never depends on the cache.
4. Run it: `./machina run program.machina`
   Running checks first. A program that fails a check never runs.
5. Show the human what it does:
   `./machina explain program.machina`
   Explain is the human trust surface. It leads with a plain
   summary: what the program can do, what it cannot do, seal and
   checker status, visible text, contracts. Then readable
   pseudocode, folded from the instructions by fixed rules, never
   written by a model. When you hand a Machina program to a human,
   show the explain output with it. Do not summarize it in your own
   words instead. Explain refuses a program the checker refuses,
   broken seal included. For exact review, the old opcode
   disassembly is `./machina explain --raw program.machina`.

## Property tests

Write a property as a bool function with an id from 8000 to
8999. Parameters can be int, float, bool, string, array, or
float array. Then:

```text
./machina prop program.machina
./machina prop --seed 42 --count 500 program.machina
./machina prop --function 8001 program.machina
```

The runner throws seeded random inputs at each property.
Same seed, same inputs, same verdict everywhere. On failure
it prints seed, case, and input, then shrinks the input to
the smallest case it can reach with the same failure: a
false property `x < 10` shrinks an input like 199815 down to
exactly 10. Fix the code or the property, rerun the same
seed, and the failure must be gone. Effects are gated like
run: a property declaring file or network effects needs the
same `--allow-effects` grant, never a wider one. See
examples/property.machina.

## Signing: untouched and author

The seal proves untouched. A signature proves untouched and
author. When a human will run a program you wrote, sign it and
show the explain output, fingerprint included.

```text
./machina keygen author.key
./machina sign program.machina author.key
./machina run --require-signature author.key.pub program.machina
./machina verify --require-signature author.key.pub program.machina
```

Keygen writes the private key mode 0600 and refuses to
overwrite it. Never commit a private key, never print it,
never put it in a program. The public key is
`author.key.pub`; its fingerprint, printed by keygen, is the
SHA-256 of the public key. Sign writes `program.machina.sig`
and never changes the program. Link a manifest first, then
sign the linked program, so every module is covered.
`--require-signature` takes a public key file or 64 hex
characters and refuses unsigned, wrong-key, and tampered
programs before anything runs. Explain reports the signer
fingerprint, an invalid sidecar in plain words, or no
signature. A fingerprint only proves authorship if the runner
got it through a channel they already trust.

## Fake services for tests

Swap real services for deterministic ones in run and prop.
Grants never widen: declared effects still need the same
`--allow-effects` grant, fake mode only decides where the
granted effect lands.

```text
./machina run --allow-effects 31 \
  --fake-file 'seed.txt=hello seed\nsecond line\n' \
  --fake-clock 1000 --fake-random 42 \
  --fake-stdin 'typed line\n' \
  --fake-env MACHINA_FAKE=fake-env-value \
  examples/fake-services.machina
```

`--fake-fs` is an in-memory file system: open, read, write,
append, list, metadata, mkdir, remove, rename, and
framebuffer save never touch the real disk, with the same
relative-path rules as confinement. `--fake-file PATH=TEXT`
seeds a file and implies `--fake-fs`; `\n`, `\t`, `\r`,
and `\\` are escapes in TEXT. `--fake-clock MS` starts the
clock at MS, each read advances one millisecond, sleep
advances it without waiting. `--fake-random SEED` restarts
the random stream; `--seed` sets it too. `--fake-stdin TEXT`
scripts input lines. `--fake-env NAME=VALUE` is the whole
visible environment; the real one cannot leak in.
`--fake-console` captures printing and reports the exact
bytes on standard error after a run, between markers.

State resets before every run and every property case, so
cases cannot pollute each other. Network is not faked and
stays grant-locked. Native binaries ignore fake flags;
verify prints a NOTE when they are present.

A failing fuzz program shrinks too:
`python3 tests/fuzz.py --shrink failing.machina` writes
`failing.machina.shrunk.machina`, fewer tokens, same error
code. `--shrink-mode run` shrinks a trapping program keeping
its trap code.

## Testing compiler changes

If you change the compiler, interpreter, or an emitter, run:

```text
make test
make test-asan
make fuzz
```

`make test` includes a fast seeded differential fuzz subset.
`make fuzz` runs the big campaign: 2000 generated valid programs
in the interpreter against linux-x64 native binaries, stdout and
exit code exact, plus 10000 token, byte, and packed mutations
that must exit cleanly and never crash, with an AddressSanitizer
subset. Override with `make fuzz FUZZ_ARGS="--seed 123 --valid
100 --mutations 500"`. A mismatch saves the failing program and
its seed; minimize it, fix the root cause, and add a regression
test to the suite.

`make bench` runs the honest benchmark suite in tests/bench.py:
same workloads in Machina native, Machina interpreter, Python,
and C, plus Rust when rustc is installed. Native runtime
helpers are split by feature, so a program carries only the
helpers it uses. `make small` builds a smaller tool binary with
-Os and stripping; the default build stays -O2.

If you change even one number after sealing, the seal no longer
matches and the checker rejects the program with error E100. Seal
again after every change. That is the authenticity mechanism: the
numbers that run are exactly the numbers that were checked.

## Program shape

```text
1001 3 <entry function id> <function count> <shape count> <seal: four numbers>

2001 <id> <parameter count> <parameter types...> <local count>
     <return type> <effect mask> <instruction count>
  <instruction>
  <instruction>
2999
```

- Line 1 is the header. `1001` is the format number, `3` is the
  language version. Write `0 0 0 0` as the seal; `machina seal` replaces
  it with the real SHA-256 digest.
- Each function begins with `2001` and ends with `2999`.
- Parameter types come right after the parameter count, one number per
  parameter. Locals are extra slots after the parameters. Slot numbers
  start at 0: parameters first, then locals.
- The instruction count must match the number of instructions exactly.
- Whitespace is free. One instruction per line is the house style,
  because it keeps programs diffable.

Types: `0` void, `1` int, `2` float, `3` bool, `4` string, `5` array,
`6` builder, `7` file, `8` map, `9` float array,
`10` framebuffer, `11` window, `12` audio, `13` set of ints,
`14` listener, `15` connection,
`100 + shape id` for a record shape, `4000004` string map,
`5000004` string array, and `6000000 + value type` for a result
holding that value type or an error string. Shapes are
declared after the header, before the functions:
`3001 <shape id> <field count> <field types...>`. The header shape
count must match. See `examples/records.machina`.

Effects: a function declares what it touches, as a sum of
`1` console, `2` input, `4` clock, `8` random, `16` file,
`32` graphics, `64` network, `128` audio, `256` concurrency. A function that prints
declares at least `1`. A caller must declare every effect its callees
use. The checker enforces both.

## Locked network

TCP, UDP, and encrypted TLS, locked. Never a general
unrestricted socket.
Declare network effect `64`, and the runner must also grant
each exact destination:

```sh
--allow-net tcp:HOST:PORT
--allow-listen tcp:HOST:PORT
--allow-net udp:HOST:PORT
--allow-listen udp:HOST:PORT
--allow-net tcp:[::1]:PORT
--allow-net tls:HOST:PORT
```

Both are required: effect 64 in `--allow-effects`, plus one
destination grant per connect or listen. At most 16 grants.
Strict parsing, no wildcards, exact host match after ASCII
lowercasing, port 0 to 65535 with no leading zeros. A bad grant
is a runner error, exit 2, before the program starts. No grant
means no network: the open answers a dummy handle and ok
false, checked before DNS or any socket.

Opcodes: `950` NET_CONNECT `string int -> connection bool`,
`951` NET_LISTEN `string int -> listener bool`, `952`
NET_ACCEPT `listener -> listener connection bool`, `953`
NET_READ `connection int -> connection string bool`, `954`
NET_WRITE `connection string -> connection int bool`, `955`
NET_CLOSE_CONN, `956` NET_CLOSE_LISTENER, `957`
NET_LISTENER_PORT `listener -> listener int`, `958` UDP_BIND
and `959` UDP_CONNECT `string int -> connection bool`, `960`
UDP_SEND `connection string -> connection int bool`, `961`
UDP_RECV `connection int -> connection string bool`, `962`
UDP_PORT `connection -> connection int`, `963` TLS_CONNECT
`string int -> connection bool`, `964` TLS_ACCEPT
`listener -> listener connection bool`. UDP sockets reuse the
connection type and close with 955. UDP_BIND needs a listen
grant, UDP_CONNECT a net grant, protocol must match: a TCP
grant never allows UDP. A bound socket replies to the last
sender it received from; replying connects it to that sender.
One datagram at most 16384 bytes, at most 100000 datagrams
per socket. IPv6 literals are bracketed in grants,
`tcp:[::1]:PORT`; in a program the host may be `::1` or
`[::1]`. Listener is type
14, connection is type 15. Both linear, close exactly once,
drop closes, never clone, never send across threads.

Port 0 listen is ephemeral, only under a port 0 grant; read the
bound port with 957. A connect grant with port 0 reaches only
a live listener this same run created under a port 0 listen
grant on the same host. Limits: 64 live connections, 16 live
listeners, 1024 total connections per run, read chunk 1 to
65536, 16 MiB in and out per connection, 5 second timeouts on
connect, accept, read, and write. End of stream and errors are
ok false values. TLS_CONNECT needs a `tls:` grant, never a
`tcp:` grant: encrypted TLS, certificate chain, expiry, and
hostname verification mandatory, no insecure bypass, SNI,
ALPN `http/1.1`, TLS 1.3 preferred, TLS 1.2 floor. Runner-only
`--tls-ca FILE` adds one extra trusted CA for a private
server; the program cannot set, read, or widen it. Read,
write, and close reuse 953, 954, 955. Linux interpreter TLS
through OpenSSL dlopen, macOS through SecureTransport dlopen
(proved on a real Mac on 2027-01-01: ungranted blank,
self-signed rejected, `--tls-ca` accepted, pong received),
Windows through Schannel in secur32.dll plus crypt32.dll
loaded at run time, manual credential validation with the
SSL chain policy naming the granted host. Windows TLS is
proved on a GitHub Actions Windows runner on 2027-01-01,
commit f020b6ec; the first Windows CI compile found real
portability errors, now fixed, and the rerun went green,
Linux guard job green in the same run.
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

CI proof is `.github/workflows/windows-tls.yml`, which builds with
MSYS2 UCRT64 on a Windows runner, builds with
`mingw32-make CC=gcc`, and runs
`tests/windows-tls-check.py`: client ungranted blank,
no-CA rejected, with-CA pong, then server encrypted
pong, plain refused, ungranted blank. No workflow change
was needed for the server cases; the same step runs the
extended script. The check script is portable and
runs on Linux and macOS against `make tls-test-server`.
See `examples/tls.machina`. Hand test: `make
tls-test-server` in one terminal, then the client command it
prints in a second terminal; the server answers on its own
because a TLS read waits at most 5 seconds and a typed reply
is too slow. Delete the test certificate and key after.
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
Native binaries
parse the same grant flags from their command line and do not
resolve hostnames; use IP literals natively. HTTP is program
level from strings and JSON; see `examples/server.machina`:

```sh
./machina run --allow-effects 65 --allow-listen tcp:127.0.0.1:0 --allow-net tcp:127.0.0.1:0 examples/server.machina
./machina run --allow-effects 65 --allow-listen udp:127.0.0.1:0 --allow-net udp:127.0.0.1:0 examples/udp.machina
```

## Worked example

Print the 20th Fibonacci number. Two functions: entry `1` prints,
function `2` computes. Function 2 declares no effects because it
touches nothing outside itself.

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

Reading function 2: `401 0` loads slot 0 (the parameter). `101 0 2`
pushes the integer 2 (sign 0, magnitude 2). `303` is less-than.
`502 6` jumps to instruction 6 if the comparison is false. So when
the parameter is below 2, the function loads it and returns it
(`504`). Otherwise it calls itself with parameter minus 1 and
parameter minus 2, adds the results (`201`), and returns.

This program is `examples/fib.machina`. It prints `6765`.

A loop with locals, summing squares 1 to 10. This program was
written by a stranger agent from these docs alone, first attempt,
and prints `385`. It is `examples/squares.machina`:

```
1001 3 1 1 0 0 0 0 0
2001 1 0 2 0 1 23
  101 0 1
  402 0
  101 0 0
  402 1
  401 0
  101 0 10
  304
  502 19
  401 1
  401 0
  401 0
  203
  201
  402 1
  401 0
  101 0 1
  201
  402 0
  501 4
  401 1
  701
  705
  505
2999
```

Slot 0 is the counter, slot 1 is the sum. Both are initialized
before the loop, because a local must be written before it is read
and its type is fixed by the first store. Instruction 4 is the
loop top. There is no jump-if-true: `502` jumps when the
comparison is false, so invert the comparison to exit a loop.
Count instructions carefully; the header count must be exact.
The entry function ends with HALT (505) and an empty stack.
RETURN (504) is for called functions, and for an entry function
that returns an int exit code.

## Writing rules

- Integers are sign and magnitude: `101 <0 or 1> <magnitude>`.
  Negative seven is `101 1 7`.
- Floats are sign, mantissa, scale: `102 <sign> <mantissa> <scale>`
  means sign times mantissa times ten to the power of minus scale.
  3.5 is `102 0 35 1`.
- Strings are length and codepoints: `104 <length> <codepoint...>`.
  "Hi" is `104 2 72 105`.
- Arithmetic needs two ints or two floats. Convert with `801`
  (int to float) and `802` (float to int). There is no silent mixing.
- Jump targets are instruction indexes inside the same function,
  counting from 0.
- `CALL` is `503 <function id> <argument count>`. Arguments are pushed
  in order, first argument first.
- A void function returns with an empty stack. A value function
  returns with exactly one value of its declared type. The checker
  verifies this on every path.
- Strings and arrays are owned: exactly one owner at a time. Loading
  an owned local moves it out and empties the slot. DUP (106) cannot
  copy an owned value; CLONE (108) deep-copies it at explicit cost.
  Reads borrow: array and string reads and printing a string leave
  the owner on the stack below the result, so store it back or drop
  it with POP (105) or DROP_LOCAL (404). At RETURN or HALT no owned
  local may still be held. See the ownership section of
  [language.md](language.md).
- String power (650-661) borrows its owners and returns new owned
  strings. Indexes are codepoints. Slice clamps and never traps.
  Trim and case are ASCII only. Parse int (657) and parse float
  (658) answer value then ok; check ok before trusting the value.
  Float-to-string (659) uses the exact print form and parses back
  through 658, including inf and nan. Repeat (660) and replace
  (661) trap R017 past 100000000 result bytes, before allocating.
  Each owned result counts one allocation; find, affixes, and
  parses count none. See `examples/power.machina`.
- Data power (iteration 34): string maps (680-684, type
  4000004) mirror the int map with string values, string arrays
  (690-695, type 5000004) hold owned strings, split (696) and
  join (697) convert between text and string arrays, and
  results (662-667, type 6000000 plus the value type) hold a
  value or an error string with exactly one side live. Split
  with an empty delimiter gives one piece, the whole string;
  a trailing delimiter gives a trailing empty piece; joining
  an empty array gives the empty string. Taking the wrong
  side of a result traps R031. Prefer a result over an ok flag
  when the error itself matters. See `examples/data.machina`.
- Sets (670-675, type 13) hold distinct ints and are owned like
  maps: clone, drop, record fields, parameters, and returns all
  work. Add answers true only when newly inserted. The set stays
  below the bool after add, remove, and has, so store it back or
  drop it. Capacity hint outside 0 to 100000000 traps R018.
- Math (820-836) needs no effect. One definition runs in the
  interpreter and in emitted ARM64 and x86-64 code, bit-identical,
  no libm. Sin and cos are accurate to about one last-place unit
  up to absolute 1000000; beyond that accuracy fades and the
  result stays finite and identical everywhere. NaN in gives
  canonical NaN out, except pow with exponent zero or base one
  gives 1. Sqrt of a negative is NaN, log of zero is -inf, round
  is half away from zero, abs of the smallest int traps R003.
- Statistics (840-858) borrow the array and answer value then
  ok; check ok before trusting the value. Empty arrays are
  undefined for every statistic, sum included. Any NaN element
  makes a float statistic undefined. Infinity is allowed for
  sum, min, max, range, median, percentile, and mode, and
  refused for mean, variance, standard deviation, correlation,
  and regression. Variance and correlation are two-pass.
  Median, percentile, and mode sort a copy that counts one
  allocation and never move the caller array. Percentile
  percent is on the stack, 0 to 100, linear interpolation with
  rank = percent / 100 * (n - 1). Mode ties answer the
  smallest most frequent value. Int sum and range overflow
  answer ok false, never a trap. See `examples/stats.machina`.
- Calculus (860-865) names a function by number as an operand.
  The checker proves the signature and that the caller declares
  the callee effects, like CALL. Derivative is central
  difference with h = 6.055454452393343e-06 * max(1, abs(x)).
  Partial and gradient borrow the point and clone it for every
  evaluation, one counted allocation per clone, so the caller
  point never changes; gradient returns an owned float array.
  Integral is Simpson rule, steps even from 2 to 1000000,
  invalid answers ok false with zero evaluations. Root is
  bisection and minimize is golden section search, 200
  iterations each, invalid brackets answer ok false. Depth and
  the interpreter instruction budget are shared with the
  caller; derivative of derivative works until the 256 frame
  limit. See `examples/calculus.machina`.
- Build long strings with a builder (610-614), not concat in a loop:
  one allocation with reused capacity against one allocation per
  piece. Concat (607) is for joining two finished strings.
- Records: RECORD_NEW (620) takes the shape id and moves field values
  in, in order. RECORD_GET (621) copies a copy field and borrows the
  record. RECORD_SET (622) replaces a field and drops the old value.
  RECORD_SPLIT (623) consumes the record and moves every field out;
  it is the way to take an owned field.
- Explain before handing over: `machina explain <file.machina>`
  is how a human gets the sense of a numeric program in seconds.
  Effects are always shown in words, never as a bare mask. If the
  pseudocode shows steps and go-to lines instead of if or while,
  the shape was not a plain if or while; do not claim structure
  that is not there.
- Verify before shipping: `machina verify <file.machina>` runs
  every stage and gives one verdict. Ship only on PASS. A wrong
  opcode number is refused with the nearest valid number named.
- Native: `machina emit-asm [--target T] <file.machina> <file.s>`
  writes assembly, no C involved. Targets today: macos-arm64
  (default) and linux-arm64. Linux x64 assembly is planned;
  Windows and linux-x64 are emit-bin only. Machina must work on Mac, Linux,
  and Windows. The interpreter
  already runs on all three. Build with `clang -o program file.s`. The core subset is supported: numbers,
  bools, string literals, calls, jumps, contracts. Heap types,
  input, files, string power, sets, float-to-string, math,
  statistics, and calculus are refused by name (E300) in emit-asm; use
  emit-bin for heap types. The native binary has no instruction
  budget, so emit only for trusted programs.
- Direct binary: `machina emit-bin [--target T]
  <file.machina> <program>` writes a complete executable. No
  assembly letters, no assembler, no linker: Machina computes
  every instruction and the file headers itself. Targets:
  linux-arm64 (ELF, the default), macos-arm64 (Mach-O with an
  ad-hoc code signature written by Machina, no codesign tool),
  windows-x64 (PE32+ with a hand-written import table), and
  linux-x64 (static ELF, raw syscalls, no libc, no imports).
  On an x86_64 Linux machine the linux-x64 binary runs as
  emitted, and the test suite proves it: every example is
  emitted and run there, output compared with the
  interpreter.
  Windows imports grow only with the features used: the base
  five kernel32 names GetStdHandle, WriteFile, ExitProcess,
  VirtualAlloc, and VirtualFree; ReadFile for input;
  CloseHandle, CreateFileW, GetFinalPathNameByHandleW, and
  GetCurrentDirectoryW for files; GetTickCount64 for the
  clock; BCryptGenRandom from bcrypt.dll for map and set seeds and
  random; GetModuleHandleW, Sleep, and MultiByteToWideChar
  plus sixteen user32 names and StretchDIBits from gdi32 for
  window programs only, and Sleep plus six winmm names
  (waveOutOpen, waveOutPrepareHeader, waveOutWrite,
  waveOutUnprepareHeader, waveOutReset, waveOutClose) for
  audio programs only. emit-bin supports the core subset plus the heap
  types: owned strings (push, len, get, concat, push
  codepoint, int to string, equality, clone, print), int
  arrays and float arrays (new, get, set, len, push, pop,
  sort for int arrays), the builder (610-614), records
  (620-623, nested records and owned fields, deep clone,
  recursive drop), maps (630-634, string keys to int
  values, open addressing, tombstones, growth at 70 percent,
  owned key copies, deep clone), string power (650-661),
  sets (670-675), math (820-836), statistics (840-858), and
  calculus (860-865). Map and set hash seed comes from
  the operating system: getrandom on Linux, getentropy on
  macOS, BCryptGenRandom on Windows. The allocator is
  emitted code over mmap on Linux and macOS and VirtualAlloc
  on Windows, with the same 10000000 allocation budget as the
  interpreter; failure traps R016, budget traps R011, bounds
  trap R006 and R007, record depth traps R014, map capacity
  traps R015, random bound traps R008, string result size
  traps R017, set capacity traps R018. Input (708-709),
  files (710-713), clock (706), random (707), and graphics
  (901-911) are native too. The framebuffer touches no
  operating system except saving a PPM, which goes through
  the same confined file open, so native saves stay inside
  the current directory subtree. Window opcodes (912-916) are
  native on all four targets. A window-using Mac binary binds
  exactly _dlopen and _dlsym from libSystem through a hand-written
  dyld bind stream, and the emitted runtime dlopens AppKit,
  CoreGraphics, and libobjc from fixed system paths, mirroring
  the interpreter window. A window-using linux-arm64 binary
  speaks the X11 wire protocol over raw socket syscalls and
  stays a static ELF with no interpreter segment; the same
  holds for linux-x64. It reads
  DISPLAY from the environment, accepts :n, :n.screen, unix/:n,
  and localhost:n through /tmp/.X11-unix/X<n>, reads no
  authentication cookie, and gets a dummy when the server
  demands one. A window-using windows-x64 binary imports
  user32 and gdi32 as named above. emit-asm refuses window
  opcodes by name (E300). Audio opcodes (920-924) are native
  on all four targets too. An audio-using Mac binary binds
  exactly _dlopen and _dlsym and loads AudioToolbox from its
  fixed system path. An audio-using Linux binary (ARM64 or
  x86-64) opens
  the OSS device /dev/dsp with raw syscalls and stays a
  static ELF. The interpreter speaks ALSA through dlopen of
  libasound with no link dependency, falling back to OSS;
  native Linux binaries are OSS only, so an ALSA-only
  machine gets a dummy from a native binary, and verify
  names that limit. An audio-using windows-x64 binary imports winmm as
  named above. emit-asm refuses audio opcodes by name
  (E300). A program without window, audio, concurrency,
  or TLS opcodes keeps the exact old layout and import
  surface on every target. A TLS-using Mac binary binds
  exactly _dlopen and _dlsym and loads Security and
  CoreFoundation from fixed framework paths; it is built
  in iteration 46 with the MacBook verdict pending. A TLS-using windows-x64 binary imports kernel32, ws2_32, and bcrypt and loads secur32, crypt32, ncrypt, and advapi32 at run time; built in iteration 47 with the GitHub Actions verdict pending. Native files are confined to the current directory
  subtree always; there is no grant and the program cannot
  widen it. On Linux and macOS every path component is
  opened with openat and O_NOFOLLOW, so any symlink in the
  path is refused. On Windows the parent and any existing
  final component must resolve inside the current directory
  by final path before opening. Native random is seeded by
  the operating system and differs run to run; the
  interpreter is deterministic. PRINT_FLOAT (702) is native
  on all four targets since iteration 20, and in emit-asm:
  one exact integer formatter, mirrored in emitted code,
  prints byte-identical %.15g text everywhere. The formatter
  is emitted only when PRINT_FLOAT is used, uses a fixed
  stack buffer, and counts no allocation. FLOAT_TO_STRING
  (659) reuses that formatter and counts one allocation for
  the string it returns. Math helpers are emitted only when
  math opcodes are used, the statistics helper only when
  statistics opcodes are used, and string and set helpers only
  when those opcodes are used, so programs without them do
  not carry them.
  `machina verify` names every interpreter-only instruction
  in the program. Native run is verified on x86_64 Linux by
  the test suite. Native run is not yet verified on ARM64,
  on a Mac, or on Windows; encodings, signature page hashes,
  PE structure, and imports are verified in the test suite.
  Emit only for trusted programs, same as emit-asm.
- Running the Windows binary, exact steps on a Windows machine.
  If a step is done, you can skip it. One idea per step:
  1. Get the machina folder onto the Windows machine, with a
     fib.exe made by emit-bin --target windows-x64, or build
     machina there and make fib.exe there.
  2. Open Command Prompt or PowerShell.
  3. Go to the folder that holds fib.exe.
  4. Run it: `.\fib.exe`.
  5. Expected output: `6765`.
  The same steps with hello print `Hello from Machina`, loop
  prints `5000050000`, contracts prints `84`, squares prints
  `385`, ownership prints `ownedowned` then `24`, array prints
  `150`, records prints `30` then `Bigyan 2026`, maps prints
  `3`, `2`, then `10`. Echo reads one line and prints it back.
  Files creates note.txt in the current folder and prints
  `written by numbers`. Effects prints one number below 100;
  native random is seeded by the operating system, so the
  exact number differs run to run. If Windows refuses to run
  it, copy the exact message or error code. That message is
  the verdict this iteration is waiting for. Note: a
  downloaded .exe can draw a SmartScreen warning because it
  is unsigned; that warning is about provenance, not about
  the code. Building it locally avoids the download mark.
- Running the Mac binary, exact steps on Bigyan's MacBook. If a
  step is done, you can skip it. One idea per step:
  1. Open Terminal.
  2. Go to the machina folder: `cd path/to/machina`.
  3. Build the tool: `make`.
  4. Make the Mac program:
     `./machina emit-bin --target macos-arm64 examples/fib.machina fib`
  5. Make it executable: `chmod +x fib`.
  6. Run it: `./fib`.
  7. Expected output: `6765`.
  The same steps with hello print `Hello from Machina`, loop
  prints `5000050000`, contracts prints `84`, squares prints
  `385`, ownership prints `ownedowned` then `24`, array prints
  `150`, records prints `30` then `Bigyan 2026`, maps prints
  `3`, `2`, then `10`. Echo reads one line and prints it back.
  Files creates note.txt in the current folder and prints
  `written by numbers`. Effects prints one number below 100;
  native random is seeded by the operating system, so the
  exact number differs run to run. If macOS refuses to run
  it, copy the exact message. That message is the verdict
  this iteration is waiting for.
- Contracts: ASSERT (810), REQUIRE (811, entry, blames the caller),
  ENSURE (812, exit, blames the function) take a bool and trap if
  false. REFINE_RANGE (813) takes lo sign, lo, hi sign, hi operands
  and traps outside the range; CHECK_RANGE (814) answers a bool.
  The checker proves known constants: a literal outside its range
  or a provably false contract is rejected before running. See
  `examples/contracts.machina`.
- Maps and arrays: MAP_NEW (630) takes a capacity hint. MAP_PUT
  (631), MAP_GET (632), and MAP_REMOVE (633) borrow the key string
  and return an ok or replaced bool; MAP_LEN is 634. Arrays grow:
  ARRAY_PUSH (615), ARRAY_POP (616), ARRAY_SORT (617). Float arrays
  are type 9, operations 640-645. See `examples/maps.machina`.
- Input and files: READ_LINE (708) and READ_INT (709) return the
  value and an ok bool. FILE_OPEN (710) takes a path string and mode
  int (0 read, 1 write, 2 append) and returns a linear file and an
  ok bool; paths are confined to the runner's allow-dir in the
  interpreter and to the current directory subtree in native
  code, so use relative paths and never a symlink. A file must
  be closed exactly once with
  FILE_CLOSE (713); never POP or CLONE it. Declare effects 2 and 16;
  the runner grants them only with `--allow-effects`. See
  `examples/echo.machina` and `examples/files.machina`.
- CLI power: ARG_COUNT (714) and ARG_GET (715) read command
  line arguments, ENV_GET (716) reads an environment variable,
  all under the input effect (2), granted only with
  `--allow-effects`. Interpreter user arguments go after `--`.
  PRINT_ERR_STRING (717) and PRINT_ERR_INT (718) write standard
  error under the console effect. DIR_LIST (719) answers sorted
  names joined by newline; FILE_EXISTS (720), FILE_IS_DIR
  (721), FILE_SIZE (722), MKDIR (723), REMOVE_FILE (724), and
  RENAME_FILE (725, never overwrites) stay inside the same
  confinement as FILE_OPEN under the file effect (16). JSON
  726 to 735 is strict text access with ok bools, duplicate
  keys first wins, raw slices for nesting, no effect. Dates
  736 to 739 are pure UTC arithmetic, years 0000 to 9999;
  UNIX_TIME_S (740) needs the clock effect. Exact CLI demo
  steps. If a step is done, you can skip it:
  1. Build the tool: `make`.
  2. Set the demo variable and run with arguments:
     `MACHINA_DEMO=hello ./machina run --allow-effects 23 examples/cli.machina -- first second`
  3. Expected: `2`, `true`, `first`, `true`, `hello`, `true`,
     the sorted names in the current folder, then `true`,
     `machina`, `true`, `42`, `true`, `true`, `true`,
     `2026-01-01T00:00:00.000Z`, `4`, `true` on standard
     output, and `cli demo stderr` on standard error.
  4. Native form: `./machina emit-bin --target macos-arm64 examples/cli.machina cli`,
     then `chmod +x cli`, then
     `MACHINA_DEMO=hello ./cli first second`. Same output,
     with the folder list naming the files beside it.
- Graphics: GFX_NEW (901) takes width and height and returns a
  framebuffer and an ok bool. Each side is 1 to 4096, at most
  16777216 pixels; a refused size returns a zero dummy and ok
  false. Colors are packed ints, 0xRRGGBB, masked to 24 bits.
  GFX_CLEAR (902), GFX_SET (903), GFX_RECT (904), GFX_LINE (905,
  Bresenham), and GFX_DISC (906) draw and clip always; hostile
  coordinates are clamped, then clipped, and never write
  outside the picture. GFX_GET (907) borrows and answers the
  pixel color or -1 outside. GFX_WIDTH (908) and GFX_HEIGHT
  (909) borrow. GFX_BLIT (911) copies a source framebuffer onto
  the destination and borrows the source. GFX_SAVE_PPM (910)
  borrows the framebuffer and the path string, writes a binary
  PPM image, and needs both the graphics effect (32) and the
  file effect (16) declared, because it writes a file through
  the same confinement as FILE_OPEN. The runner grants
  graphics only with `--allow-effects`; it is not in the
  default mask. Saving the frame is one way a picture is seen;
  presenting it in a window is the other. See
  `examples/race.machina`. Exact steps
  to draw the race picture. If a step is done, you can skip it:
  1. Build the tool: `make`.
  2. Run the demo:
     `./machina run --allow-effects 49 examples/race.machina`
  3. Expected output: `true`.
  4. Open `race.ppm` in the current folder with an image
     viewer. It is a 960 by 540 picture: a sunset desert
     highway with mountains, a town silhouette, guardrails,
     lamps, and signs, and a sleek lime wedge supercar seen
     from behind, with a rear wing, glowing Y-shaped
     taillights, a diffuser, and twin exhausts.
  The grant mask 49 is console (1) plus file (16) plus
  graphics (32).
- Window: GFX_WINDOW_OPEN (912) borrows a title string and takes
  width and height, each side 64 to 4096, at most 16777216
  pixels, one window at a time. It returns a linear window and
  an ok bool. The interpreter opens a real window on macOS
  through AppKit, on Linux through the X11 wire protocol over
  the Unix socket named by DISPLAY, and on Windows through
  user32 and gdi32. No display, an unsupported DISPLAY host, a
  server that demands authentication, and any other failure
  return a dummy window and ok false. Close the dummy too,
  exactly once.
  GFX_PRESENT (913) borrows window and framebuffer, shows the
  picture scaled to the window, pumps events, and answers
  false when the user closed the window. GFX_POLL_KEY (914)
  borrows the window and answers a key number and an ok bool
  without blocking: escape 27, return 13, space 32, letters
  and digits as lowercase ASCII, arrows 1001 left, 1002 right,
  1003 up, 1004 down, other keys 0, no key -1 and false.
  GFX_WINDOW_CLOSE (915) consumes the window exactly once;
  never POP or CLONE it, including inside a record.
  GFX_SLEEP_MS (916) sleeps, clamped to 0 to 60000. All five
  need the graphics effect (32) declared, and granted in the
  interpreter. Native emit-bin supports them on all four
  targets; emit-asm refuses them by name (E300). See
  `examples/window.machina`. Exact steps on Bigyan's MacBook.
  If a step is done, you can skip it. One idea per step:
  1. Open Terminal.
  2. Go to the machina folder: `cd path/to/machina`.
  3. Build the tool: `make`.
  4. Run the window demo:
     `./machina run --allow-effects 33 examples/window.machina`
  5. Expected: it prints `true` and a window titled Machina
     Window opens with an animated sunset highway and a lime
     supercar. The road bands rush toward you.
  6. Press left and right arrow keys, or A and D. The car
     steers.
  7. Press ESC, or click the window close button. The program
     exits cleanly.
  The grant mask 33 is console (1) plus graphics (32). If it
  prints `false`, no window opened; copy the exact output and
  any error message. That message is the verdict this
  iteration is waiting for. On Linux the same command opens
  the window when DISPLAY names a reachable X server, for
  example DISPLAY=:0 in a desktop session. With no DISPLAY,
  or a server that demands an authentication cookie, it
  prints `false` and exits cleanly. Under Xvfb it prints
  `true` and animates; that run is verified in the test
  suite. Native window on Linux, no interpreter: emit with
  `./machina emit-bin --target linux-arm64 examples/window.machina window`,
  make it executable with `chmod +x window`, run `./window`
  on an ARM64 Linux machine with DISPLAY set. Expected:
  `true` and the animated window; arrows or A and D steer,
  ESC or the close button exits. Native ARM64 run is not
  verified yet. On Windows, build the interpreter with a
  Windows C compiler and link user32 and gdi32, then run
  `machina run --allow-effects 33 examples/window.machina`.
  Expected: `true` and the animated window. Or emit the
  native binary with
  `./machina emit-bin --target windows-x64 examples/window.machina window.exe`
  and run `window.exe` on Windows. Expected: `true` and the
  animated window, arrows or A and D steer, ESC or the close
  button exits. Windows interpreter build is proved in CI
  (2027-01-01); Windows window and native run are not
  verified yet; copy any exact error message.
  Native window on the Mac, no interpreter. Exact steps. If a
  step is done, you can skip it. One idea per step:
  1. Open Terminal.
  2. Go to the machina folder: `cd path/to/machina`.
  3. Build the tool: `make`.
  4. Emit the native window binary:
     `./machina emit-bin --target macos-arm64 examples/window.machina window`
  5. Make it executable: `chmod +x window`.
  6. Run it: `./window`.
  7. Expected: it prints `true` and a window titled Machina
     Window opens with the animated sunset highway and the
     lime supercar, with no interpreter involved.
  8. Press left and right arrow keys, or A and D. The car
     steers.
  9. Press ESC, or click the window close button. The program
     exits cleanly.
  If it prints `false`, or macOS refuses to run it, or it
  crashes, copy the exact output, refusal, or crash message.
  That message is the verdict this iteration is waiting for.
- Audio: AUDIO_OPEN (920) takes a sample rate and a channel
  count, rate 8000 to 192000, channels 1 or 2, one device at
  a time. It returns a linear audio device and an ok bool.
  The interpreter plays through AudioQueue on macOS, ALSA
  through dlopen on Linux with OSS /dev/dsp as fallback, and
  waveOut on Windows. Native Linux binaries are OSS only. Close the dummy
  too, exactly once. AUDIO_WRITE (921) borrows the device
  and an int array, queues whole frames of signed 16-bit
  samples interleaved by channel, clamps each sample, never
  blocks, and answers frames accepted. AUDIO_SPACE (922)
  borrows and answers free frames in the queue.
  AUDIO_TONE (924) borrows the device and queues a generated
  sine tone, frequency hertz, milliseconds, volume
  permille, clamped to 20 to 20000 hertz and half the rate,
  0 to 10000 milliseconds, 0 to 1000 permille, with a fade
  in and out so it does not click. It waits as the queue
  drains and answers true only when every frame was queued.
  AUDIO_CLOSE (923) consumes the device exactly once, waits
  for queued sound to finish first, and closing a dummy
  succeeds; never POP or CLONE it, including inside a
  record. All five need the audio effect (128) declared,
  and granted in the interpreter; it is not in the default
  mask. Opening counts one allocation, dummy included.
  Native emit-bin supports them on all four targets;
  emit-asm refuses them by name (E300). See
  `examples/audio.machina`, an engine rev: queued tones
  sweeping up, then one PCM array write. Exact steps on
  Bigyan's MacBook. If a step is done, you can skip it. One
  idea per step:
  1. Open Terminal.
  2. Go to the machina folder: `cd path/to/machina`.
  3. Turn the Mac volume low first. The demo plays sound.
  4. Build the tool: `make`.
  5. Run the audio demo:
     `./machina run --allow-effects 129 examples/audio.machina`
  6. Expected: it prints `true` and you hear an engine rev,
     tones sweeping up, then the program exits cleanly.
  The grant mask 129 is console (1) plus audio (128). If it
  prints `false`, or prints `true` and stays silent, copy
  the exact output and any error message. That message is
  the verdict this iteration is waiting for. On Linux the
  same command plays through ALSA or an OSS device; with no
  sound device it prints `false` and exits cleanly. On Windows, build the
  interpreter with a Windows C compiler and link user32,
  gdi32, and winmm, then run
  `machina run --allow-effects 129 examples/audio.machina`.
  Expected: `true` and the engine rev. Or emit the native
  binary with
  `./machina emit-bin --target windows-x64 examples/audio.machina audio.exe`
  and run `audio.exe` on Windows. Expected: `true` and the
  rev. Windows interpreter build is proved in CI
  (2027-01-01); Windows audio and native run are not
  verified yet; copy any exact error message.
  Native audio on the Mac, no interpreter. Exact steps. If
  a step is done, you can skip it. One idea per step:
  1. Open Terminal.
  2. Go to the machina folder: `cd path/to/machina`.
  3. Turn the Mac volume low first.
  4. Build the tool: `make`.
  5. Emit the native audio binary:
     `./machina emit-bin --target macos-arm64 examples/audio.machina audio`
  6. Make it executable: `chmod +x audio`.
  7. Run it: `./audio`.
  8. Expected: it prints `true` and you hear the engine rev,
     with no interpreter involved, then it exits cleanly.
  If it prints `false`, stays silent, or macOS refuses to
  run it, copy the exact output, refusal, or crash message.
- Declare the smallest effect mask that covers what the function and
  its callees do. Declaring effects you do not use is allowed;
  using effects you did not declare is rejected.

## Modules and local packages

Split a big program into module files. A module starts with
1002, not 1001:

```text
1002 3 <module id> <entry function id or 0> <function count>
     <shape count> <seal: four numbers>
     <export count> (<kind> <id>)...
     <import count> (<kind> <local id> <module id> <export id>)...
then shapes and functions exactly as in a program
```

Kind 1 is a function, kind 2 is a shape. Entry id 0 means a
library module. Only exported numbers can be imported; private
functions are refused at link time with E316. An import gives
the imported thing a local placeholder number in your module.
Call the placeholder like a local function. Use placeholder
numbers far from your own, like 9001. An imported shape also
needs a placeholder shape declaration `3001 <local id> 1 1`;
the real fields come from the exporting module at link time.
You may re-export an imported number by exporting its
placeholder. Circular imports between modules work.

A text manifest lists the files, because paths are letters:

```text
name modules-demo
version 1.0.0
license Apache-2.0
entry main.machina
module 2 mathx.machina
depend 7 greeter 1.0.0
```

Name, version, license, and entry are required. Module lines
give each other module its number, which must match the number
inside the file. A depend line names a local package folder by
an alias number and exact version. The package folder holds a
machina.manifest of the same form; its export lines, when
present, limit what outsiders may import. There is no registry
and no downloading. Module paths stay inside the manifest
folder. Circular package dependencies are refused.

Workflow:

```text
./machina seal main.machina
./machina seal mathx.machina
./machina seal greeter/greeter.machina
./machina link demo.manifest demo.machina
./machina verify demo.manifest
./machina run demo.manifest
```

Sealing a module validates structure and writes its seal. The
link verifies every module seal, renumbers functions and
shapes so local numbers never collide, rewrites call, calculus,
and record references, runs the full checker on the merged
program with effects counting across module boundaries, strips
dead code, and seals one ordinary program. Run, check, verify,
explain, pack, and emit-bin all accept the manifest directly.
Explain on a manifest shows the module structure. The shipped
example is examples/modules/demo.manifest; it prints
`Hello from a package`, `81`, `42`. Full rules: manual
chapter 23.

## Concurrency

Threads and channels, opcodes 930 to 940, effect 256, explicit
runner grant only, for example `--allow-effects 257`. Spawn
moves arguments into a new thread; the handle type token is
1000000 plus the result type token, and join consumes it
exactly once, answering the result and an ok bool. A trapped
thread answers a dummy result and ok false. Channels are
bounded, capacity 1 to 1024, one producer and one consumer:
send end token 2000000 plus element token, receive end
3000000 plus element token, ends linear and borrowed by send
and receive, so store the end back after each use. Send waits
while full, receive waits while empty and open, try variants
never wait, close wakes waiters. Only sendable types cross:
scalars, string, array, builder, map, float array,
framebuffer, set, records of sendable fields, channel ends as
spawn arguments. File, window, audio, and handles never
cross. Limits: 64 live threads, 1024 live channels, 8 MiB
stack each. Refusals are ok false values. Deadlock is
possible and not detected: close every send end when the
producer is done. Example: examples/threads.machina prints
385 with grant 257. Full rules: manual chapter 24.

## When the checker rejects your program

The error names the function, the instruction index, the opcode, and a
code. [checker.md](checker.md) explains every code. Fix the cause,
not the symptom: most rejections are a wrong type on one path, an
undeclared effect, or a stack that has different shapes where two
paths merge.
