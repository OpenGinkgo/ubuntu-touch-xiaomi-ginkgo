# Static aarch64 build with a plain GCC cross toolchain:
#   sudo apt install gcc-aarch64-linux-gnu libc6-dev-arm64-cross
#   make CROSS=aarch64-linux-gnu-
# Host build and tests (no root, no binder device needed):
#   make test
CROSS ?=
CC := $(CROSS)gcc
CFLAGS ?= -O2
CFLAGS += -std=gnu11 -Wall -Wextra -Wshadow -Wformat=2
SRC := main.c binder_loop.c svcmgr.c parcel.c log.c

vndservicemanager: $(SRC) $(wildcard *.h)
	$(CC) $(CFLAGS) -static -o $@ $(SRC)
	$(CROSS)strip $@

test_svcmgr: test_svcmgr.c svcmgr.c parcel.c log.c $(wildcard *.h)
	gcc -std=gnu11 -g -O1 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined \
		-o $@ test_svcmgr.c svcmgr.c parcel.c log.c

test: test_svcmgr
	./test_svcmgr

clean:
	rm -f vndservicemanager test_svcmgr *.o

.PHONY: test clean
