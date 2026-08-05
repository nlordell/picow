SRC = src/picow.c src/emrt.c src/sysroot.c
OBJ = $(patsubst %.c,%.o,$(SRC))

.PHONY: all
all: picow carts ;

include makefiles/carts.mk
include makefiles/stbi.mk
include makefiles/system.mk
include makefiles/tools.mk
include makefiles/wamr.mk

picow: $(OBJ) $(STBI_OBJ) $(WAMR_OBJ)
	$(CC) -o $@ $^ $$(pkg-config SDL3 --libs)

.PHONY: lint
lint:
	clang-format -i src/*.[ch]
	clang-tidy --quiet src/*.[ch] -- -Ilib/

.PHONY: clean
clean: clean-carts clean-stbi clean-system clean-tools clean-wamr
	rm -f picow $(OBJ)

src/%.o: src/%.c
	$(CC) -c -o $@ $< -Ilib/ $$(pkg-config SDL3 --cflags)
