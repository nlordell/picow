PICO8 = pico8

export/pico8.data.pod: export/pico8.js tools/extract-data-pod.exe
	tools/extract-data-pod.exe $< $@

tools/extract-data-pod.exe: tools/extract-data-pod.c
	$(CC) $< -o $@

export/pico8.html export/pico8.js export/pico8.wasm: export/pico8 ;

.INTERMEDIATE: export/pico8
export/pico8: export/cart.p8
	$(PICO8) $< -export "-w $@.html"
