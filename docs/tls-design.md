# Machina TLS design

Status: design approved by Bigyan, Route A. Iteration 39
built the Linux interpreter TLS client from this design:
opcode 963 TLS_CONNECT, grant word tls:, mandatory chain,
expiry, and hostname verification, runner-only --tls-ca, no
insecure bypass. Iteration 40 adds the macOS interpreter
client through SecureTransport and SecTrust evaluation loaded
at run time, proved on the maintainer MacBook on 2027-01-01:
ungranted blank, self-signed rejected, `--tls-ca` accepted,
pong received. Iteration 41 adds the Windows interpreter
client through Schannel (secur32.dll) and the certificate
chain API (crypt32.dll), loaded at run time, proved on a
GitHub Actions Windows runner on 2027-01-01, commit
f020b6ec: ungranted blank, no-CA rejected, with-CA pong,
Linux guard job green in the same run. A GitHub Actions
workflow, `.github/workflows/windows-tls.yml`, carries
the Windows check to a Windows runner with MSYS2 UCRT64
and `mingw32-make CC=gcc` (the mingw make package
installs `mingw32-make.exe`, not `make.exe`) on every push. Iteration 42
builds the TLS server phase, Linux interpreter first,
iteration 43 adds the macOS server, and iteration 44
adds the Windows server:
NET_LISTEN under an exact tls listen grant makes a TLS
listener, opcode 964 is TLS_ACCEPT (the optional
TLS_NEGOTIATED idea is cut), runner --tls-cert and
--tls-key together, bad or mismatched files exit 2, key
permissions warn, TLS 1.2 floor, strong suites, ALPN
http/1.1, no renegotiation, no session tickets, SNI
ignored with one certificate, no client certificate
requested in version 1, plain TCP refused with no
plaintext leak, proved by make tls-server-test with
curl. On macOS SecureTransport is the server stack:
SSLCreateContext server side, SSLSetCertificate with a
SecIdentity built in memory by SecIdentityCreate from
the runner PEM certificate and RSA or EC private key
(PKCS#8, PKCS#1, or SEC1; encrypted keys refuse), no
keychain touched, key bytes wiped after import, no
client certificate requested, same floor, ciphers,
ALPN, and deadline as the client. First real Mac run
2027-01-01 failed silent: curl empty, server stderr
empty. The accept path now names every setup stage with
its OSStatus on stderr, retries the handshake at once
when a callback moved bytes (a partial ClientHello read
must not wait for more client bytes, that deadlocks),
sets key size and can-sign on key import, logs cipher
fallbacks, and treats a server ALPN refusal as logged
and non-fatal. Mac server proof is pending the rerun of
make tls-server-test, whose output now prints server
stderr on failure. Mac server was proved on the
maintainer MacBook 2027-01-02 after the round 3 fix:
CoreFoundation constants loaded by dlsym needed
dereference, and passing the variable address crashed
with SIGBUS before any log. Round 2 on the maintainer MacBook
failed earlier still: curl exit 7, connection refused,
both server streams empty, so a listen stage failed
silently before accept. The listen path now logs every
stage on stderr: grant match, identity load, resolve
candidates with family, socket, bind with errno, listen,
and the bound family and port; an ungranted listen names
its refusal too. The example and test now use 127.0.0.1
instead of localhost, because localhost can resolve to
IPv6 first on macOS while another tool tries IPv4, and
the test waits for the listening line and retries curl
for up to 5 seconds. Iteration 44 builds the Windows
server through Schannel AcceptSecurityContext, identity
in memory: chain in a memory certificate store, key as
an NCrypt import under a random name in the machine
key store (RSA or EC, PKCS#8, PKCS#1,
or SEC1; encrypted keys refuse), joined to the leaf by
CERT_NCRYPT_KEY_HANDLE_PROP_ID, mismatched pair refused
by public half compare, finalized, deleted on
close, because Schannel in LSASS as SYSTEM
cannot use an ephemeral unnamed key or a user store
key for server credentials. Administrator rights may
be required to write the machine store; without them
the import falls back to the user store, logged. A
crash can orphan the named key. Credential acquire tries SCH_CREDENTIALS version 5 with TLS parameters disabling everything below TLS 1.2, then version 5 plain, then legacy version 4, then a PFX re-import route, then for RSA keys a legacy CryptoAPI machine container route, each form logged with its status and the winning form cached. Allow-export is set on the named key before finalize, because setting it after finalize is refused; that is the honest export window: if a direct form wins, the named key stays exportable in its store until deleted on close, and if the PFX or CryptoAPI route wins, the direct key is deleted at once. The PFX export uses a random password, blob and password are wiped, the imported key is set non-exportable, a persisted imported key is deleted on close, and the CryptoAPI container is random-named and deleted on close. Key bytes wiped
after import. The check script
gained server cases in the same CI step, so no workflow
change is needed. Built and stub-compiled on Linux,
proved in the GitHub Actions Windows run 2027-01-02.
Iteration 45 builds native TLS for linux-x64: a program
using TLS_CONNECT or TLS_ACCEPT emits a dynamic ELF whose
only needed library is libc.so.6 and whose only imports
are dlopen and dlsym, resolving OpenSSL libssl and
libcrypto at run time like the Linux interpreter, fail
closed when missing, never plain. Iteration 46 builds
native TLS for macos-arm64: the emitted Mach-O binds
dlopen and dlsym only from libSystem, the same dyld
route as native Mac window code, and emitted ARM64 code
dlopens Security and CoreFoundation from fixed framework
paths and calls SecureTransport through function
pointers, mirroring the interpreter Mac client and
server. Constants that are variables holding CF object
pointers, kSecAttrKeyType and kCFBooleanTrue and kin,
are dereferenced once after dlsym; callback struct
tables keep their direct address. That audit is the
interpreter lesson from the Mac server crash, applied
to every constant the emitted code resolves. The server
identity is built in memory, no keychain. Built, with
Mach-O structure, strings, and non-TLS byte identity
checked in the suite; the MacBook run verdict is
pending, proved there by make native-tls-mac-test, so
native Mac TLS is not proved on a real Mac yet. Native
hosts are IP literals only; a hostname is refused
honestly. Iteration 47 builds native TLS for
windows-x64: the emitted PE imports kernel32, ws2_32,
and bcrypt only, and emitted x86-64 code loads
secur32, crypt32, ncrypt, and advapi32 at run time
through LoadLibraryA and GetProcAddress, calling
Schannel, the certificate chain API, NCrypt, and
CryptoAPI through function pointers, mirroring the
Windows interpreter client and server. Manual chain,
expiry, and IP SAN verification, narrow runner
--tls-ca anchor rule, no SNI for an IP literal, ALPN
http/1.1, TLS 1.2 floor, exact grants before any
socket, ambiguous tcp and tls grants refused, 5 second
handshake deadline, read and write caps, close frees
exactly once, missing DLL or symbol answers a dummy
handle and ok false, never plain TCP. The server
identity ladder is exactly iteration 44: named random
NCrypt key in the machine key store first, export
policy set before finalize, v5 with TLS parameters,
v5 no parameters, v4, PFX no-persist and persisted,
legacy CryptoAPI machine container, each form logged,
first success cached, key and container deleted on
close, mismatch refused by public half compare. Built,
with PE structure, imports, TLS strings only in TLS
binaries, and non-TLS Windows byte identity checked in
the suite; the GitHub Actions run verdict is pending,
proved there by the native PE cases in
tests/windows-tls-check.py in the same CI step, no
workflow change, test certificate keyUsage including
keyEncipherment, pem and binary files cleaned after.
Native Mac TLS also stays verdict pending. Linux-arm64
still refuses the TLS opcodes by name with E300.
Non-TLS native programs stay byte for
byte unchanged. Plain TCP and
UDP bytes remain visible on the wire; TLS bytes do not.

## Why TLS, and why carefully

Locked network (iterations 30 and 35) already decides where a
program may talk: declared effect 64, exact runner grant, no
grant means no packet. TLS answers a different question: who is
on the other end, and can anyone in the middle read or change
the bytes. Without TLS, a granted connection to a bank, a mail
server, or an API is readable and changeable by every network
between here and there. With TLS done wrong, the program
believes it is safe while it is not. That is worse than plain
TCP, because plain TCP never promised anything. So the rule
for this design: verification is mandatory, there is no
insecure bypass, ever, in any flag, environment variable, or
program instruction. A connection that cannot be verified
fails closed, the same shape as an ungranted connection today.

## Threat model

In scope, TLS must stop:

- A passive reader on the path reading program bytes.
- An active attacker on the path changing bytes, injecting
  bytes, or replaying old bytes.
- An impostor server: wrong host, expired certificate,
  self-signed certificate nobody vouched for, certificate for
  a different name, broken chain to a trusted root.
- Downgrade: attacker forcing an old protocol version or a
  weak cipher the design does not allow.
- The program itself widening its reach: TLS must not become
  a general socket in disguise. The grant rule still decides
  the destination before any of this starts.

Out of scope, stated plainly:

- A compromised operating system, root store, or machine.
  If the runner machine trust store is poisoned, TLS inherits
  that poison. Same trust root as every browser on the box.
- A granted hostname resolving to a private address. That is
  already the runner trust decision in locked network, and
  TLS does not change it. The certificate must still match
  the granted name.
- Traffic analysis: who talks to whom, when, and how much.
  TLS hides content, not metadata.
- A server that is itself malicious or compromised. TLS
  proves you reached the named host, not that the host is
  honest.
- Denial of service beyond the existing limits below.

## Grant rule extension

TLS is a protocol word in the same grant, nothing new to
learn:

```sh
--allow-net tls:HOST:PORT
--allow-listen tls:HOST:PORT
--allow-net tls:[::1]:PORT
```

Rules, all inherited from TCP and UDP grants:

- Declared effect 64 in the program, and the exact grant from
  the runner. Both required. A `tcp:` grant never allows TLS
  and a `tls:` grant never allows plain TCP. Downgrade by
  grant confusion is refused by construction.
- Strict parsing, no wildcards, exact host match after ASCII
  lowercasing, port decimal with no leading zeros.
- Grant checked before DNS and before any socket. Ungranted
  TLS destination: dummy handle, ok false, no DNS lookup
  leaked, no connection attempted, no handshake bytes sent.
- At most 16 grants total across protocols, as today.
- Port 0 ephemeral rule unchanged for listen grants. For a
  TLS connect grant, port 0 reaches only a live TLS listener
  this same run created under a port 0 listen grant, same
  host, same protocol word. Never another process.
- Redirects stay the program problem: a new host needs a new
  grant, and its certificate must match that new name.

One runner option is added, and it is not a bypass:

```sh
--tls-ca FILE
```

This names an extra certificate authority file the runner
trusts, for a private server or a self-signed test server.
The program cannot set it, read it, or widen it. It replaces
nothing: hostname verification, expiry, and chain checks all
still run. Without this flag, only the operating system trust
store is used. There is deliberately no `--tls-insecure`,
no `--tls-skip-verify`, and no environment variable that
turns verification off. If a future need seems to want one,
the answer is a runner-supplied CA file, which keeps the
trust decision with the runner, named and visible.

## Verification, mandatory and complete

Every TLS client connection, before one program byte is sent:

1. Chain: server certificate chains to a root in the trust
   store, every signature in the chain valid, every
   certificate inside its validity dates, basic constraints
   and key usage respected.
2. Hostname: certificate names the granted host, in the
   subject alternative name list, exact or single-label
   wildcard by the standard rules. IP literal grants need an
   IP subject alternative name. The granted name is the name
   checked, never a name the server suggests.
3. SNI: the granted hostname is sent as server name
   indication, so shared hosting serves the right
   certificate. IP literals send no SNI.
4. ALPN: offer `http/1.1` only at first. No HTTP/2 claim
   until a program-level need is proved. The negotiated
   protocol is readable by the program if an opcode for it
   is added; mismatch is not an error by itself.
5. Version floor: TLS 1.3 preferred, TLS 1.2 floor. TLS 1.0,
   1.1, and SSL anything are refused, even if the server
   offers nothing else. Strikeable default: Bigyan may order
   TLS 1.3 only. Cost of 1.3 only: some older servers become
   unreachable. Cost of the 1.2 floor: more cipher and
   handshake surface to get right.
6. Cipher suites: only authenticated encryption suites.
   TLS 1.3 suites as standard. For TLS 1.2, ECDHE with
   AES-GCM or ChaCha20-Poly1305 only. No static RSA key
   transport, no CBC, no RC4, no NULL, no export, no
   anonymous Diffie-Hellman. Forward secrecy always.
7. Failure shape: any verification failure answers dummy
   handle and ok false, sends no program bytes, and the
   reason is available to the runner on stderr in plain
   words, for example: `tls: certificate does not name
   example.com, connection refused`. The program sees only
   ok false, so a hostile program cannot probe certificate
   details as an oracle beyond success or failure.

Revocation honesty: checking whether a certificate was
revoked needs OCSP or CRL fetching, which is itself network
traffic to a host nobody granted. Design default: rely on
the operating system TLS stack behavior where route A is
chosen, state in the manual exactly what each platform does,
and never claim revocation checking Machina does not do.
Short-lived certificates are the industry direction; Machina
will not invent a revocation side channel that breaks the
grant rule.

## Client first, server later

Phase 1 is TLS client only: connect out under a grant, the
common case for APIs, mail submission, and HTTPS fetching.
Phase 2, only after client proof on real machines, is TLS
server: listen under a grant with a runner-supplied
certificate and key file, `--tls-cert FILE --tls-key FILE`,
key file permissions checked like the signing key, never
readable by the program, never embedded in the program.
Server phase needs its own design pass on client certificate
requests (default: never request one) and handshake abuse
limits. Naming both phases now keeps the grant syntax stable.

## Opcodes, proposed, not built

Smallest surface that fits the existing network family.
Free numbers in the 950s network range start at 963.

- `963 TLS_CONNECT string int -> connection bool`: host,
  port, answers a connection and ok. Reuses the connection
  type 15, linear, close with NET_CLOSE_CONN 955, read with
  NET_READ 953, write with NET_WRITE 954. The runtime handle
  knows it is TLS; the checker needs no new type.
- `964 TLS_NEGOTIATED connection -> string bool` (optional,
  strikeable): negotiated ALPN protocol and version in one
  string, for programs that must know. Cut it if unused.

No opcode can set verification off, supply a CA, or read
certificate contents. Trust inputs belong to the runner,
never to the program. That is the same line as grants.

## Limits, same as locked network

TLS inherits every network limit, counted on plaintext bytes
the program sees: 64 live connections, 16 listeners, 1024
total connections per run, 16 MiB in and 16 MiB out per
connection, read chunk 1 to 65536, 5 second timeouts on
connect, handshake, read, and write. Handshake adds two:
certificate chain size cap and handshake time inside the
same 5 seconds, so a slow-drip handshake cannot hold a
connection slot forever. A record larger than the read chunk
is delivered in pieces, never buffered whole past the cap.

## Explain wording

Explain must say TLS in plain words before running, next to
the grant it needs. Proposed exact shape:

```text
network: encrypted TLS connection to example.com port 443,
certificate must name example.com, grant --allow-net tls:example.com:443
```

And verify notes state the implementation route and its
limits per platform, the same honesty pattern as ALSA and
native hostname resolution today. No silent platform gaps.

## The three routes

### Route A: operating system TLS, loaded at run time

Use each platform TLS stack, loaded with dlopen or the
platform equivalent, no link dependency, the same route as
ALSA, Mac AudioQueue, and Windows keygen randomness.

- Linux: OpenSSL `libssl.so.3`, falling back to `libssl.so`.
  Trust store: system CA bundle, `SSL_CERT_FILE` respected
  by OpenSSL itself.
- macOS: Security framework trust evaluation with Secure
  Transport, or Network framework. OpenSSL is not shipped
  as a stable system library on macOS, so do not plan on
  it. Trust store: system keychain roots.
- Windows: Schannel through `secur32.dll`, trust store from
  the Windows certificate store through `crypt32.dll`.

Strengths: audited by the world, certificate parsing and
chain building done by code with decades of hostile input
behind it, revocation and root updates arrive with the
operating system, no crypto written by us beyond glue.
Weaknesses: three platform implementations to write and
test, behavior differs in corners (error detail, TLS 1.2
suite lists, ALPN handling), and the native binary problem
below. Interpreter size grows by glue only; the TLS code
itself lives in the operating system.

Native binary problem, stated plainly: emitted native
binaries carry their own runtime and import almost
nothing. A native TLS client must dlopen the same platform
libraries from emitted code and call through function
pointers, the way native Mac window code already dlopens
libSystem. Iteration 45 solves it for linux-x64 with a
dynamic ELF: PT_INTERP, PT_DYNAMIC, a SysV hash, dynamic
symbols for dlopen and dlsym only, JUMP_SLOT relocations,
and a GOT, all written by Machina with no assembler and
no linker. The trust trade is dependence on the system
dynamic loader, libc, and OpenSSL for TLS programs only.
Iteration 46 solves it for macos-arm64 with the existing
Mach-O dlopen and dlsym binding and emitted SecureTransport
callbacks; built, MacBook verdict pending. Iteration 47
solves it for windows-x64 with the PE import route:
kernel32, ws2_32, and bcrypt imports, secur32, crypt32,
ncrypt, and advapi32 loaded at run time, Schannel as a
handle-and-buffer API with no socket ownership, built,
GitHub Actions verdict pending. Verify NOTE lines name exactly which
targets have it. A native binary on a platform without
TLS refuses the TLS opcodes by name with E300, never plain
TCP fallback. Fallback to plain would be a silent
downgrade, and silent downgrade is refused.

### Route B: our own TLS 1.3 implementation

Write TLS 1.3 client from the specification, like Ed25519
signing was written from RFC 8032. Needs: X25519 key
exchange, HKDF with SHA-256 (have SHA-256 and SHA-512),
ChaCha20-Poly1305 and AES-GCM record protection, X.509
DER parsing, chain building, RSA-PSS and RSA PKCS1 v1.5
signature verification, ECDSA P-256 and P-384 verification,
Ed25519 verification (have it), hostname rules, and a root
store shipped or read from the operating system bundle.

Strengths: one implementation, identical behavior on Mac,
Linux, and Windows, interpreter and native binaries share
it, no platform library surprises, small enough to read.
Weaknesses, and they are heavy: certificate parsing is
historically where TLS implementations bleed, chain building
has a long tail of name constraints and policy rules, root
store updates become our problem, TLS 1.2 support doubles
the work so route B realistically means TLS 1.3 only, and
an audit by us is not an audit by the world. Signing worked
from spec because Ed25519 verify is one equation with test
vectors. TLS is a protocol, a parser, and a policy engine.
Estimated size: several thousand lines and a permanent
maintenance duty every time the web PKI moves.

### Route C: no TLS, plain only

Keep plain TCP and UDP, document that secrets must not cross
Machina network connections. Strengths: zero new risk, zero
work. Weakness: Machina cannot talk to the modern internet.
Almost every real API, mail server, and web service requires
TLS. A general-purpose language that cannot open an HTTPS
connection is not general-purpose. Route C fails the goal
Bigyan set: useful for everything Python and Rust are useful
for.

## Recommendation

Route A, client first, interpreter first. Reasons in order:

1. Certificate verification is the dangerous part, and route
   A gives it to the most audited code on each machine.
2. Trust roots stay current through operating system
   updates, with no Machina release needed when a root is
   added or distrusted.
3. It matches the established Machina pattern: ALSA, Mac
   audio, and Windows randomness already load platform
   services at run time with no link dependency, and dummy
   or ok false answers when the service is absent.
4. Route B remains possible later if platform behavior
   proves unbearable, and the grant syntax, opcodes, and
   explain wording in this design do not change either way.

Strikeable defaults Bigyan can change before implementation:

- TLS 1.2 floor, or TLS 1.3 only.
- ALPN offers `http/1.1` only.
- `--tls-ca FILE` runner option exists. Removing it makes
  private and self-signed servers unreachable, which is
  simpler and stricter, and breaks local test servers.
- Opcode 964 negotiated-protocol reader exists, or is cut.
- Client phase only first, server phase separate design.
- Native TLS after interpreter TLS, platform by platform,
  ok false where absent, never plain fallback.

## Windows implementation notes, iteration 41

Schannel through SSPI in secur32.dll, certificate chain
through crypt32.dll, both loaded at run time with
LoadLibrary and GetProcAddress, every symbol checked, no
link dependency, fail closed and never plain. The grant
check is unchanged and runs before DNS and socket. The
credential is SCHANNEL_CRED with only SP_PROT_TLS1_2 and
SP_PROT_TLS1_3 enabled, so TLS 1.2 is the floor,
SCH_USE_STRONG_CRYPTO, no default client credentials, and
SCH_CRED_MANUAL_CRED_VALIDATION: Schannel never decides
trust. The handshake is the InitializeSecurityContext loop
with token and extra buffers inside one 5 second deadline;
the target name is the granted host for names, which sends
SNI, and NULL for IP literals, which sends none. ALPN
http/1.1 rides the first call as a
SECBUFFER_APPLICATION_PROTOCOLS buffer. After the
handshake, before one program byte, the peer certificate
from QueryContextAttributes must pass
CertGetCertificateChain and
CertVerifyCertificateChainPolicy under
CERT_CHAIN_POLICY_SSL naming the granted host, IP literal
included, dwError zero. The runner `--tls-ca` anchor, PEM
decoded with CryptStringToBinaryA or one DER certificate,
joins an extra memory store for chain building. The policy
ignores an unknown CA only when the chain top is byte for
byte that anchor, because a private root is not in the
Windows root store; hostname, expiry, and usage checks
still run, and no other ignore flag is ever set. Chain
building is cache-only for URL retrieval, so no AIA or
revocation fetch breaks the grant rule; revocation is the
chain policy default on local data. Read and write use
DecryptMessage and EncryptMessage with the context stream
sizes; decrypted leftover and SECBUFFER_EXTRA ciphertext
are buffered per connection, partial records receive more,
and a renegotiation request re-runs the handshake loop and
re-verifies the peer. A client certificate request fails
closed. Close applies the Schannel shutdown token best
effort inside one second, then deletes the context and
frees the credential; the linear connection closes once.
The branch stub-compiles on Linux under
MACHINA_TLS_WIN_STUB and never runs there. The first real
Windows CI compile of the whole tool found portability
errors outside this branch, a Windows macro name, missing
declarations for _mkdir, realpath, lstat, and
open_memstream, a narrow cursor resource name, and
Microsoft format rules rejecting %zu. Those are fixed:
canonical_path spells realpath on Windows through
_fullpath plus GetFinalPathNameByHandle, so junctions and
symlinks resolve and a dangling symlink refuses. Windows
TLS is proved on a GitHub Actions Windows runner on
2027-01-01, commit f020b6ec: ungranted blank, granted
without CA rejected, granted with `--tls-ca` pong. The
manual hand test repeats the same checks on a real
Windows machine, test pem files deleted after. Two honest
limits: the SCHANNEL_CRED credential form may negotiate
TLS 1.2 rather than TLS 1.3 on some Windows versions, the
floor holds either way; and suite selection is the Schannel
strong-crypto set, not the explicit authenticated
encryption with forward secrecy list Linux and macOS
enforce, because Schannel offers no per-connection suite
list through this credential form.

## Feasibility probe, done 2027-01-01

Probe code was temporary and private, not committed. Machine:
Linux x86_64, OpenSSL 3.0.13 present as `libssl.so.3` and
`libcrypto.so.3`, GnuTLS and mbedTLS crypto also present but
not probed. A small C program loaded `libssl.so.3` with
dlopen, no link dependency, set verify-peer, TLS 1.2 floor,
SNI, and hostname checking, and connected to a local
self-signed server for `localhost`.

Results, exact:

- No CA loaded: handshake refused, verify result 18
  (self-signed certificate), exit failure, no program bytes
  sent. Server saw a TLS alert, unknown CA.
- CA file given (the self-signed certificate as its own CA),
  hostname `localhost`: handshake accepted, TLS 1.3,
  cipher `TLS_AES_256_GCM_SHA384`, verify result 0, data
  echoed back through the encrypted connection.
- CA file given, hostname `wrong.example`: handshake
  refused, verify result 62 (hostname mismatch), server saw
  bad-certificate alert.

Two dlopen findings worth recording: `SSL_CTX_set_min_proto_version`
and `SSL_set_tlsext_host_name` are macros in the OpenSSL
headers, not exported symbols. Through dlopen they are
`SSL_CTX_ctrl` command 123 and `SSL_ctrl` command 55. The
probe used those and worked. Implementation must carry a
small symbol table with this knowledge per platform, and
must fail closed, ok false, if any required symbol is
missing. A half-loaded TLS stack is refused, never improvised.

Not probed: macOS Security framework and Windows Schannel
routes, real-machine behavior on Bigyan MacBook, native
binary dlopen of libssl from emitted code. Those are
implementation-phase proofs, named here so nobody claims
them early.

## Implementation order, after Bigyan decides

1. Grant parser learns `tls:` word, explain and verify
   wording, checker effect rule. No opcode yet.
2. Linux interpreter client through dlopen OpenSSL, local
   self-signed tests: reject without CA, accept with
   `--tls-ca`, reject wrong hostname, reject expired,
   ungranted sends nothing.
3. Mac interpreter client, iteration 40 built and proved
   on the maintainer MacBook on 2027-01-01.
4. Windows interpreter client, iteration 41 built through
   Schannel with manual credential validation and the SSL
   chain policy naming the granted host. Proved on a
   GitHub Actions Windows runner on 2027-01-01, commit
   f020b6ec, both jobs green.
5. Native TLS platform by platform, verify NOTE honesty:
   linux-x64 iteration 45 proved, macos-arm64 iteration 46
   built with MacBook verdict pending, windows-x64
   iteration 47 built with GitHub Actions verdict
   pending.
6. Server phase design, separate document, separate order.

Each step: tests, sanitizers, fuzz, manual update, push only
at Bigyan word. Same gates as every iteration.
