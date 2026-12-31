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
#   make DL_LIBS="-luser32 -lgdi32 -lwinmm -lws2_32"
# The Windows interpreter build is not verified yet.
DL_LIBS ?= -ldl

machina: src/machina.c
	$(CC) $(CFLAGS) -pthread -o machina src/machina.c -lm $(DL_LIBS)

test: machina
	python3 tests/run_tests.py

machina-asan: src/machina.c
	$(CC) -O1 -g -std=c11 -Wall -Wextra -ffp-contract=off -pthread -fsanitize=address,undefined -o machina-asan src/machina.c -lm $(DL_LIBS)

test-asan: machina-asan
	MACHINA_BIN=$(CURDIR)/machina-asan python3 tests/run_tests.py

# Differential fuzz campaign: generated valid programs run in the
# interpreter and as linux-x64 native binaries, plus token, byte,
# and packed mutations that must never crash the tool. Override
# counts with FUZZ_ARGS, for example:
#   make fuzz FUZZ_ARGS="--valid 100 --mutations 500"
FUZZ_ARGS ?= --valid 2000 --mutations 10000
fuzz: machina machina-asan
	python3 tests/fuzz.py $(FUZZ_ARGS) --jobs 4 \
		--asan-bin $(CURDIR)/machina-asan

# Honest benchmarks (iteration 31): same workloads in Machina
# native, Machina interpreter, Python, and C, plus Rust when
# rustc is installed. Not part of make test; it takes a minute.
bench: machina
	python3 tests/bench.py

# Smaller tool binary (iteration 31): -Os and stripped. About
# 11 percent smaller on Linux, interpreter loop about 6 percent
# slower in the bench workload, so the default stays -O2.
small: src/machina.c
	$(CC) -Os -std=c11 -Wall -Wextra -ffp-contract=off -pthread -s -o machina-small src/machina.c -lm $(DL_LIBS)

clean:
	rm -f machina machina-asan machina-small

.PHONY: test test-asan fuzz bench small clean
