CFLAGS ?= -std=c99 -O1 -g -Wall -Wextra -Wpedantic -Wconversion -Werror
SANITIZE ?= -fsanitize=address,undefined -fno-sanitize-recover=all

.PHONY: test clean

test: build/test_slime
	./build/test_slime

build/test_slime: slime.c slime.h test/test_slime.c
	mkdir -p build
	$(CC) $(CFLAGS) $(SANITIZE) -DSLIME_MAX_PAYLOAD=100000 slime.c test/test_slime.c -o $@

clean:
	rm -rf build
