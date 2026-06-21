SRC = src/picow.c src/png.c src/sysroot.c
OBJ = $(patsubst %.c,%.o,$(SRC))

.PHONY: all
all: picow ;

include makefiles/system.mk
include makefiles/tools.mk
include makefiles/wamr.mk

picow: $(OBJ) $(WAMR_OBJ)
	$(CC) -o $@ $^ $$(pkg-config SDL3 --libs)

.PHONY: clean
clean: clean-system clean-tools clean-wamr
	rm -f platform/sdl/picow src/picow.o src/png.o src/sysroot.c

src/%.o: src/%.c
	$(CC) -c -o $@ $< -Ilib/ $$(pkg-config SDL3 --cflags)
