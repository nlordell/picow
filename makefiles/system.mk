PICO8 ?= pico8

src/sysroot.c: tools/generate-sysroot.exe system/pico8.data.pod system/pico8.wasm system/unknown.p8.png
	$< system > $@

system/pico8.data.pod: carts/pico8.js tools/extract-data-pod.exe
	@mkdir -p system
	tools/extract-data-pod.exe $< $@

system/pico8.wasm: carts/pico8.wasm
	@mkdir -p system
	cp $< $@

system/unknown.p8.png: carts/unknown.p8.png
	@mkdir -p system
	cp $< $@

.PHONY: clean-system
clean-system:
	rm -f src/sysroot.c
	rm -rf system/
