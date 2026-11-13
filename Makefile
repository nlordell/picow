-include config.mk
-include port/$(PORT)/config.mk

CC     ?= cc
HOSTCC ?= cc
PICO8  ?= pico8
WASM2C ?= wasm2c
TAR    ?= tar

ARCH       ?= $(shell uname -m)
PKGCONFIG  ?= pkg-config
CFLAGS     ?= -std=c99 -Wall -Wextra -O2 -MMD -Isrc -Ilib -I$(SYSTEM) \
              $(shell $(PKGCONFIG) sdl3 --cflags)
HOSTCFLAGS ?= -std=c99 -Wall -Wextra -O2
LDFLAGS    ?= $(shell $(PKGCONFIG) sdl3 --libs) -lm
W2CFLAGS   ?= --disable-tail-call

TARGET := build/$(ARCH)
OUT    := $(TARGET)/out
TOOLS  := build/tools
SYSTEM := build/system

SRC := $(wildcard src/*.c) $(SYSTEM)/pico8.c $(SYSTEM)/sysroot.c
OBJ := $(patsubst %.c,$(OUT)/%.o,$(SRC:build/%=%))
SYS := $(addprefix $(SYSTEM)/,pico8.c pico8.h sysroot.c sysroot.h wasm-rt.h)

-include port/$(PORT)/rules.mk

.PHONY: all
all: $(TARGET)/picow ;

$(TARGET)/picow: $(OBJ)
	@ echo "CC\t$@"
	@ $(CC) $^ -o $@ $(LDFLAGS)

$(OUT)/src/%.o: src/%.c $(SYSTEM)/pico8.h $(SYSTEM)/sysroot.h
	@ echo "CC\t$@"
	@ mkdir -p $(dir $@)
	@ $(CC) $(CFLAGS) -c $< -o $@
$(OUT)/system/sysroot.o: $(SYSTEM)/sysroot.c
	@ echo "CC\t$@"
	@ mkdir -p $(dir $@)
	@ $(CC) $(CFLAGS) -c $< -o $@
$(OUT)/system/pico8.o: $(SYSTEM)/pico8.c
	@ echo "CC\t$@"
	@ mkdir -p $(dir $@)
	@ $(CC) $(CFLAGS) -O3 -Wno-unused -Wno-unused-parameter -c $< -o $@

ifdef SYSTEMTAR

$(SYS): $(SYSTEM)/.systemtar ;
$(SYSTEM)/.systemtar: $(SYSTEMTAR)
	@ echo "TAR\t$(SYS)"
	@ mkdir -p $(dir $@)
	@ $(TAR) -xzf $< -C $(dir $@)
	@ touch -c $(SYS)
	@ touch $@

else

$(SYSTEM)/system.tar.gz: $(SYS)
	@ echo "TAR\t$@"
	@ $(TAR) -czf $@ -C $(SYSTEM) $(^:$(SYSTEM)/%=%)

$(SYSTEM)/pico8.h $(SYSTEM)/pico8.c $(SYSTEM)/wasm-rt.h: $(SYSTEM)/pico8.stamp ;
$(SYSTEM)/pico8.stamp: $(SYSTEM)/pico8.wasm
	@ echo "WASM2C\t$(SYSTEM)/pico8.h $(SYSTEM)/pico8.c"
	@ $(WASM2C) $(W2CFLAGS) $< -o $(SYSTEM)/pico8.c
	@ echo '#include "wasmrt.h"' > $(SYSTEM)/wasm-rt.h
	@ touch $@

$(SYSTEM)/sysroot.h $(SYSTEM)/sysroot.c: $(SYSTEM)/sysroot.stamp ;
$(SYSTEM)/sysroot.stamp: $(TOOLS)/generate-sysroot \
                    $(SYSTEM)/pico8.data.pod \
                    $(SYSTEM)/unknown.p8.png \
                    $(SYSTEM)/font.png
	@ echo "TOOL\t$(SYSTEM)/sysroot.h $(SYSTEM)/sysroot.c"
	@ $< $(SYSTEM)
	@ touch $@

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

endif

$(TOOLS)/%: tools/%.c
	@ echo "CC\t$@"
	@ mkdir -p $(dir $@)
	@ $(HOSTCC) $(HOSTCFLAGS) $< -o $@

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
