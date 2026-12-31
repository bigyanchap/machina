CC ?= cc
CFLAGS ?= -O2 -std=c11 -Wall -Wextra

machina: src/machina.c
	$(CC) $(CFLAGS) -o machina src/machina.c -lm

test: machina
	python3 tests/run_tests.py

machina-asan: src/machina.c
	$(CC) -O1 -g -std=c11 -Wall -Wextra -fsanitize=address,undefined -o machina-asan src/machina.c -lm

test-asan: machina-asan
	MACHINA_BIN=$(CURDIR)/machina-asan python3 tests/run_tests.py

clean:
	rm -f machina machina-asan

.PHONY: test test-asan clean
