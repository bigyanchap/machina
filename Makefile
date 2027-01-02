CC ?= cc
# No fused multiply-add contraction: interpreter math must match
# the emitted native math operation for operation (iteration 25).
CFLAGS ?= -O2 -std=c11 -Wall -Wextra -ffp-contract=off
# Threads (iteration 29) use pthread on POSIX and the Windows
# thread API on Windows; -pthread is accepted by mingw too.
# dlopen: the macOS interpreter window loads AppKit at run time.
# Harmless on Linux, where dlopen is in the C library or libdl.
# The Linux interpreter window speaks X11 over a Unix socket and
# needs no X library. On Windows, build with a Windows C compiler
# and link user32, gdi32, and winmm instead, for example with mingw:
#   mingw32-make CC=gcc DL_LIBS="-luser32 -lgdi32 -lwinmm -lws2_32"
# The MSYS2 mingw make package installs mingw32-make.exe,
# not make.exe, so plain make is command not found there.
# Windows TLS (iteration 41) loads secur32.dll and
# crypt32.dll at run time, so no extra link flags.
# The Windows interpreter build and TLS client are proved
# on a GitHub Actions Windows runner, 2027-01-01, commit
# f020b6ec, both jobs green. The first Windows CI compile
# found real portability errors, now fixed.
DL_LIBS ?= -ldl
# Python command name: python3 on Linux and macOS, python
# on Windows. Override with PYTHON=python there.
PYTHON ?= python3

# Plain build output for humans: Building, then Done. The
# compiler command line is long and vague, so it stays hidden
# on success; warnings still print, and on failure the exact
# command and the compiler error both print.
# $(1) is the compiler command, $(2) the name being built,
# $(3) what to run next. No commas inside the arguments.
define BUILD_PLAIN
	@echo "Building $(2)..."
	@output="$$($(1) 2>&1)"; status=$$?; \
	if [ -n "$$output" ]; then printf '%s\n' "$$output"; fi; \
	if [ $$status -ne 0 ]; then \
		echo "Build failed. Compiler command was:"; \
		echo "  $(1)"; exit $$status; fi; \
	echo "Done. $(3)"
endef

machina: src/machina.c
	$(call BUILD_PLAIN,$(CC) $(CFLAGS) -pthread -o machina src/machina.c -lm $(DL_LIBS),machina,Run ./machina run examples/hello.machina)

test: machina
	$(PYTHON) tests/run_tests.py

machina-asan: src/machina.c
	$(call BUILD_PLAIN,$(CC) -O1 -g -std=c11 -Wall -Wextra -ffp-contract=off -pthread -fsanitize=address -fsanitize=undefined -o machina-asan src/machina.c -lm $(DL_LIBS),machina-asan,Run make test-asan)

test-asan: machina-asan
	MACHINA_BIN=$(CURDIR)/machina-asan $(PYTHON) tests/run_tests.py

# Differential fuzz campaign: generated valid programs run in the
# interpreter and as linux-x64 native binaries, plus token, byte,
# and packed mutations that must never crash the tool. Override
# counts with FUZZ_ARGS, for example:
#   make fuzz FUZZ_ARGS="--valid 100 --mutations 500"
FUZZ_ARGS ?= --valid 2000 --mutations 10000
fuzz: machina machina-asan
	$(PYTHON) tests/fuzz.py $(FUZZ_ARGS) --jobs 4 \
		--asan-bin $(CURDIR)/machina-asan

# Honest benchmarks (iteration 31): same workloads in Machina
# native, Machina interpreter, Python, and C, plus Rust when
# rustc is installed. Not part of make test; it takes a minute.
bench: machina
	$(PYTHON) tests/bench.py

# Smaller tool binary (iteration 31): -Os and stripped. About
# 11 percent smaller on Linux, interpreter loop about 6 percent
# slower in the bench workload, so the default stays -O2.
small: src/machina.c
	$(call BUILD_PLAIN,$(CC) -Os -std=c11 -Wall -Wextra -ffp-contract=off -pthread -s -o machina-small src/machina.c -lm $(DL_LIBS),machina-small,Run ./machina-small run examples/hello.machina)

# Local TLS test server for examples/tls.machina. It makes a
# fresh localhost test certificate with the CA marks macOS
# requires, listens on port 18443, and answers on its own.
# On Windows this target needs Python and OpenSSL on PATH;
# without make, run: python tests\tls-test-server.py
# With mingw32-make on Windows: mingw32-make PYTHON=python tls-test-server
# No human typing at the server: a TLS read waits at most
# 5 seconds, so a typed reply arrives after the timeout.
tls-test-server: machina
	@$(PYTHON) -u tests/tls-test-server.py

# Prove the Machina TLS server example (iteration 42, Linux
# interpreter): fresh localhost test certificate, curl fetch
# trusting it, plain TCP refused, ungranted blank.
tls-server-test: machina
	@$(PYTHON) -u tests/tls-server-test.py

# Prove native Mac TLS (iteration 46) on a MacBook: emits
# native macos-arm64 TLS client and server binaries, runs
# ungranted, self-signed, CA, encrypted pong, and plain
# refused cases, prints one PASS line each, and deletes
# the test certificate, key, and binaries.
native-tls-mac-test: machina
	@$(PYTHON) -u tests/native-tls-mac-test.py

clean:
	rm -f machina machina-asan machina-small

.PHONY: test test-asan fuzz bench small clean tls-test-server tls-server-test native-tls-mac-test
