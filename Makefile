SRC = src/picow.c src/png.c src/sysroot.c
OBJ = $(patsubst %.c,%.o,$(SRC))

.PHONY: all
all: picow carts ;

include makefiles/carts.mk
include makefiles/system.mk
include makefiles/tools.mk
include makefiles/wamr.mk

picow: $(OBJ) $(WAMR_OBJ)
	$(CC) -o $@ $^ $$(pkg-config SDL3 --libs)

.PHONY: clean
clean: clean-carts clean-system clean-tools clean-wamr
	rm -f picow $(OBJ)

src/%.o: src/%.c
	$(CC) -c -o $@ $< -Ilib/ $$(pkg-config SDL3 --cflags)
