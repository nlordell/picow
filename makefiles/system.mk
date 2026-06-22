PICO8 ?= pico8

src/sysroot.c: tools/generate-sysroot.exe system/pico8.data.pod system/pico8.wasm
	$< system > $@

system/pico8.data.pod: carts/pico8.js tools/extract-data-pod.exe
	@mkdir -p system
	tools/extract-data-pod.exe $< $@

system/pico8.wasm: carts/pico8.wasm
	@mkdir -p system
	cp $< $@

carts/%.html carts/%.js carts/%.wasm: carts/%.w ;
carts/%.w: carts/%.p8
	$(PICO8) $< -export "-w $(@:.w=.html)"

.PHONY: clean-system
clean-system:
	rm -f carts/*.html carts/*.js carts/*.wasm src/sysroot.c
	rm -rf system/
