PICO8 ?= pico8

CLANG_FORMAT ?= clang-format
CLANG_TIDY   ?= clang-tidy

.PHONY: platform/sdl
platform/sdl: platform/sdl/picow system ;

platform/sdl/picow: platform/sdl/main.c src/picow.c src/png.c include/picow.h
	$(CC) -o $@ $< src/picow.c src/png.c -Iinclude/ -Ilib/ $$(pkg-config SDL3 --cflags --libs)

src/sysroot.c: tools/generate-sysroot.exe system/pico8.data.pod system/pico8.wasm system/boot.p8.rom
	$< system > $@

system/pico8.data.pod: carts/pico8.js tools/extract-data-pod.exe
	@mkdir -p system
	tools/extract-data-pod.exe $< $@

system/pico8.wasm: carts/pico8.wasm
	@mkdir -p system
	cp $< $@

system/boot.p8.rom: carts/boot.p8.rom
	@mkdir -p system
	cp $< $@

carts/%.html carts/%.js carts/%.wasm: carts/%.w ;
carts/%.w: carts/%.p8
	$(PICO8) $< -export "-w $(@:.w=.html)"

carts/%.p8.png: carts/%.p8
	$(PICO8) $< -export $@

carts/%.p8.rom: carts/%.p8
	$(PICO8) $< -export $@

tools/%.exe: tools/%.c
	$(CC) -o $@ $<

.PHONY: check
check:
	@$(CLANG_FORMAT) -i include/*.h src/*.c platform/*/*.c tools/*.c
	@$(CLANG_TIDY) src/*.c --checks=all --header-filter=include/ -- -Iinclude/ -Ilib/

.PHONY: clean
clean:
	rm -r carts/*.html carts/*.js carts/*.wasm carts/*.p8.png carts/*.p8.rom
	rm -f tools/*.exe
	rm -rf system/
