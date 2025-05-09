PICO8 ?= pico8

CLANG_FORMAT ?= clang-format
CLANG_TIDY   ?= clang-tidy

.PHONY: platform/sdl
platform/sdl: platform/sdl/picow system ;

platform/sdl/picow: platform/sdl/main.c src/picow.c src/png.c include/picow.h
	$(CC) -o $@ $< src/picow.c src/png.c -Iinclude/ -Ilib/ $$(pkg-config SDL3 --cflags --libs)

.PHONY: system
system: system/pico8.data.pod system/pico8.wasm system/boot.p8.rom ;

system/pico8.data.pod: export/pico8.js tools/extract-data-pod.exe system/.dir
	tools/extract-data-pod.exe $< $@

system/pico8.wasm: export/pico8.wasm system/.dir
	cp $< $@

system/boot.p8.rom: carts/boot.p8 system/.dir
	$(PICO8) $< -export $@

export/%.html export/%.js export/%.wasm: export/%.w ;
export/%.w: carts/%.p8 export/.dir
	$(PICO8) $< -export "-w $(@:.w=.html)"

export/%.p8.png: carts/%.p8 export/.dir
	$(PICO8) $< -export $@

export/%.p8.rom: carts/%.p8 export/.dir
	$(PICO8) $< -export $@

tools/%.exe: tools/%.c
	$(CC) -o $@ $<

.INTERMEDIATE: export/.dir system/.dir
%/.dir:
	@mkdir -p $(dir $@)
	@touch $@

.PHONY: check
check:
	@$(CLANG_FORMAT) -i include/*.h src/*.c platform/*/*.c tools/*.c
	@$(CLANG_TIDY) src/*.c --checks=all --header-filter=include/ -- -Iinclude/ -Ilib/
