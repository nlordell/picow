-include config.mk

CC     ?= cc
AR     ?= ar
HOSTCC ?= cc
PICO8  ?= pico8
WASM2C ?= wasm2c

WAT2WASM ?= wat2wasm

ARCH     ?= $(shell uname -m)
CFLAGS   ?= -std=c99 -Wall -Wextra -O2 -MMD -Isrc -Ilib -I$(SYSTEM) \
            $(shell pkg-config sdl3 --cflags)
LDFLAGS  ?= $(shell pkg-config sdl3 --libs) -lm
W2CFLAGS ?= --disable-tail-call

TARGET := build/$(ARCH)
OUT    := $(TARGET)/out
TOOLS  := build/tools
SYSTEM := build/system

SRC := $(wildcard src/*.c) $(SYSTEM)/pico8.c $(SYSTEM)/sysroot.c
OBJ := $(patsubst %.c,$(OUT)/%.o,$(SRC:build/%=%))

.PHONY: all
all: $(TARGET)/picow ;

$(TARGET)/picow: $(OBJ)
	@ echo "CC\t$@"
	@ $(CC) $(OBJ) -o $@ $(LDFLAGS)

$(OUT)/src/%.o: src/%.c $(SYSTEM)/pico8.h $(SYSTEM)/sysroot.h
	@ echo "CC\t$@"
	@ mkdir -p $(dir $@)
	@ $(CC) $(CFLAGS) -c $< -o $@
$(OUT)/system/%.o: $(SYSTEM)/%.c
	@ echo "CC\t$@"
	@ mkdir -p $(dir $@)
	@ $(CC) $(CFLAGS) -Wno-unused -Wno-unused-parameter -c $< -o $@

$(SYSTEM)/pico8.h $(SYSTEM)/pico8.c: $(SYSTEM)/stub/pico8.wasm \
                                     $(SYSTEM)/pico8.wasm
	@ echo "WASM2C\t$(SYSTEM)/pico8.h $(SYSTEM)/pico8.c"
	@ $(WASM2C) $(W2CFLAGS) $< -o $(SYSTEM)/pico8.c
	@ echo '#include "wasmrt.h"' > $(SYSTEM)/wasm-rt.h

$(SYSTEM)/sysroot.h $(SYSTEM)/sysroot.c: $(TOOLS)/generate-sysroot \
                                         $(SYSTEM)/pico8.data.pod \
                                         $(SYSTEM)/unknown.p8.png \
                                         $(SYSTEM)/font.png
	@ echo "TOOL\t$(SYSTEM)/sysroot.h $(SYSTEM)/sysroot.c"
	@ $< $(SYSTEM)

$(SYSTEM)/pico8.data.pod: $(TOOLS)/extract-data-pod $(SYSTEM)/pico8.js
	@ echo "TOOL\t$@"
	@ $< $(SYSTEM)/pico8.js $@

$(SYSTEM)/%.html $(SYSTEM)/%.js $(SYSTEM)/%.wasm: carts/%.p8
	@ echo "PICO8\t$(SYSTEM)/$*.html $(SYSTEM)/$*.js $(SYSTEM)/$*.wasm"
	@ mkdir -p $(dir $@)
	@ $(PICO8) $< -export "-w $(SYSTEM)/$*.html" >/dev/null

$(SYSTEM)/%.p8.png: carts/%.p8
	@ echo "PICO8\t$@"
	@ mkdir -p $(dir $@)
	@ $(PICO8) $< -export $@ >/dev/null

$(SYSTEM)/%.png: carts/%.p8
	@ echo "PICO8\t$@"
	@ mkdir -p $(dir $@)
	@ $(PICO8) $< -export $@ >/dev/null

$(SYSTEM)/stub/%.wasm: stub/%.wat
	@ echo "WAT2WASM\t$@"
	@ mkdir -p $(dir $@)
	@ $(WAT2WASM) $< -o $@

$(TOOLS)/%: tools/%.c
	@ echo "CC\t$@"
	@ mkdir -p $(dir $@)
	@ $(HOSTCC) $(CFLAGS) $< -o $@

.PHONY: build/compile_commands.json
build/compile_commands.json: $(TOOLS)/ccj
	@ rm -rf $(OUT)
	@ $(MAKE) all CC=$<
	@ { \
		echo "[" ;\
		find $(OUT) -name '*.json' -exec cat '{}' + ;\
		echo "]" ;\
	} >$@

.PHONY: clean
clean:
	rm -rf build/

-include $(OBJ:.o=.d)
