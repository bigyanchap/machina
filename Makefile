CC ?= cc
CFLAGS ?= -O2 -std=c11 -Wall -Wextra
# dlopen: the macOS interpreter window loads AppKit at run time.
# Harmless on Linux, where dlopen is in the C library or libdl.
# The Linux interpreter window speaks X11 over a Unix socket and
# needs no X library. On Windows, build with a Windows C compiler
# and link user32, gdi32, and winmm instead, for example with mingw:
#   make DL_LIBS="-luser32 -lgdi32 -lwinmm"
# The Windows interpreter build is not verified yet.
DL_LIBS ?= -ldl

machina: src/machina.c
	$(CC) $(CFLAGS) -o machina src/machina.c -lm $(DL_LIBS)

test: machina
	python3 tests/run_tests.py

machina-asan: src/machina.c
	$(CC) -O1 -g -std=c11 -Wall -Wextra -fsanitize=address,undefined -o machina-asan src/machina.c -lm $(DL_LIBS)

test-asan: machina-asan
	MACHINA_BIN=$(CURDIR)/machina-asan python3 tests/run_tests.py

clean:
	rm -f machina machina-asan

.PHONY: test test-asan clean
