SRC = src/picow.c src/png.c src/sysroot.c
OBJ = $(patsubst %.c,%.o,$(SRC))

.PHONY: all
all: platform/sdl/picow ;

include makefiles/system.mk
include makefiles/tools.mk
include makefiles/wamr.mk

platform/sdl/picow: platform/sdl/main.c $(OBJ) $(WAMR_OBJ)
	$(CC) -o $@ $^ -Iinclude/ $$(pkg-config SDL3 --cflags --libs)

.PHONY: clean
clean: clean-system clean-tools clean-wamr
	rm -f platform/sdl/picow src/picow.o src/png.o src/sysroot.c

src/%.o: src/%.c
	$(CC) -c -o $@ $< -Iinclude/ -Ilib/
