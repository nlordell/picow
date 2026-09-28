-include config.mk

CC     ?= cc
AR     ?= ar
HOSTCC ?= cc
PICO8  ?= pico8

ARCH        ?= $(shell uname -m)
CFLAGS      += -std=c99 -Wall -Wextra -O2 -MMD
SDL3_CFLAGS ?= $(shell pkg-config SDL3 --cflags)
SDL3_LIBS   ?= $(shell pkg-config SDL3 --libs)

TARGET := build/$(ARCH)
OUT    := $(TARGET)/out
TOOLS  := build/tools
SYSTEM := build/system

PICOW_CFLAGS  := $(CFLAGS) $(SDL3_CFLAGS) -Ilib/
PICOW_LDFLAGS := $(LDFLAGS) $(SDL3_LIBS) -L$(TARGET) -lstb -lwamr
PICOW_SRC     := $(wildcard src/*.c) $(SYSTEM)/sysroot.c
PICOW_OBJ     := $(patsubst %.c,$(OUT)/%.o,$(PICOW_SRC:build/%=%))

STB_CFLAGS := $(CFLAGS) $(SDL3_CFLAGS) -Wno-unused-function
STB_SRC    := $(wildcard lib/stb/*.c)
STB_OBJ    := $(patsubst %.c,$(OUT)/%.o,$(STB_SRC))

WAMR_CFLAGS := $(CFLAGS) -Wno-unused-parameter \
               -DBH_FREE=wasm_runtime_free \
               -DBH_MALLOC=wasm_runtime_malloc \
               -DWASM_ENABLE_FAST_INTERP=1 \
               -DWASM_ENABLE_INTERP=1 \
               -Ilib/wamr/core/iwasm/common \
               -Ilib/wamr/core/iwasm/include \
               -Ilib/wamr/core/iwasm/interpreter \
               -Ilib/wamr/core/shared/mem-alloc \
               -Ilib/wamr/core/shared/platform/include \
               -Ilib/wamr/core/shared/utils \
               -Ilib/wamr/custom
WAMR_SRC    := $(shell find lib/wamr -name '*.c')
WAMR_OBJ    := $(patsubst %.c,$(OUT)/%.o,$(WAMR_SRC))

CARTS := $(patsubst %,%.png,$(wildcard carts/*.p8))

.PHONY: all
all: $(TARGET)/picow $(CARTS) ;

$(TARGET)/picow: $(PICOW_OBJ) $(TARGET)/libstb.a $(TARGET)/libwamr.a
	@ echo "CC\t$@"
	@ $(CC) $(PICOW_OBJ) -o $@ $(PICOW_LDFLAGS)

$(OUT)/src/%.o: src/%.c $(SYSTEM)/sysroot.h
	@ echo "CC\t$@"
	@ mkdir -p $(dir $@)
	@ $(CC) $(PICOW_CFLAGS) -I$(SYSTEM) -c $< -o $@
$(OUT)/system/%.o: $(SYSTEM)/%.c
	@ echo "CC\t$@"
	@ mkdir -p $(dir $@)
	@ $(CC) $(PICOW_CFLAGS) -Isrc/ -c $< -o $@

$(TARGET)/libstb.a: $(STB_OBJ)
	@ echo "AR\t$@"
	@ $(AR) rcs $@ $^

$(OUT)/lib/stb/%.o: lib/stb/%.c
	@ echo "CC\t$@"
	@ mkdir -p $(dir $@)
	@ $(CC) $(STB_CFLAGS) -c $< -o $@

$(TARGET)/libwamr.a: $(WAMR_OBJ)
	@ echo "AR\t$@"
	@ $(AR) rcs $@ $^

$(OUT)/lib/wamr/%.o: lib/wamr/%.c
	@ echo "CC\t$@"
	@ mkdir -p $(dir $@)
	@ $(CC) $(WAMR_CFLAGS) -c $< -o $@

$(SYSTEM)/sysroot.h $(SYSTEM)/sysroot.c: $(TOOLS)/generate-sysroot \
                                         $(SYSTEM)/pico8.data.pod \
                                         $(SYSTEM)/pico8.wasm \
                                         $(SYSTEM)/unknown.p8.png
	@ echo "TOOL\t$(SYSTEM)/sysroot.h $(SYSTEM)/sysroot.c"
	@ $< $(SYSTEM)

$(SYSTEM)/pico8.data.pod: $(TOOLS)/extract-data-pod $(SYSTEM)/pico8.js
	@ echo "TOOL\t$@"
	@ $< $(SYSTEM)/pico8.js $@

$(SYSTEM)/%.html $(SYSTEM)/%.js $(SYSTEM)/%.wasm: carts/%.p8
	@ echo "PICO8\t$(SYSTEM)/$*.html $(SYSTEM)/$*.js $(SYSTEM)/$*.wasm"
	@ mkdir -p $(dir $@)
	@ $(PICO8) $< -export "-w $(SYSTEM)/$*.html" >/dev/null

$(SYSTEM)/%.p8.png: carts/%.p8.png
	@ echo "CP\t$@"
	@ mkdir -p $(dir $@)
	@ cp $< $@

$(TOOLS)/%: tools/%.c
	@ echo "CC\t$@"
	@ mkdir -p $(dir $@)
	@ $(HOSTCC) $(CFLAGS) $< -o $@

carts/%.p8.png: carts/%.p8
	@ echo "PICO8\t$@"
	@ $(PICO8) $< -export $@ >/dev/null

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
	rm -rf $(CARTS) build/

-include $(PICOW_OBJ:.o=.d) $(STB_OBJ:.o=.d) $(WAMR_OBJ:.o=.d)
