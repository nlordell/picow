CC      = gcc
CFLAGS  = -std=c99 -Wextra -O2 -Ilib/ $(shell pkg-config SDL3 --cflags)
LDFLAGS = $(shell pkg-config SDL3 --libs)

SRC = src/picow.c src/sysroot.c
OBJ = $(patsubst %.c,%.o,$(SRC))

.PHONY: all
all: picow carts ;

include makefiles/carts.mk
include makefiles/stbi.mk
include makefiles/system.mk
include makefiles/tools.mk
include makefiles/wamr.mk

picow: $(OBJ) $(STBI_OBJ) $(WAMR_OBJ)
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

.PHONY: lint
lint:
	clang-format -i src/*.[ch]
	clang-tidy --quiet src/*.[ch] -- -Ilib/

.PHONY: clean
clean: clean-carts clean-stbi clean-system clean-tools clean-wamr
	rm -f picow $(OBJ)

src/%.o: src/%.c
	$(CC) $(CFLAGS) -c $< -o $@
